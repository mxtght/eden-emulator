// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <functional>
#include <set>
#include <shared_mutex>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <queue>

#include "cloud_sync/cloud_cleaner.h"
#include "cloud_sync/directory_util.h"
#include "cloud_sync/history.h"
#include "cloud_sync/retention.h"
#include "cloud_sync/sync_manager.h"

namespace CloudSync {

using SteadyClock = std::chrono::steady_clock;
using SystemClock = std::chrono::system_clock;

SyncManager::SyncManager(SyncOptions options_, CloudProvider& uploads_, CloudProvider& questions_)
    : options{std::move(options_)}, uploads{uploads_}, questions{questions_},
      store{options.root / "store", options.cloud_folder, receipt_guard},
      restorer{store, options.work_root},
      limits{options.root / "limits", options.cloud_folder, options.device},
      unrecovered{restorer.Recover()} {
    state.limits = limits.Get();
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
        // What the game does now would look like the continuation of the save that
        // was replaced.
        ReportLocal(Status::Interrupted, save_key);
        return nullptr;
    }
    // A game may open the same save several times: its changes must be counted
    // together.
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
    // After a failure, such as a full disk, a save is not read again in a tight
    // loop.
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
                // Writes do not wake this thread up, to stay cheap: look for them
                // regularly.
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
    VersionStore upload_store{options.root / "store", options.cloud_folder, receipt_guard};
    CloudTransfer transfer{upload_store, uploads, options.safety_clock};
    CloudCleaner cleaner{upload_store, uploads, transfer, options.safety_clock};
    auto retry_delay = options.first_retry;
    bool checked = !options.check_folder;
    bool answered = false;
    bool limits_checked = false;
    std::uint64_t limits_seen{};
    std::optional<std::uint64_t> usage;
    SteadyClock::time_point next_measure{};
    // Until then, the service may not count the last changes yet: those of this computer are
    // counted here instead.
    const auto measure_delay = uploads.MeasureDelay();
    auto measure_settled = SteadyClock::now() + measure_delay;
    bool measure_late = measure_delay.count() != 0;
    // What was removed from here lately, and may still be counted.
    std::vector<std::pair<SteadyClock::time_point, std::uint64_t>> freed;
    SteadyClock::time_point last_clean{};
    auto clean_delay = options.clean_delay;
    // Something may be left from last time.
    std::optional<SteadyClock::time_point> next_clean{last_clean};

    while (!stop.stop_requested()) {
        std::uint64_t request{};
        {
            std::scoped_lock lock{state_mutex};
            request = upload_requests;
            if (limit_requests != limits_seen) {
                limits_seen = limit_requests;
                limits_checked = false;
                next_measure = {};
                next_clean = SteadyClock::time_point{};
            }
        }
        const auto new_request = [this, request] { return upload_requests != request; };
        // Known before the network answers: the user must not believe that
        // everything was sent.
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
            // Sending to a folder that was emptied, or that has another key, would
            // look like a success.
            total.cloud = options.check_folder(false);
            checked = total.cloud == CloudStatus::Success;
            answered = answered || checked;
        }
        if (total.cloud == CloudStatus::Success && (!limits_checked || !limits.IsSettled())) {
            total.cloud = limits.Synchronize(uploads);
            limits_checked = total.cloud == CloudStatus::Success;
        }
        const auto shared = limits.Get();
        // Also without network. Not before knowing what the other computers want to keep.
        const bool settled = shared.known && !shared.unreadable && !shared.unsaved;
        const bool pruned = !settled || PruneLocal();
        if (total.cloud == CloudStatus::Success && SteadyClock::now() >= next_measure) {
            // Not knowing the size is no reason not to send.
            if (std::uint64_t size{}; uploads.MeasureUsage(&size) == CloudStatus::Success) {
                const auto now = SteadyClock::now();
                if (!usage || now >= measure_settled) {
                    usage = size;
                    measure_late = measure_late && now < measure_settled;
                } else {
                    // This computer never stops sending: what the others sent still has to count.
                    std::erase_if(freed, [&](const auto& removal) {
                        return removal.first + measure_delay <= now;
                    });
                    for (const auto& removal : freed) {
                        size -= std::min(size, removal.second);
                    }
                    usage = std::max(*usage, size);
                }
            }
            next_measure = SteadyClock::now() + options.clean_delay;
        }
        const bool blocked = shared.limits.block_uploads && usage &&
                             GetQuotaLevel(shared.limits, *usage) == QuotaLevel::Exceeded;
        for (const auto& save_key : saves) {
            if (total.cloud == CloudStatus::Success && !blocked && !stop.stop_requested()) {
                const auto result = transfer.UploadPending(save_key);
                total.cloud = result.cloud;
                total.uploaded += result.uploaded;
                total.bytes += result.bytes;
                if (result.local != Status::Success) {
                    errors.emplace(save_key, result.local);
                }
            }
            pending += upload_store.CountPending(save_key);
        }

