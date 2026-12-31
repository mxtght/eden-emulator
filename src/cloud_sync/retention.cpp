// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <charconv>
#include <format>
#include <map>
#include <tuple>
#include <utility>

#include "cloud_sync/retention.h"

namespace CloudSync {

namespace {

constexpr std::string_view PackHeader = "eden-cloud-sync-pack 1\n";
constexpr std::string_view PackPrefix = "pack-";

using Bits = std::vector<std::uint64_t>;

bool Test(const Bits& bits, std::size_t index) {
    return (bits[index / 64] >> (index % 64) & 1) != 0;
}

void Set(Bits& bits, std::size_t index) {
    bits[index / 64] |= std::uint64_t{1} << (index % 64);
}

void Add(Bits& bits, const Bits& others) {
    for (std::size_t i = 0; i < bits.size(); ++i) {
        bits[i] |= others[i];
    }
}

} // Anonymous namespace

Ancestry::Ancestry(const std::vector<Hash>& versions, const VersionLoader& load) {
    std::unordered_map<Hash, std::size_t> positions;
    for (const auto& id : versions) {
        if (positions.try_emplace(id, entries.size()).second) {
            entries.push_back({.id = id, .past = {}});
        }
    }
    ParentsOf graph;
    std::vector<Hash> pending{versions};
    while (!pending.empty()) {
        const auto id = std::move(pending.back());
        pending.pop_back();
        if (graph.contains(id)) {
            continue;
        }
        const auto version = load(id);
        if (!version) {
            missing.insert(id);
        } else if (const auto it = positions.find(id); it != positions.end()) {
            entries[it->second].created = version->created;
        }
        auto& parents = graph[id];
        if (version) {
            parents = version->parents;
            pending.insert(pending.end(), parents.begin(), parents.end());
        }
    }
    std::unordered_map<Hash, Bits> pasts;
    for (const auto& id : SortByAncestry(graph)) {
        Bits past((entries.size() + 63) / 64);
        for (const auto& parent : graph[id]) {
            Add(past, pasts[parent]);
            if (const auto it = positions.find(parent); it != positions.end()) {
                Set(past, it->second);
            }
        }
        if (const auto it = positions.find(id); it != positions.end()) {
            entries[it->second].past = past;
        }
        pasts.insert_or_assign(id, std::move(past));
    }
}

std::vector<Hash> Ancestry::Heads() const {
    Bits replaced((entries.size() + 63) / 64);
    for (const auto& entry : entries) {
        Add(replaced, entry.past);
    }
    std::vector<Hash> heads;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (!Test(replaced, i)) {
            heads.push_back(entries[i].id);
        }
    }
    return heads;
}

std::vector<Hash> Ancestry::Past(const Hash& id) const {
    std::vector<Hash> past;
    if (const auto entry = std::ranges::find(entries, id, &Entry::id); entry != entries.end()) {
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (Test(entry->past, i)) {
                past.push_back(entries[i].id);
            }
        }
    }
    return past;
}

std::vector<Hash> Ancestry::Expired(std::size_t keep) const {
    const auto date = [](const Entry& entry) { return std::tie(entry.created, entry.id); };
    std::vector<Hash> expired;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        std::size_t later = 0;
        bool replaced = false;
        for (std::size_t j = 0; j < entries.size(); ++j) {
            if (i == j) {
                continue;
            }
            if (Test(entries[j].past, i)) {
                replaced = true;
                ++later;
            } else if (!Test(entries[i].past, j) && date(entries[j]) > date(entries[i])) {
                ++later;
            }
        }
        if (replaced && later >= keep) {
            expired.push_back(entries[i].id);
        }
    }
    return expired;
}

std::string Serialize(const Pack& pack) {
    // Sorted, whatever the order they were found in.
    const std::map<std::string_view, std::string_view> sorted{pack.versions.begin(),
                                                              pack.versions.end()};
    std::string text{PackHeader};
    for (const auto& [id, version] : sorted) {
        text += std::format("{}\n", version.size());
        text += version;
    }
    return text;
}

std::optional<Pack> ParsePack(std::string_view save_key, std::string_view text) {
    if (!text.starts_with(PackHeader)) {
        return std::nullopt;
    }
    auto rest = text.substr(PackHeader.size());
    Pack pack;
    while (!rest.empty()) {
        std::size_t size{};
        const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), size);
        const auto digits = static_cast<std::size_t>(end - rest.data());
        if (error != std::errc{} || digits >= rest.size() || rest[digits] != '\n' ||
            size > rest.size() - digits - 1) {
            return std::nullopt;
        }
        const auto version = rest.substr(digits + 1, size);
        rest.remove_prefix(digits + 1 + size);
        const auto parsed = ParseVersion(version);
        auto id = HashBytes(version);
        if (!parsed || !id || parsed->save_key != save_key) {
            return std::nullopt;
        }
        pack.versions.emplace(std::move(*id), version);
    }
    // Two texts for the same pack would let two of them remove each other.
    return pack.versions.empty() || Serialize(pack) != text ? std::nullopt
                                                            : std::optional{std::move(pack)};
}

std::vector<Pack> SplitIntoPacks(std::unordered_map<Hash, std::string> versions) {
    std::map<Hash, std::string> sorted{std::make_move_iterator(versions.begin()),
                                       std::make_move_iterator(versions.end())};
    std::vector<Pack> packs;
    std::size_t size = 0;
    for (auto& [id, text] : sorted) {
        if (packs.empty() || size + text.size() > MaxPackSize) {
            packs.emplace_back();
            size = 0;
        }
        size += text.size();
        packs.back().versions.emplace(id, std::move(text));
    }
    return packs;
}

std::string PackName(const Hash& hash) {
    return std::string{PackPrefix} + hash;
}

std::optional<Hash> ReadPackName(std::string_view name) {
    if (!name.starts_with(PackPrefix) || !IsHash(name.substr(PackPrefix.size()))) {
        return std::nullopt;
    }
    return Hash{name.substr(PackPrefix.size())};
}

} // namespace CloudSync
