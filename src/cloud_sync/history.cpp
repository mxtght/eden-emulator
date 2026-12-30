// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <functional>
#include <iterator>
#include <optional>
#include <ranges>
#include <utility>

#include "cloud_sync/file_util.h"
#include "cloud_sync/history.h"

namespace CloudSync {

namespace {

using Bits = std::vector<std::uint64_t>;

Bits MakeBits(std::size_t count) {
    return Bits((count + 63) / 64);
}

bool Test(const Bits& bits, std::size_t index) {
    return (bits[index / 64] >> (index % 64) & 1) != 0;
}

void Set(Bits& bits, std::size_t index) {
    bits[index / 64] |= std::uint64_t{1} << (index % 64);
}

bool Intersect(const Bits& a, const Bits& b) {
    return std::ranges::any_of(std::views::iota(std::size_t{0}, a.size()),
                               [&](std::size_t i) { return (a[i] & b[i]) != 0; });
}

bool Includes(const Bits& all, const Bits& some) {
    return std::ranges::none_of(std::views::iota(std::size_t{0}, all.size()),
                                [&](std::size_t i) { return (some[i] & ~all[i]) != 0; });
}

/// What a version holds, whoever recorded it and when.
std::optional<Hash> HashContents(const Version& version) {
    return HashBytes(Serialize({.save_key = version.save_key, .contents = version.contents}));
}

} // Anonymous namespace

History::History(const std::vector<Hash>& versions, const VersionLoader& load,
                 const std::optional<Hash>& preferred) {
    std::vector<const Hash*> names;
    const auto add = [&](const Hash& id) {
        const auto [it, added] = indices.try_emplace(id, nodes.size());
        if (added) {
            nodes.emplace_back();
            names.push_back(&it->first);
        }
        return it->second;
    };
    for (const auto& id : versions) {
        add(id);
    }
    std::unordered_map<Hash, std::size_t> known_contents;
    for (Index i = 0; i < nodes.size(); ++i) {
        const auto version = load(*names[i]);
        const auto contents = version ? HashContents(*version) : std::nullopt;
        if (!contents) {
            continue;
        }
        nodes[i].contents =
            known_contents.try_emplace(*contents, known_contents.size()).first->second;
        nodes[i].readable = true;
        for (const auto& parent : version->parents) {
            const auto index = add(parent);
            nodes[i].parents.push_back(index);
        }
    }

    contents_count = known_contents.size();

    std::vector<std::vector<Index>> holders(contents_count);
    for (Index i = 0; i < nodes.size(); ++i) {
        if (nodes[i].readable) {
            holders[nodes[i].contents].push_back(i);
        }
    }
    // Only computed for the versions that need it.
    std::unordered_map<Index, Bits> known;
    const auto know = [&](Index index) -> const Bits& {
        const auto it = known.find(index);
        return it != known.end()
                   ? it->second
                   : known.emplace(index, FindKnown(index, FindPast(index))).first->second;
    };
    auto replaced = MakeBits(nodes.size());
    for (const auto& id : versions) {
        const auto index = indices.at(id);
        if (compared.contains(index)) {
            continue;
        }
        Compared one{.node = index, .past = FindPast(index), .same = MakeBits(nodes.size())};
        one.complete = nodes[index].readable;
        for (Index i = 0; i < nodes.size() && one.complete; ++i) {
            one.complete = nodes[i].readable || !Test(one.past, i);
        }
        if (one.complete) {
            const auto& mine = known.try_emplace(index, FindKnown(index, one.past)).first->second;
            for (const auto holder : holders[nodes[index].contents]) {
                if (Includes(know(holder), mine)) {
                    Set(one.same, holder);
                }
            }
        }
        std::ranges::transform(replaced, one.past, replaced.begin(), std::bit_or{});
        compared.emplace(index, std::move(one));
    }

    for (const auto& [index, one] : compared) {
        if (!Test(replaced, index)) {
            competing.push_back(index);
        }
    }
    std::ranges::sort(competing, {}, [&](Index index) -> const Hash& { return *names[index]; });
    const auto count = competing.size();
    std::vector<const Compared*> list;
    for (const auto index : competing) {
        list.push_back(&compared.at(index));
        newer.push_back(MakeBits(count));
    }
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = 0; j < count; ++j) {
            if (IsCovered(*list[i], *list[j])) {
                Set(newer[i], j);
            }
        }
    }
    // Step by step.
    for (std::size_t middle = 0; middle < count; ++middle) {
        for (std::size_t i = 0; i < count; ++i) {
            if (i != middle && Test(newer[i], middle)) {
                std::ranges::transform(newer[i], newer[middle], newer[i].begin(), std::bit_or{});
            }
        }
    }
    std::vector<std::size_t> left;
    for (std::size_t i = 0; i < count; ++i) {
        if (std::ranges::none_of(std::views::iota(std::size_t{0}, count), [&](std::size_t j) {
                return Test(newer[i], j) && !Test(newer[j], i);
            })) {
            left.push_back(i);
        }
    }
    const auto wanted = preferred ? indices.find(*preferred) : indices.end();
    if (const auto it = wanted != indices.end() ? compared.find(wanted->second) : compared.end();
        it != compared.end()) {
        // Itself, or what replaces it: another one with the same save would look unrelated.
        auto replacing = MakeBits(count);
        for (std::size_t i = 0; i < count; ++i) {
            if (IsCovered(it->second, *list[i])) {
                std::ranges::transform(replacing, newer[i], replacing.begin(), std::bit_or{});
            }
        }
        const auto rank = [&](std::size_t i) {
            return competing[i] == it->first ? 0 : Test(replacing, i) ? 1 : 2;
        };
        std::ranges::stable_sort(left, {}, rank);
    }
    std::unordered_map<std::size_t, std::size_t> listed;
    for (const auto i : left) {
        const auto& node = nodes[competing[i]];
        const auto& id = *names[competing[i]];
        if (!node.readable) {
            latest.push_back(id);
        } else if (const auto [it, first] = listed.try_emplace(node.contents, i); first) {
            latest.push_back(id);
        } else if (!IsCovered(*list[i], *list[it->second])) {
            twins.push_back(id);
        }
    }
}

