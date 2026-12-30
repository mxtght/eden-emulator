// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <charconv>
#include <chrono>

#include "cloud_sync/http.h"

namespace CloudSync {

namespace {

constexpr std::int64_t MaxThrottleSeconds = 3600;

std::int64_t Now() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

} // Anonymous namespace

std::string_view HttpResponse::Header(std::string_view name) const {
    const auto it = std::ranges::find(headers, name, [](const auto& header) {
        return std::string_view{header.first};
    });
    return it == headers.end() ? std::string_view{} : std::string_view{it->second};
}

std::string PercentEncode(std::string_view text, bool keep_slashes) {
    constexpr std::string_view Digits = "0123456789ABCDEF";
    std::string encoded;
    for (const char c : text) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~' ||
                           (keep_slashes && c == '/');
        if (plain) {
            encoded += c;
        } else {
            const auto byte = static_cast<unsigned char>(c);
            encoded += '%';
            encoded += Digits[byte >> 4];
            encoded += Digits[byte & 15];
        }
    }
    return encoded;
}

std::string PercentDecode(std::string_view text) {
    std::string decoded;
    for (std::size_t i = 0; i < text.size(); ++i) {
        unsigned int byte{};
        if (text[i] == '%' && i + 2 < text.size() &&
            std::from_chars(text.data() + i + 1, text.data() + i + 3, byte, 16).ptr ==
                text.data() + i + 3) {
            decoded += static_cast<char>(byte);
            i += 2;
        } else {
            decoded += text[i] == '+' ? ' ' : text[i];
        }
    }
    return decoded;
}

std::string FormEncode(const std::vector<std::pair<std::string_view, std::string_view>>& fields) {
    std::string form;
    for (const auto& [name, value] : fields) {
        if (!form.empty()) {
            form += '&';
        }
        form += PercentEncode(name) + '=' + PercentEncode(value);
    }
    return form;
}

bool Throttle::IsActive() const {
    return Now() < until;
}

void Throttle::Observe(const HttpResponse& response) {
    if (response.status != 429 && response.status != 503 && response.status != 509) {
        return;
    }
    const auto text = response.Header("retry-after");
    std::int64_t seconds{};
    if (std::from_chars(text.data(), text.data() + text.size(), seconds).ec == std::errc{} &&
        seconds > 0) {
        until = Now() + std::min(seconds, MaxThrottleSeconds);
    }
}

CloudStatus StatusFromHttp(int status) {
    if (status >= 200 && status < 300) {
        return CloudStatus::Success;
    }
    if (status == 404) {
        return CloudStatus::NotFound;
    }
    if (status == 408 || status == 429 || status == 509 ||
        (status >= 500 && status != 501 && status != 507)) {
        return CloudStatus::Unavailable;
    }
    return CloudStatus::Rejected;
}

} // namespace CloudSync
