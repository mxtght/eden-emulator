// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <format>

#include <yyjson.h>

#include "cloud_sync/json.h"

namespace CloudSync {

JsonValue JsonValue::operator[](std::string_view key) const {
    return JsonValue{yyjson_obj_getn(value, key.data(), key.size())};
}

std::optional<std::string> JsonValue::String() const {
    if (!yyjson_is_str(value)) {
        return std::nullopt;
    }
    return std::string{yyjson_get_str(value), yyjson_get_len(value)};
}

std::optional<bool> JsonValue::Bool() const {
    return yyjson_is_bool(value) ? std::optional{yyjson_get_bool(value)} : std::nullopt;
}

std::optional<std::uint64_t> JsonValue::Unsigned() const {
    return yyjson_is_uint(value) ? std::optional{yyjson_get_uint(value)} : std::nullopt;
}

std::vector<JsonValue> JsonValue::Items() const {
    std::vector<JsonValue> items;
    yyjson_arr_iter it;
    if (yyjson_arr_iter_init(value, &it)) {
        while (auto* item = yyjson_arr_iter_next(&it)) {
            items.emplace_back(item);
        }
    }
    return items;
}

std::vector<std::pair<std::string, JsonValue>> JsonValue::Members() const {
    std::vector<std::pair<std::string, JsonValue>> members;
    yyjson_obj_iter it;
    if (yyjson_obj_iter_init(value, &it)) {
        while (auto* key = yyjson_obj_iter_next(&it)) {
            members.emplace_back(std::string{yyjson_get_str(key), yyjson_get_len(key)},
                                 JsonValue{yyjson_obj_iter_get_val(key)});
        }
    }
    return members;
}

bool JsonValue::IsArray() const {
    return yyjson_is_arr(value);
}

bool JsonValue::IsObject() const {
    return yyjson_is_obj(value);
}

JsonDocument::JsonDocument(std::string_view text)
    : doc{yyjson_read(text.data(), text.size(), 0)} {}

JsonValue JsonDocument::Root() const {
    return JsonValue{yyjson_doc_get_root(doc.get())};
}

void JsonDocument::Deleter::operator()(yyjson_doc* document) const {
    yyjson_doc_free(document);
}

std::string JsonString(std::string_view text) {
    std::string quoted = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            quoted += '\\';
            quoted += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            quoted += std::format("\\u{:04x}", static_cast<unsigned int>(c));
        } else {
            quoted += c;
        }
    }
    return quoted + '"';
}

} // namespace CloudSync