        if (usage) {
            *usage += total.bytes;
        }
        const auto changed = [&] {
            measure_settled = SteadyClock::now() + measure_delay;
            measure_late = measure_delay.count() != 0;
        };
        if (total.bytes != 0) {
            changed();
        }
        if (total.bytes != 0 && !next_clean) {
            next_clean = last_clean + clean_delay;
        }

        std::unique_lock lock{state_mutex};
        state.pending = pending;
        state.cloud = total.cloud;
        answered = answered || usage || total.cloud == CloudStatus::Success;
        state.answered = answered;
        // They may have changed during the uploads.
        state.limits = limits.Get();
        state.usage = usage;
        state.uploads_blocked = blocked;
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
        // Not after a failure: the network would only make the next upload wait.
        if (total.cloud == CloudStatus::Success && next_clean &&
            SteadyClock::now() >= *next_clean && !new_request()) {
            lock.unlock();
            CloudCleaner::Result result;
            // Right before: another computer may have chosen to keep more.
            result.cloud = limits.Synchronize(uploads);
            const auto current = limits.Get();
            if (result.cloud == CloudStatus::Success) {
                if (!current.known || current.unreadable) {
                    result.suspended = true;
                } else if (limits.HasUnsent()) {
                    // What the others want to keep was not taken into account yet.
                    result.stopped = true;
                } else {
                    result = cleaner.Run(current.limits.keep, [&] {
                        std::scoped_lock state_lock{state_mutex};
                        return stop.stop_requested() || new_request();
                    });
                }
            }
            std::uint64_t size{};
            bool measured = false;
            if (result.archived != 0 || result.removed != 0) {
                changed();
                if (measure_delay.count() == 0) {
                    measured = uploads.MeasureUsage(&size) == CloudStatus::Success;
                } else if (usage) {
                    size = *usage + result.added;
                    size -= std::min(size, result.freed);
                    freed.emplace_back(SteadyClock::now(), result.freed);
                    measured = true;
                }
            }
            for (const auto& save_key : result.missing) {
                // Sends again what this computer still has.
                CloudTransfer::RemoteState remote;
                static_cast<void>(FetchHistory(upload_store, save_key, &remote));
            }
            last_clean = SteadyClock::now();
            // Services only allow so many calls a day, and each save takes one.
            clean_delay = std::max<std::chrono::milliseconds>(
                options.clean_delay, options.clean_delay * result.saves / 20);
            next_clean.reset();
            if (result.stopped) {
                next_clean = last_clean + options.resume_clean_delay;
            } else if (result.refused) {
                // Trying again takes many calls. The user may ask for it.
                next_clean = last_clean + clean_delay * 36;
            } else if (result.waiting || result.slow || result.cloud != CloudStatus::Success ||
                       current.unreadable) {
                next_clean = last_clean + clean_delay;
            }
            // The next upload also takes what other computers changed.
            limits_checked = false;
            lock.lock();
            state.limits = limits.Get();
            if (measured) {
                usage = size;
                state.usage = usage;
            }
            if (result.refused) {
                state.cleaning = CleaningState::Refused;
            } else if (result.suspended) {
                state.cleaning = CleaningState::Suspended;
            } else if (result.slow) {
                state.cleaning = CleaningState::Slow;
            } else if (result.cloud == CloudStatus::Success && !result.stopped) {
                state.cleaning = CleaningState::Normal;
            }
            uploads_changed.notify_all();
        }
        auto wake = next_clean.value_or(SteadyClock::time_point::max());
        if (blocked) {
            // Space may have been made from another computer.
            wake = std::min(wake, std::max(next_measure, measure_settled));
        }
        if (measure_late) {
            wake = std::min(wake, std::max(next_measure, measure_settled));
        }
        // Something may still be waiting without any error, when a file could not
        // be read.
        if (total.cloud == CloudStatus::Success && upload_errors.empty() && pruned &&
            limits.IsSettled() && (pending == 0 || blocked)) {
            retry_delay = options.first_retry;
            if (wake == SteadyClock::time_point::max()) {
                uploads_changed.wait(lock, stop, new_request);
            } else {
                uploads_changed.wait_until(lock, stop, wake, new_request);
            }
        } else {
            if (total.cloud == CloudStatus::Success && total.uploaded != 0) {
                // More came in the meantime: that is not a failure.
                retry_delay = options.first_retry;
            }
            // A new version is worth an early attempt, except when the user has to
            // act first.
            const auto delay =
                total.cloud == CloudStatus::Rejected ? options.last_retry : retry_delay;
            uploads_changed.wait_for(lock, stop, delay, new_request);
            retry_delay = std::min(retry_delay * 2, options.last_retry);
        }
    }
}

