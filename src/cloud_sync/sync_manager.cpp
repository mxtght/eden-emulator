// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <functional>
#include <set>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <queue>

#include "cloud_sync/sync_manager.h"

namespace CloudSync {

using SteadyClock = std::chrono::steady_clock;
using SystemClock = std::chrono::system_clock;

SyncManager::SyncManager(SyncOptions options_, CloudProvider& uploads_, CloudProvider& questions_)
    : options{std::move(options_)}, uploads{uploads_}, questions{questions_},
      store{options.root / "store", options.cloud_folder}, restorer{store, options.work_root},
      unrecovered{restorer.Recover()} {
    restorer.before_step = options.before_restore_step;
    snapshot_thread = std::jthread{[this](std::stop_token stop) { SnapshotLoop(stop); }};
    upload_thread = std::jthread{[this](std::stop_token stop) { UploadLoop(stop); }};
}

SyncManager::~SyncManager() {
    snapshot_thread.request_stop();
    upload_thread.request_stop();
    snapshot_thread.join();
    static_cast<void>(CloseSaves());
}

SnapshotRequest SyncManager::MakeRequest(std::string_view save_key, Origin origin) const {
    return {.save_key = std::string{save_key},
            .device = options.device,
            .created = std::chrono::duration_cast<std::chrono::seconds>(
                           SystemClock::now().time_since_epoch())
                           .count(),
            .origin = origin};
}

void SyncManager::ReportLocal(Status status, std::string_view save_key) {
    std::scoped_lock lock{state_mutex};
    if (status != Status::Success) {
        record_errors.insert_or_assign(std::string{save_key}, status);
    } else if (const auto it = record_errors.find(save_key); it != record_errors.end()) {
        record_errors.erase(it);
    }
    ShowLocalError();
}

void SyncManager::ShowLocalError() {
    const auto& errors = record_errors.empty() ? upload_errors : record_errors;
    if (errors.empty()) {
        state.local = Status::Success;
        state.local_save_key.clear();
        state.local_while_sending = false;
    } else {
        state.local_while_sending = record_errors.empty();
        state.local_save_key = errors.begin()->first;
        state.local = errors.begin()->second;
    }
}

void SyncManager::WakeUploads(std::size_t new_versions, SteadyClock::time_point since) {
    {
        std::scoped_lock lock{state_mutex};
        if (new_versions != 0 && !pending_since) {
            pending_since = since;
        }
        state.pending += new_versions;
        state.checking = true;
        ++upload_requests;
    }
    uploads_changed.notify_all();
}

std::shared_ptr<SaveSession> SyncManager::OpenSave(std::string_view save_key,
                                                   const std::filesystem::path& directory) {
    std::scoped_lock lock{sessions_mutex};
    if (!IsSaveKey(save_key)) {
        return nullptr;
    }
    if (std::ranges::contains(unrecovered, save_key)) {
        // What the game does now would look like the continuation of the save that was replaced.
        ReportLocal(Status::Interrupted, save_key);
        return nullptr;
    }
    // A game may open the same save several times: its changes must be counted together.
    auto& session = sessions[std::string{save_key}];
    if (!session || session->directory != directory) {
        if (HasNoProgress(directory)) {
            // Started without PrepareLaunch: see there.
            if (const auto status = store.ForgetHead(directory); status != Status::Success) {
                ReportLocal(status, save_key);
            }
        }
        session = std::make_shared<SaveSession>(std::string{save_key}, directory);
    }
    return session;
}

Status SyncManager::Record(SaveSession& session, std::uint64_t generation, Origin origin) {
    auto request = MakeRequest(session.save_key, origin);
    request.still_unchanged = [&session, generation] { return session.IsStill(generation); };
    if (!request.still_unchanged()) {
        return Status::ChangedDuringCopy;
    }
    Status status;
    {
        std::scoped_lock lock{store_mutex};
        Hash id;
        status = TakeSnapshot(store, session.directory, request, &id);
    }
    if (status == Status::ChangedDuringCopy) {
        return status;
    }
    // An empty save is not an error, there is just nothing to keep.
    const bool recorded =
        status == Status::Success || status == Status::Unchanged || status == Status::EmptySave;
    ReportLocal(recorded ? Status::Success : status, session.save_key);
    auto since = SteadyClock::now();
    if (recorded) {
        std::scoped_lock lock{sessions_mutex};
        session.recorded = std::max(session.recorded, generation);
        session.missed_commits = 0;
        if (session.committed && *session.committed <= generation) {
            since = session.committed_at;
            session.committed.reset();
        }
    }
    if (status == Status::Success) {
        WakeUploads(1, since);
    }
    return recorded ? Status::Success : status;
}

void SyncManager::Commit(SaveSession& session) {
    const auto start = SteadyClock::now();
    const std::uint64_t generation = session.generation;
    bool wait = false;
    {
        std::scoped_lock lock{sessions_mutex};
        if (generation == session.recorded) {
            return;
        }
        if (session.committed && *session.committed != generation) {
            // The game wrote again before the previous commit could be recorded.
            wait = ++session.missed_commits >= options.max_missed_commits;
        }
        if (session.committed != generation) {
            session.committed_at = start;
        }
        session.committed = generation;
        ++commits;
    }
    if (!wait) {
        sessions_changed.notify_all();
        return;
    }
    static_cast<void>(Record(session, generation, Origin::Commit));
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::microseconds>(SteadyClock::now() - start);
    std::scoped_lock lock{state_mutex};
    state.longest_wait = std::max(state.longest_wait, elapsed);
}

Status SyncManager::CloseSaves() {
    std::vector<std::shared_ptr<SaveSession>> closed;
    {
        std::scoped_lock lock{sessions_mutex};
        for (auto& [key, session] : std::exchange(sessions, {})) {
            if (session->generation != session->recorded) {
                closed.push_back(std::move(session));
            }
        }
    }
    Status result = Status::Success;
    for (const auto& session : closed) {
        const auto status = Record(*session, session->generation, Origin::Shutdown);
        if (status != Status::Success) {
            ReportLocal(status, session->save_key);
            if (result == Status::Success) {
                result = status;
            }
        }
    }
    return result;
}

void SyncManager::SnapshotLoop(std::stop_token stop) {
    struct Job {
        std::shared_ptr<SaveSession> session;
        std::uint64_t generation;
        Origin origin;
    };
    // After a failure, such as a full disk, a save is not read again in a tight loop.
    std::map<std::string, SteadyClock::time_point, std::less<>> postponed;

    std::unique_lock lock{sessions_mutex};
    while (!stop.stop_requested()) {
        const auto seen = commits;
        const auto now = SteadyClock::now();
        auto wake = SteadyClock::time_point::max();
        std::vector<Job> jobs;
        for (const auto& [key, session] : sessions) {
            const std::uint64_t generation = session->generation;
            if (generation == session->recorded) {
                continue;
            }
            const auto delay = postponed.find(key);
            const auto not_before =
                delay == postponed.end() ? SteadyClock::time_point{} : delay->second;
            if (session->committed == generation) {
                if (now >= not_before) {
                    jobs.push_back({session, generation, Origin::Commit});
                } else {
                    wake = std::min(wake, not_before);
                }
                continue;
            }
            const auto idle =
                std::max(session->last_change.load() + options.idle_delay, not_before);
            if (session->active == 0 && now >= idle) {
                jobs.push_back({session, generation, Origin::Idle});
            } else {
                wake = std::min(wake, std::max(idle, now + std::chrono::milliseconds{20}));
            }
        }
        if (jobs.empty()) {
            if (wake == SteadyClock::time_point::max()) {
                // Writes do not wake this thread up, to stay cheap: look for them regularly.
                wake = now + options.idle_delay;
            }
            sessions_changed.wait_until(lock, stop, wake, [this, seen] { return commits != seen; });
            continue;
        }
        lock.unlock();
        for (const auto& job : jobs) {
            const auto status = Record(*job.session, job.generation, job.origin);
            // Files that change without the game being involved also deserve a pause.
            const bool disturbed =
                status == Status::ChangedDuringCopy && job.session->generation != job.generation;
            if (status == Status::Success || disturbed) {
                postponed.erase(job.session->save_key);
            } else {
                postponed[job.session->save_key] = SteadyClock::now() + options.first_retry;
            }
        }
        lock.lock();
    }
}

void SyncManager::UploadLoop(std::stop_token stop) {
    // Its own instance: a slow network must not prevent recording new versions.
    VersionStore upload_store{options.root / "store", options.cloud_folder};
    CloudTransfer transfer{upload_store, uploads};
    auto retry_delay = options.first_retry;
    bool checked = !options.check_folder;

    while (!stop.stop_requested()) {
        std::uint64_t request{};
        {
            std::scoped_lock lock{state_mutex};
            request = upload_requests;
        }
        // Known before the network answers: the user must not believe that everything was sent.
        const auto saves = upload_store.ListSaves();
        std::size_t pending = 0;
        for (const auto& save_key : saves) {
            pending += upload_store.CountPending(save_key);
        }
        {
            std::scoped_lock lock{state_mutex};
            state.pending = pending;
        }
        pending = 0;
        CloudTransfer::UploadResult total;
        std::map<std::string, Status, std::less<>> errors;
        if (!checked) {
            // Sending to a folder that was emptied, or that has another key, would look like a
            // success.
            total.cloud = options.check_folder(false);
            checked = total.cloud == CloudStatus::Success;
        }
        for (const auto& save_key : saves) {
            if (total.cloud == CloudStatus::Success && !stop.stop_requested()) {
                const auto result = transfer.UploadPending(save_key);
                total.cloud = result.cloud;
                total.uploaded += result.uploaded;
                if (result.local != Status::Success) {
                    errors.emplace(save_key, result.local);
                }
            }
            pending += upload_store.CountPending(save_key);
        }

        std::unique_lock lock{state_mutex};
        state.pending = pending;
        state.cloud = total.cloud;
        if (total.uploaded != 0) {
            state.last_upload = SystemClock::now();
        }
        if (pending == 0 && upload_requests == request && pending_since) {
            state.last_delay = std::chrono::duration_cast<std::chrono::milliseconds>(
                SteadyClock::now() - *pending_since);
            pending_since.reset();
        }
        upload_errors = std::move(errors);
        ShowLocalError();
        if (total.cloud == CloudStatus::NotFound) {
            checked = !options.check_folder;
        }
        uploads_done = request;
        state.checking = upload_requests != request;
        uploads_changed.notify_all();
        const auto new_request = [this, request] { return upload_requests != request; };
        // Something may still be waiting without any error, when a file could not be read.
        if (total.cloud == CloudStatus::Success && upload_errors.empty() && pending == 0) {
            retry_delay = options.first_retry;
            uploads_changed.wait(lock, stop, new_request);
        } else {
            if (total.cloud == CloudStatus::Success && total.uploaded != 0) {
                // More came in the meantime: that is not a failure.
                retry_delay = options.first_retry;
            }
            // A new version is worth an early attempt, except when the user has to act first.
            const auto delay =
                total.cloud == CloudStatus::Rejected ? options.last_retry : retry_delay;
            uploads_changed.wait_for(lock, stop, delay, new_request);
            retry_delay = std::min(retry_delay * 2, options.last_retry);
        }
    }
}

Status SyncManager::RecordSave(std::string_view save_key, const std::filesystem::path& directory) {
    std::scoped_lock lock{store_mutex};
    auto request = MakeRequest(save_key, Origin::Untracked);
    request.still_unchanged = [this, save_key] {
        std::scoped_lock sessions_lock{sessions_mutex};
        return !sessions.contains(save_key);
    };
    if (IsUnrecovered(save_key)) {
        ReportLocal(Status::Interrupted, save_key);
        return Status::Interrupted;
    }
    if (!request.still_unchanged()) {
        return Status::ChangedDuringCopy;
    }
    Hash id;
    auto status = TakeSnapshot(store, directory, request, &id);
    if (status == Status::EmptySave) {
        // What a game writes there next is a new progress, see PrepareLaunch.
        if (const auto forgotten = store.ForgetHead(directory); forgotten != Status::Success) {
            status = forgotten;
        }
    }
    if (status == Status::ChangedDuringCopy) {
        return status;
    }
    if (status == Status::Success) {
        WakeUploads(1);
    }
    const bool recorded =
        status == Status::Success || status == Status::Unchanged || status == Status::EmptySave;
    ReportLocal(recorded ? Status::Success : status, save_key);
    return status;
}

CloudStatus SyncManager::FetchHistory(VersionStore& view, std::string_view save_key,
                                      CloudTransfer::RemoteState* out_state) {
    const auto status = CloudTransfer{view, questions}.FetchHistory(save_key, out_state);
    if (status != CloudStatus::Success || (!out_state->missing && !out_state->damaged)) {
        return status;
    }
    if (options.check_folder) {
        if (const auto folder = options.check_folder(true); folder != CloudStatus::Success) {
            std::scoped_lock lock{state_mutex};
            state.cloud = folder;
            return folder;
        }
    }
    if (out_state->missing) {
        ReportLocal(view.ForgetReceipts(save_key), save_key);
        WakeUploads(0);
    }
    return CloudStatus::Success;
}

LaunchPlan SyncManager::PrepareLaunch(std::string_view save_key,
                                      const std::filesystem::path& directory) {
    std::scoped_lock lock{store_mutex};
    LaunchPlan plan;
    if (IsUnrecovered(save_key)) {
        plan.action = LaunchAction::LocalError;
        plan.error = Status::Interrupted;
        return plan;
    }

    // Changes made while nobody was watching: a crash, an import, another program.
    Hash local;
    const auto status =
        TakeSnapshot(store, directory, MakeRequest(save_key, Origin::Untracked), &local);
    if (status == Status::Success) {
        WakeUploads(1);
    } else if (status != Status::Unchanged && status != Status::EmptySave) {
        plan.action = LaunchAction::LocalError;
        plan.error = status;
        return plan;
    }
    // An older failure is over.
    ReportLocal(Status::Success, save_key);

    if (status == Status::EmptySave) {
        // A game that starts again from nothing does not continue what was there.
        if (const auto forgotten = store.ForgetHead(directory); forgotten != Status::Success) {
            plan.action = LaunchAction::LocalError;
            plan.error = forgotten;
            return plan;
        }
    }

    CloudTransfer::RemoteState remote;
    if (FetchHistory(store, save_key, &remote) == CloudStatus::Success) {
        plan.cloud_checked = true;
        plan.damaged = remote.damaged;
    } else {
        // This computer may still keep more than what the directory holds.
        remote.heads.clear();
    }
    const auto nothing_to_choose =
        plan.cloud_checked ? LaunchAction::Play : LaunchAction::CloudUnavailable;
    // The same ancestors are looked at again and again. What they hold is too large to be kept.
    struct Known {
        std::optional<Version> version;
        std::optional<Hash> contents;
    };
    std::unordered_map<Hash, Known> loaded;
    const auto look = [&](const Hash& id) -> const Known& {
        const auto [it, added] = loaded.try_emplace(id);
        if (added) {
            if (auto version = store.LoadVersion(save_key, id)) {
                it->second.contents = HashContents(*version);
                version->contents = {};
                it->second.version = std::move(version);
            }
        }
        return it->second;
    };
    const auto load = [&look](const Hash& id) { return look(id).version; };
    const auto contents = [&look](const Hash& id) { return look(id).contents; };
    const auto compare = [&](const Hash& mine, const Hash& theirs) {
        return CompareProgress(mine, theirs, load, contents);
    };
    if (status != Status::EmptySave) {
        // Another computer chose the save this one already has.
        for (const auto& other : remote.heads) {
            if (contents(local) && contents(local) == contents(other) &&
                Compare(local, other, load) == Relation::RemoteNewer &&
                store.SetHead(save_key, directory, other) == Status::Success) {
                local = other;
            }
        }
    }
    // Versions that were never sent count too. Every computer must see them in the same order:
    // among identical ones the first stands for the others, and a choice of the user goes first.
    const auto order = [&](const Hash& id) {
        const auto version = load(id);
        return std::pair{!version || !IsDeliberate(version->origin), id};
    };
    auto candidates = std::move(remote.heads);
    candidates.append_range(store.ListHeads(save_key));
    std::ranges::sort(candidates, {}, order);
    candidates.erase(std::ranges::unique(candidates).begin(), candidates.end());
    const auto all = candidates;
    std::erase_if(candidates, [&](const Hash& id) {
        return std::ranges::any_of(all, [&](const Hash& other) {
            return Compare(id, other, load) == Relation::RemoteNewer;
        });
    });
    const auto is_covered = [&](const Hash& id, const Hash& other) {
        const auto relation = compare(id, other);
        return relation == Relation::Same || relation == Relation::RemoteNewer;
    };
    // Step by step: what is older than an older one is older too.
    const auto newer_than = [&](const Hash& start) {
        std::vector<Hash> found;
        for (std::size_t i = 0; i <= found.size(); ++i) {
            const auto from = i == 0 ? start : found[i - 1];
            for (const auto& other : candidates) {
                if (!std::ranges::contains(found, other) && is_covered(from, other)) {
                    found.push_back(other);
                }
            }
        }
        return found;
    };
    std::unordered_map<Hash, std::vector<Hash>> newer;
    for (const auto& id : candidates) {
        newer.emplace(id, newer_than(id));
    }
    // Only those that nothing else replaces are left, each save once.
    for (const auto& id : candidates) {
        const bool replaced = std::ranges::any_of(newer.at(id), [&](const Hash& other) {
            return !std::ranges::contains(newer.at(other), id);
        });
        const bool listed = std::ranges::any_of(plan.versions, [&](const Hash& other) {
            return contents(id) && contents(id) == contents(other);
        });
        if (!replaced && !listed) {
            plan.versions.push_back(id);
        }
    }
    if (status != Status::EmptySave) {
        // The same save may have another past there: what comes next must continue that one.
        for (const auto& other : plan.versions) {
            if (other != local && contents(local) && contents(local) == contents(other) &&
                store.SetHead(save_key, directory, other) == Status::Success) {
                local = other;
                break;
            }
        }
    }
    if (status == Status::EmptySave) {
        plan.action = plan.versions.empty()       ? nothing_to_choose
                      : plan.versions.size() == 1 ? LaunchAction::OfferRestore
                                                  : LaunchAction::Conflict;
        return plan;
    }

    // One that is older than the local one is only still there if something else competes with it:
    // leaving it out now would only delay the question.
    std::erase_if(plan.versions,
                  [&](const Hash& other) { return compare(local, other) == Relation::Same; });
    if (plan.versions.empty()) {
        plan.action = nothing_to_choose;
        return plan;
    }
    plan.local = local;
    const auto newer_than_local = newer_than(local);
    const bool replaces_local = std::ranges::any_of(plan.versions, [&](const Hash& other) {
        // Otherwise each of them went through the other: neither is older.
        return std::ranges::contains(newer_than_local, other) &&
               !std::ranges::contains(newer.at(other), local);
    });
    if (plan.versions.size() == 1 && replaces_local) {
        plan.action = LaunchAction::Update;
        return plan;
    }
    plan.action = LaunchAction::Conflict;
    if (!replaces_local) {
        plan.versions.push_back(local);
    }
    return plan;
}

SyncManager::ApplyResult SyncManager::Update(std::string_view save_key,
                                             const std::filesystem::path& directory,
                                             const Hash& version) {
    {
        std::scoped_lock lock{sessions_mutex};
        if (sessions.contains(save_key)) {
            // The game is running: its save must not change under it.
            return {.local = Status::Interrupted};
        }
    }
    std::scoped_lock lock{store_mutex};
    if (store.VerifyVersion(save_key, version) != Status::Success) {
        const auto result = CloudTransfer{store, questions}.Download(save_key, version);
        if (result.cloud != CloudStatus::Success || result.local != Status::Success) {
            return {.cloud = result.cloud, .local = result.local};
        }
    }
    // A game may have started during the download. None can open its save during the replacement.
    std::scoped_lock sessions_lock{sessions_mutex};
    if (sessions.contains(save_key)) {
        return {.local = Status::Interrupted};
    }
    const auto status = restorer.Restore(
        {.save_key = std::string{save_key}, .version = version, .save_directory = directory});
    if (restorer.IsInterrupted(save_key) && !std::ranges::contains(unrecovered, save_key)) {
        unrecovered.emplace_back(save_key);
    }
    WakeUploads(0);
    return {.local = status};
}

SyncManager::ApplyResult SyncManager::Choose(std::string_view save_key,
                                             const std::filesystem::path& directory,
                                             const Hash& chosen, std::vector<Hash> replaced) {
    {
        std::scoped_lock lock{sessions_mutex};
        if (sessions.contains(save_key)) {
            return {.local = Status::Interrupted};
        }
    }
    Hash derived;
    {
        std::scoped_lock lock{store_mutex};
        if (store.VerifyVersion(save_key, chosen) != Status::Success) {
            const auto result = CloudTransfer{store, questions}.Download(save_key, chosen);
            if (result.cloud != CloudStatus::Success || result.local != Status::Success) {
                return {.cloud = result.cloud, .local = result.local};
            }
        }
        // What is on the disk is replaced too. Leaving it out would look like a conflict.
        Hash current;
        const auto snapshot =
            TakeSnapshot(store, directory, MakeRequest(save_key, Origin::Untracked), &current);
        if (snapshot == Status::Success || snapshot == Status::Unchanged) {
            if (!std::ranges::contains(replaced, current)) {
                replaced.push_back(current);
            }
        } else if (snapshot != Status::EmptySave) {
            return {.local = snapshot};
        }
        std::erase(replaced, chosen);
        // Whether separate progress is brought together, or the user only goes to another version.
        const auto load = [&](const Hash& id) { return store.LoadVersion(save_key, id); };
        const bool merge =
            replaced.size() > 1 || std::ranges::any_of(replaced, [&](const Hash& other) {
                const auto relation = Compare(chosen, other, load);
                return relation == Relation::Diverged || relation == Relation::Unknown;
            });
        // A version only has so many parents: bring them together step by step.
        while (replaced.size() >= MaxParents) {
            const auto end = replaced.begin() + (MaxParents - 1);
            std::vector<Hash> some{replaced.begin(), end};
            some.push_back(chosen);
            Hash step;
            if (const auto status = DeriveVersion(store, MakeRequest(save_key, Origin::Merge),
                                                  chosen, std::move(some), &step);
                status != Status::Success) {
                return {.local = status};
            }
            replaced.erase(replaced.begin(), end);
            replaced.push_back(std::move(step));
        }
        // The chosen one is replaced as well, by its own copy: left out, it would compete with it.
        replaced.push_back(chosen);
        const auto status =
            DeriveVersion(store, MakeRequest(save_key, merge ? Origin::Merge : Origin::Restore),
                          chosen, std::move(replaced), &derived);
        if (status != Status::Success) {
            return {.local = status};
        }
        if (chosen == current) {
            // The right files are already in place.
            const auto moved = store.SetHead(save_key, directory, derived);
            WakeUploads(1);
            return {.local = moved};
        }
    }
    return Update(save_key, directory, derived);
}

CloudStatus SyncManager::ListSaves(std::vector<std::string>* out_keys) {
    std::vector<std::string> remote;
    // Its own instance, as below: a game may be running, and must not wait for the network.
    VersionStore view{options.root / "store", options.cloud_folder};
    const auto result = CloudTransfer{view, questions}.ListSaves(&remote);
    std::set<std::string> keys{remote.begin(), remote.end()};
    keys.insert_range(view.ListSaves());
    out_keys->assign(keys.begin(), keys.end());
    return result;
}

CloudStatus SyncManager::GetHistory(std::string_view save_key,
                                    std::vector<VersionInfo>* out_versions, bool* out_damaged,
                                    const std::filesystem::path& directory) {
    VersionStore view{options.root / "store", options.cloud_folder};
    CloudTransfer::RemoteState remote;
    const auto result = FetchHistory(view, save_key, &remote);
    if (out_damaged) {
        *out_damaged = remote.damaged;
    }
    const auto local = view.ListVersions(save_key);
    const std::set<Hash> complete{local.begin(), local.end()};
    std::set<Hash> all{complete};
    all.insert(remote.versions.begin(), remote.versions.end());
    std::optional<Hash> head;
    if (!directory.empty()) {
        static_cast<void>(view.GetHead(save_key, directory, &head));
    }

    out_versions->clear();
    std::map<Hash, std::vector<Hash>> parents;
    std::map<Hash, std::size_t> replacements;
    for (const auto& id : all) {
        const auto version = view.LoadVersion(save_key, id);
        if (!version) {
            continue;
        }
        VersionInfo info{.id = id,
                         .created = version->created,
                         .device = version->device,
                         .origin = version->origin,
                         .in_cloud = std::ranges::contains(remote.versions, id) ||
                                     view.HasReceipt(save_key, id),
                         .on_this_computer = complete.contains(id),
                         .current = head == id};
        for (const auto& file : version->contents.files) {
            info.size += file.digest.size;
        }
        const std::set<Hash> unique{version->parents.begin(), version->parents.end()};
        parents.emplace(id, std::vector<Hash>{unique.begin(), unique.end()});
        for (const auto& parent : unique) {
            ++replacements[parent];
        }
        out_versions->push_back(std::move(info));
    }
    // Clocks only decide how versions are presented, and never put one before what replaces it.
    const auto older = [out_versions](std::size_t a, std::size_t b) {
        return (*out_versions)[a].created < (*out_versions)[b].created;
    };
    std::priority_queue<std::size_t, std::vector<std::size_t>, decltype(older)> ready{older};
    std::map<Hash, std::size_t> positions;
    for (std::size_t i = 0; i < out_versions->size(); ++i) {
        auto& info = (*out_versions)[i];
        positions.emplace(info.id, i);
        info.latest = !replacements.contains(info.id);
        if (info.latest) {
            ready.push(i);
        }
    }
    std::vector<VersionInfo> sorted;
    while (!ready.empty()) {
        const auto position = ready.top();
        ready.pop();
        for (const auto& parent : parents[(*out_versions)[position].id]) {
            if (const auto it = positions.find(parent);
                it != positions.end() && --replacements[parent] == 0) {
                ready.push(it->second);
            }
        }
        sorted.push_back(std::move((*out_versions)[position]));
    }
    *out_versions = std::move(sorted);
    return result;
}

SyncManager::ApplyResult SyncManager::Export(std::string_view save_key, const Hash& version,
                                             const std::filesystem::path& directory) {
    std::error_code ec;
    if (std::filesystem::exists(directory, ec) && !std::filesystem::is_empty(directory, ec)) {
        return {.local = Status::IoError};
    }
    VersionStore view{options.root / "store", options.cloud_folder};
    if (view.VerifyVersion(save_key, version) != Status::Success) {
        const auto result = CloudTransfer{view, questions}.Download(save_key, version);
        if (result.cloud != CloudStatus::Success || result.local != Status::Success) {
            return {.cloud = result.cloud, .local = result.local};
        }
    }
    const auto loaded = view.LoadVersion(save_key, version);
    std::scoped_lock lock{store_mutex};
    return {.local = loaded ? restorer.Export(*loaded, directory) : Status::Corrupted};
}

bool SyncManager::IsUnrecovered(std::string_view save_key) const {
    std::scoped_lock lock{sessions_mutex};
    return std::ranges::contains(unrecovered, save_key);
}

std::vector<std::string> SyncManager::UnrecoveredSaves() const {
    std::scoped_lock lock{sessions_mutex};
    return unrecovered;
}

SyncState SyncManager::GetState() const {
    std::scoped_lock lock{state_mutex};
    return state;
}

void SyncManager::RetryUploads() {
    WakeUploads(0);
}

bool SyncManager::WaitForUploads(std::chrono::milliseconds timeout) {
    std::unique_lock lock{state_mutex};
    return uploads_changed.wait_for(
        lock, timeout, [this] { return uploads_done == upload_requests && state.pending == 0; });
}

} // namespace CloudSync
