// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct yyjson_doc;
struct yyjson_val;

namespace CloudSync {

/// Read-only view of a JSON value. Anything missing or of another type reads as absent.
class JsonValue {
public:
    JsonValue() = default;
    explicit JsonValue(yyjson_val* value_) : value{value_} {}

    [[nodiscard]] JsonValue operator[](std::string_view key) const;
    [[nodiscard]] std::optional<std::string> String() const;
    [[nodiscard]] std::optional<bool> Bool() const;
    [[nodiscard]] std::optional<std::uint64_t> Unsigned() const;
    /// Empty unless this is an array.
    [[nodiscard]] std::vector<JsonValue> Items() const;
    /// Empty unless this is an object.
    [[nodiscard]] std::vector<std::pair<std::string, JsonValue>> Members() const;
    [[nodiscard]] bool IsArray() const;
    [[nodiscard]] bool IsObject() const;

private:
    yyjson_val* value{};
};

/// Owns a parsed document. Its values must not outlive it.
class JsonDocument {
public:
    /// The root is absent when the text is not valid.
    explicit JsonDocument(std::string_view text);

    [[nodiscard]] JsonValue Root() const;

private:
    struct Deleter {
        void operator()(yyjson_doc* doc) const;
    };
    std::unique_ptr<yyjson_doc, Deleter> doc;
};

/// A quoted and escaped JSON string.
[[nodiscard]] std::string JsonString(std::string_view text);

} // namespace CloudSync