bool SyncManager::PruneLocal() {
    // Looking for a newer save holds it for as long as the network takes.
    std::unique_lock lock{store_mutex, std::try_to_lock};
    if (!lock) {
        return false;
    }
    const auto keep = limits.Get().limits.keep;
    std::optional<std::unordered_set<Hash>> heads;
    bool removed = false;
    bool complete = true;
    for (const auto& save_key : store.ListSaves()) {
        const auto versions = store.ListVersions(save_key);
        const auto expired =
            versions.size() <= keep
                ? std::vector<Hash>{}
                : Ancestry{versions,
                           [&](const Hash& id) { return store.LoadVersion(save_key, id); }}
                      .Expired(keep);
        auto old = versions;
        std::erase_if(old, [&](const Hash& id) {
            // Never because of a pack: it comes from the cloud.
            return !std::ranges::contains(expired, id);
        });
        if (old.empty() || IsUnrecovered(save_key) || restorer.IsInterrupted(save_key)) {
            continue;
        }
        if (!heads) {
            heads = store.ListDirectoryHeads();
            if (!heads) {
                // One of these versions may be what a save directory holds.
                return false;
            }
        }
        std::erase_if(old, [&](const Hash& id) {
            return heads->contains(id) || held.contains({save_key, id});
        });
        if (!old.empty()) {
            complete = store.Prune(save_key, old) == Status::Success && complete;
            removed = true;
        }
    }
    if (removed || blobs_left) {
        // A copy for the user may be reading them.
        std::unique_lock files{receipt_guard->files, std::try_to_lock};
        const auto status = files ? store.RemoveUnusedBlobs() : Status::Interrupted;
        blobs_left = status != Status::Success;
        std::scoped_lock state_lock{state_mutex};
        state.local_cleaning_blocked = status == Status::Corrupted;
    }
    return complete && !blobs_left;
}

std::shared_ptr<void> SyncManager::Hold(std::string_view save_key, const Hash& version) {
    std::pair entry{std::string{save_key}, version};
    std::scoped_lock lock{store_mutex};
    held.insert(entry);
    return {nullptr, [this, entry = std::move(entry)](std::nullptr_t) {
                {
                    std::scoped_lock store_lock{store_mutex};
                    held.erase(held.find(entry));
                }
                WakeUploads(0);
            }};
}