History::Bits History::FindPast(Index start) const {
    auto found = MakeBits(nodes.size());
    std::vector<Index> pending{start};
    while (!pending.empty()) {
        const auto& node = nodes[pending.back()];
        pending.pop_back();
        for (const auto index : node.parents) {
            if (!Test(found, index)) {
                Set(found, index);
                pending.push_back(index);
            }
        }
    }
    return found;
}

History::Bits History::FindKnown(Index start, const Bits& past) const {
    auto known = MakeBits(contents_count);
    for (Index i = 0; i < nodes.size(); ++i) {
        if (nodes[i].readable && (i == start || Test(past, i))) {
            Set(known, nodes[i].contents);
        }
    }
    return known;
}

bool History::IsCovered(const Compared& mine, const Compared& theirs) const {
    return mine.node == theirs.node || Test(theirs.past, mine.node) ||
           (mine.complete && theirs.complete &&
            (Test(mine.same, theirs.node) || Intersect(mine.same, theirs.past)));
}

const History::Compared& History::Get(const Hash& id) const {
    return compared.at(indices.at(id));
}

bool History::SameContents(const Hash& id, const Hash& other) const {
    const auto& a = nodes[Get(id).node];
    const auto& b = nodes[Get(other).node];
    return a.readable && b.readable && a.contents == b.contents;
}

bool History::IsReplaced(const Hash& id, const Hash& other) const {
    const auto& mine = Get(id);
    const auto position = [this](Index node) {
        return static_cast<std::size_t>(
            std::distance(competing.begin(), std::ranges::find(competing, node)));
    };
    const auto goal = position(Get(other).node);
    const auto start = position(mine.node);
    for (std::size_t i = 0; i < competing.size(); ++i) {
        if (IsCovered(mine, compared.at(competing[i])) && Test(newer[i], goal)) {
            return start == competing.size() || !Test(newer[goal], start);
        }
    }
    return false;
}

} // namespace CloudSync
