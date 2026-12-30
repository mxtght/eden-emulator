// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "cloud_sync/version.h"

namespace CloudSync {

namespace {

constexpr std::string_view Header = "eden-save-version 1";
/// Files are held in memory while they travel.
constexpr std::uint64_t MaxFileSize = 2ULL * 1024 * 1024 * 1024;

constexpr std::array OriginNames{
    std::pair{Origin::Commit, std::string_view{"commit"}},
    std::pair{Origin::Idle, std::string_view{"idle"}},
    std::pair{Origin::Shutdown, std::string_view{"shutdown"}},
    std::pair{Origin::Untracked, std::string_view{"untracked"}},
    std::pair{Origin::Restore, std::string_view{"restore"}},
    std::pair{Origin::Merge, std::string_view{"merge"}},
};

bool IsKeyText(std::string_view text) {
    return !text.empty() && text.size() <= 128 && std::ranges::all_of(text, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
}

template <typename T>
std::optional<T> ParseNumber(std::string_view text) {
    T value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

/// Splits off the text before the separator.
std::string_view Take(std::string_view& text, char separator) {
    const auto position = text.find(separator);
    const auto taken = text.substr(0, position);
    text.remove_prefix(position == std::string_view::npos ? text.size() : position + 1);
    return taken;
}

bool AreValid(const Contents& contents) {
    const auto safe = [](const auto& path) { return IsSafeRelativePath(path); };
    const auto small = [](const FileEntry& file) { return file.digest.size <= MaxFileSize; };
    const auto strictly_sorted = [](const auto& range, auto projection) {
        return std::ranges::adjacent_find(range, std::ranges::greater_equal{}, projection) ==
               range.end();
    };
    return std::ranges::all_of(contents.files, safe, &FileEntry::path) &&
           std::ranges::all_of(contents.files, small) &&
           std::ranges::all_of(contents.directories, safe) &&
           strictly_sorted(contents.files, &FileEntry::path) &&
           strictly_sorted(contents.directories, std::identity{});
}

enum class Search { Found, Absent, Incomplete };

/// Looks for an ancestor of start.
Search FindAncestor(const Hash& start, const Hash& wanted, const VersionLoader& load) {
    std::vector<Hash> pending{start};
    std::unordered_set<Hash> visited{start};
    bool incomplete = false;
    while (!pending.empty()) {
        const auto version = load(pending.back());
        pending.pop_back();
        if (!version) {
            incomplete = true;
            continue;
        }
        for (const auto& parent : version->parents) {
            if (parent == wanted) {
                return Search::Found;
            }
            if (visited.insert(parent).second) {
                pending.push_back(parent);
            }
        }
    }
    return incomplete ? Search::Incomplete : Search::Absent;
}

} // Anonymous namespace

bool IsSaveKey(std::string_view key) {
    // Windows would not let such a directory be used.
    return IsKeyText(key) && IsSafeRelativePath(key);
}

std::vector<Hash> SortByAncestry(const ParentsOf& parents) {
    std::unordered_map<Hash, std::vector<Hash>> children;
    std::unordered_map<Hash, std::size_t> missing;
    std::vector<Hash> sorted;
    for (const auto& [id, list] : parents) {
        const std::set<Hash> known{list.begin(), list.end()};
        std::size_t count = 0;
        for (const auto& parent : known) {
            if (parents.contains(parent)) {
                children[parent].push_back(id);
                ++count;
            }
        }
        if (count == 0) {
            sorted.push_back(id);
        } else {
            missing[id] = count;
        }
    }
    // A hash cannot contain itself: there is no cycle, and everything gets sorted.
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        for (const auto& child : children[sorted[i]]) {
            if (--missing[child] == 0) {
                sorted.push_back(child);
            }
        }
    }
    return sorted;
}

std::string Serialize(const Version& version) {
    const auto origin =
        std::ranges::find(OriginNames, version.origin, &decltype(OriginNames)::value_type::first);
    std::string text =
        std::format("{}\nsave {}\ndevice {}\ncreated {}\norigin {}\n", Header, version.save_key,
                    version.device, version.created, origin->second);
    for (const auto& parent : version.parents) {
        text += std::format("parent {}\n", parent);
    }
    for (const auto& directory : version.contents.directories) {
        text += std::format("directory {}\n", directory);
    }
    for (const auto& file : version.contents.files) {
        text += std::format("file {} {} {}\n", file.digest.hash, file.digest.size, file.path);
    }
    return text + "end\n";
}

std::optional<Version> ParseVersion(std::string_view text) {
    Version version;
    auto rest = text;
    const auto field = [&rest](std::string_view name) -> std::optional<std::string_view> {
        auto line = Take(rest, '\n');
        return Take(line, ' ') == name ? std::optional{line} : std::nullopt;
    };

    if (Take(rest, '\n') != Header) {
        return std::nullopt;
    }
    const auto key = field("save");
    const auto device = field("device");
    const auto created = field("created");
    const auto origin = field("origin");
    if (!key || !device || !created || !origin) {
        return std::nullopt;
    }
    const auto time = ParseNumber<std::int64_t>(*created);
    const auto known =
        std::ranges::find(OriginNames, *origin, &decltype(OriginNames)::value_type::second);
    if (!IsSaveKey(*key) || !IsKeyText(*device) || !time || known == OriginNames.end()) {
        return std::nullopt;
    }
    version.save_key = *key;
    version.device = *device;
    version.created = *time;
    version.origin = known->first;

    while (true) {
        auto line = Take(rest, '\n');
        const auto name = Take(line, ' ');
        if (name == "parent" && IsHash(line) && version.parents.size() < MaxParents) {
            version.parents.emplace_back(line);
        } else if (name == "directory") {
            version.contents.directories.emplace_back(line);
        } else if (name == "file") {
            const auto hash = Take(line, ' ');
            const auto size = ParseNumber<std::uint64_t>(Take(line, ' '));
            if (!IsHash(hash) || !size) {
                return std::nullopt;
            }
            version.contents.files.push_back({std::string{line}, {Hash{hash}, *size}});
        } else if (name == "end") {
            break;
        } else {
            return std::nullopt;
        }
    }
    // Serializing again catches everything the grammar above tolerates, such as a wrong order.
    if (!AreValid(version.contents) || version.contents.files.empty() ||
        Serialize(version) != text) {
        return std::nullopt;
    }
    return version;
}

Relation Compare(const Hash& local, const Hash& remote, const VersionLoader& load) {
    if (local == remote) {
        return Relation::Same;
    }
    const auto remote_descends = FindAncestor(remote, local, load);
    if (remote_descends == Search::Found) {
        return Relation::RemoteNewer;
    }
    const auto local_descends = FindAncestor(local, remote, load);
    if (local_descends == Search::Found) {
        return Relation::LocalNewer;
    }
    return remote_descends == Search::Incomplete || local_descends == Search::Incomplete
               ? Relation::Unknown
               : Relation::Diverged;
}

bool IsDeliberate(Origin origin) {
    return origin == Origin::Restore || origin == Origin::Merge;
}

std::optional<Hash> HashContents(const Version& version) {
    return HashBytes(Serialize({.save_key = version.save_key, .contents = version.contents}));
}

Relation CompareProgress(const Hash& local, const Hash& remote, const VersionLoader& load,
                         const ContentsLoader& contents) {
    const auto relation = Compare(local, remote, load);
    if (relation != Relation::Diverged && relation != Relation::Unknown) {
        return relation;
    }
    const auto mine = contents(local);
    const auto theirs = contents(remote);
    if (!mine || !theirs) {
        return relation;
    }
    if (*mine == *theirs) {
        return Relation::Same;
    }
    const auto is_older = [&](const Hash& id, const Hash& held, const Hash& other) {
        const auto version = load(id);
        if (!version) {
            return false;
        }
        // A choice made on purpose is only older than the same choice, made knowing as much.
        const auto counts = [&](const Hash& past) {
            return !IsDeliberate(version->origin) ||
                   std::ranges::all_of(version->parents, [&](const Hash& parent) {
                       return FindAncestor(past, parent, load) == Search::Found;
                   });
        };
        std::vector<Hash> pending{other};
        std::unordered_set<Hash> visited{other};
        while (!pending.empty()) {
            const auto next = load(pending.back());
            pending.pop_back();
            if (!next) {
                continue;
            }
            for (const auto& parent : next->parents) {
                if (visited.insert(parent).second) {
                    if (contents(parent) == held && counts(parent)) {
                        return true;
                    }
                    pending.push_back(parent);
                }
            }
        }
        return false;
    };
    const bool local_older = is_older(local, *mine, remote);
    if (local_older == is_older(remote, *theirs, local)) {
        return relation;
    }
    return local_older ? Relation::RemoteNewer : Relation::LocalNewer;
}

} // namespace CloudSync