Status SyncManager::SetLimits(const Limits& new_limits) {
    return ApplyLimits(limits.Set(new_limits));
}

Status SyncManager::ChangeLimits(const Limits& shown, const Limits& chosen) {
    return ApplyLimits(limits.Change(shown, chosen));
}

Status SyncManager::ApplyLimits(Status status) {
    if (status == Status::Success) {
        {
            std::scoped_lock lock{state_mutex};
            state.limits = limits.Get();
        }
        RetryUploads();
    }
    return status;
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
    } else if (status == Status::Unchanged) {
        // What is followed must be complete here, even if it was first read in the cloud.
        if (const auto adopted = Adopt(save_key, id); adopted != Status::Success) {
            status = adopted;
        }
    }
    const bool recorded =
        status == Status::Success || status == Status::Unchanged || status == Status::EmptySave;
    ReportLocal(recorded ? Status::Success : status, save_key);
    return status;
}

CloudStatus SyncManager::FetchHistory(VersionStore& view, std::string_view save_key,
                                      CloudTransfer::RemoteState* out_state) {
    const auto status = CloudTransfer{view, questions}.FetchHistory(save_key, out_state);
    if (status != CloudStatus::Success) {
        return status;
    }
    const bool suspicious = out_state->missing || out_state->damaged;
    if (suspicious && options.check_folder) {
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
    // Only now: the wrong folder says nothing about this save.
    std::scoped_lock lock{state_mutex};
    seen_versions.insert_or_assign(std::string{save_key}, out_state->versions);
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

    // Changes made while nobody was watching: a crash, an import, another
    // program.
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
    if (status == Status::Unchanged) {
        // As in RecordSave. Tried again next time if it fails: the save itself is kept already.
        static_cast<void>(Adopt(save_key, local));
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
    // Versions that were never sent count too.
    auto candidates = remote.heads;
    candidates.append_range(store.ListHeads(save_key));
    if (status != Status::EmptySave) {
        candidates.push_back(local);
    }
    const bool has_save = status != Status::EmptySave;
    const History history{candidates,
                          [&](const Hash& id) { return store.LoadVersion(save_key, id); },
                          has_save ? std::optional{local} : std::nullopt};
    plan.versions = history.Latest();
    plan.twins = history.Twins();
    if (!has_save) {
        plan.action = plan.versions.empty()       ? nothing_to_choose
                      : plan.versions.size() == 1 ? LaunchAction::OfferRestore
                                                  : LaunchAction::Conflict;
        return plan;
    }

    // Another computer has the same save and knows more: what comes next must continue that one.
    const auto better = std::ranges::find_if(plan.versions, [&](const Hash& other) {
        return other != local && history.SameContents(local, other) &&
               history.IsReplaced(local, other);
    });
    if (better != plan.versions.end() && Adopt(save_key, *better) == Status::Success &&
        store.SetHead(save_key, directory, *better) == Status::Success) {
        local = *better;
    }
    const bool is_latest = std::ranges::contains(plan.versions, local);
    if (is_latest && plan.versions.size() == 1) {
        if (!plan.twins.empty()) {
            // Nothing to choose, but what comes next must replace all of them.
            Hash joined;
            if (JoinTwins(save_key, local, plan.twins, &joined) == Status::Success &&
                store.SetHead(save_key, directory, joined) == Status::Success) {
                WakeUploads(1);
            }
        }
        plan.versions.clear();
        plan.twins.clear();
        plan.action = nothing_to_choose;
        return plan;
    }
    plan.local = local;
    const bool replaces_local =
        !is_latest && std::ranges::any_of(plan.versions, [&](const Hash& other) {
            return history.IsReplaced(local, other);
        });
    if (plan.versions.size() == 1 && replaces_local) {
        plan.action = LaunchAction::Update;
        return plan;
    }
    plan.action = LaunchAction::Conflict;
    if (!is_latest && !replaces_local) {
        plan.versions.push_back(local);
    }
    return plan;
}

Status SyncManager::Adopt(std::string_view save_key, const Hash& id) {
    if (std::ranges::contains(store.ListVersions(save_key), id)) {
        return Status::Success;
    }
    const auto version = store.LoadVersion(save_key, id);
    if (!version) {
        return Status::NotFound;
    }
    Hash stored;
    if (const auto status = store.AddVersion(*version, &stored); status != Status::Success) {
        return status;
    }
    if (stored != id) {
        return Status::Corrupted;
    }
    // Only its description was seen in the cloud. Sending it again makes sure that its files are
    // there too.
    WakeUploads(1);
    return Status::Success;
}

CloudTransfer::DownloadResult SyncManager::Download(VersionStore& view, std::string_view save_key,
                                                    const Hash& id) {
    const auto result = CloudTransfer{view, questions}.Download(save_key, id);
    if (result.to_send) {
        WakeUploads(1);
    }
    return result;
}

Status SyncManager::RecordChoice(const SnapshotRequest& request, const Hash& chosen,
                                 std::vector<Hash> replaced, Hash* out_id) {
    // A version only has so many parents: bring them together step by step.
    while (replaced.size() >= MaxParents) {
        const auto end = replaced.begin() + (MaxParents - 1);
        std::vector<Hash> some{replaced.begin(), end};
        some.push_back(chosen);
        auto step_request = request;
        step_request.origin = Origin::Merge;
        Hash step;
        if (const auto status = DeriveVersion(store, step_request, chosen, std::move(some), &step);
            status != Status::Success) {
            return status;
        }
        replaced.erase(replaced.begin(), end);
        replaced.push_back(std::move(step));
    }
    // The chosen one is replaced as well, by its own copy: left out, it would compete with it.
    replaced.push_back(chosen);
    return DeriveVersion(store, request, chosen, std::move(replaced), out_id);
}

Status SyncManager::JoinTwins(std::string_view save_key, const Hash& version,
                              const std::vector<Hash>& twins, Hash* out_id) {
    const auto loaded = store.LoadVersion(save_key, version);
    if (!loaded) {
        return Status::NotFound;
    }
    // This is not progress, and nobody chose anything: it must look like what was played.
    auto request = MakeRequest(save_key, loaded->origin);
    request.created = loaded->created;
    return RecordChoice(request, version, twins, out_id);
}

SyncManager::ApplyResult SyncManager::Update(std::string_view save_key,
                                             const std::filesystem::path& directory,
                                             const Hash& found, const std::vector<Hash>& twins) {
    auto version = found;
    {
        std::scoped_lock lock{sessions_mutex};
        if (sessions.contains(save_key)) {
            // The game is running: its save must not change under it.
            return {.local = Status::Interrupted};
        }
    }
    std::scoped_lock lock{store_mutex};
    if (store.VerifyVersion(save_key, version) != Status::Success) {
        const auto result = Download(store, save_key, version);
        if (result.cloud != CloudStatus::Success || result.local != Status::Success) {
            return {.cloud = result.cloud, .local = result.local};
        }
    } else if (const auto adopted = Adopt(save_key, version); adopted != Status::Success) {
        return {.local = adopted};
    }
    if (!twins.empty()) {
        if (const auto status = JoinTwins(save_key, found, twins, &version);
            status != Status::Success) {
            return {.local = status};
        }
        WakeUploads(1);
    }
    // A game may have started during the download. None can open its save during
    // the replacement.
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
            const auto result = Download(store, save_key, chosen);
            if (result.cloud != CloudStatus::Success || result.local != Status::Success) {
                return {.cloud = result.cloud, .local = result.local};
            }
        }
        // What is on the disk is replaced too. Leaving it out would look like a
        // conflict.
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
        // Whether separate progress is brought together, or the user only goes to
        // another version.
        const auto load = [&](const Hash& id) { return store.LoadVersion(save_key, id); };
        const bool merge =
            replaced.size() > 1 || std::ranges::any_of(replaced, [&](const Hash& other) {
                const auto relation = Compare(chosen, other, load);
                return relation == Relation::Diverged || relation == Relation::Unknown;
            });
        const auto status =
            RecordChoice(MakeRequest(save_key, merge ? Origin::Merge : Origin::Restore), chosen,
                         std::move(replaced), &derived);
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
    // Its own instance, as below: a game may be running, and must not wait for
    // the network.
    VersionStore view{options.root / "store", options.cloud_folder, receipt_guard};
    const auto result = CloudTransfer{view, questions}.ListSaves(&remote);
    std::set<std::string> keys{remote.begin(), remote.end()};
    keys.insert_range(view.ListSaves());
    out_keys->assign(keys.begin(), keys.end());
    return result;
}

CloudStatus SyncManager::GetHistory(std::string_view save_key,
                                    std::vector<VersionInfo>* out_versions, bool* out_damaged,
                                    const std::filesystem::path& directory) {
    VersionStore view{options.root / "store", options.cloud_folder, receipt_guard};
    CloudTransfer::RemoteState remote;
    const auto result = FetchHistory(view, save_key, &remote);
    if (out_damaged) {
        *out_damaged = remote.damaged;
    }
    if (result != CloudStatus::Success) {
        // Forgetting them would make them compete with what the user chooses now.
        std::scoped_lock lock{state_mutex};
        if (const auto it = seen_versions.find(save_key); it != seen_versions.end()) {
            remote.versions = it->second;
        }
    }
    const auto local = view.ListVersions(save_key);
    const std::set<Hash> complete{local.begin(), local.end()};
    std::set<Hash> all{complete};
    all.insert(remote.versions.begin(), remote.versions.end());
    std::optional<Hash> head;
    if (!directory.empty()) {
        static_cast<void>(view.GetHead(save_key, directory, &head));
    }

    // Those about to be removed are not offered any more, except the one in use.
    const Ancestry ancestry{{all.begin(), all.end()},
                            [&](const Hash& id) { return view.LoadVersion(save_key, id); }};
    for (const auto& id : ancestry.Expired(limits.Get().limits.keep)) {
        if (id != head) {
            all.erase(id);
        }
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
                         .in_cloud =
                             std::ranges::contains(remote.versions, id) ||
                             (view.HasReceipt(save_key, id) && !view.IsArchived(save_key, id)),
                         .on_this_computer = complete.contains(id),
                         .current = head == id};
        for (const auto& file : version->contents.files) {
            info.size += file.digest.size;
        }
        // Not only the parents: those between two of these versions may be gone.
        const auto& past = parents.emplace(id, ancestry.Past(id)).first->second;
        for (const auto& older_id : past) {
            ++replacements[older_id];
        }
        out_versions->push_back(std::move(info));
    }
    // Clocks only decide how versions are presented, and never put one before
    // what replaces it.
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
    if (Exists(LongPath(directory)).value_or(true)) {
        const auto entries = ListDirectory(LongPath(directory));
        if (!entries || !entries->empty()) {
            return {.local = Status::IoError};
        }
    }
    // What is downloaded must stay until it is copied, whatever its age.
    std::shared_lock files{receipt_guard->files};
    VersionStore view{options.root / "store", options.cloud_folder, receipt_guard};
    if (view.VerifyVersion(save_key, version) != Status::Success) {
        const auto result = Download(view, save_key, version);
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
    {
        std::scoped_lock lock{state_mutex};
        ++limit_requests;
    }
    WakeUploads(0);
}

bool SyncManager::WaitForUploads(std::chrono::milliseconds timeout) {
    std::unique_lock lock{state_mutex};
    const auto sent = [this] { return uploads_done == upload_requests && state.pending == 0; };
    uploads_changed.wait_for(lock, timeout, [&] {
        return sent() || (uploads_done == upload_requests && state.uploads_blocked);
    });
    return sent();
}

} // namespace CloudSync
