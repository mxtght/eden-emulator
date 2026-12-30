// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <algorithm>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "cloud_sync/directory_util.h"
#include "cloud_sync/file_util.h"

namespace CloudSync {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr std::size_t MaxLongPath = 32768;

/// "\\?\C:\", whose last separator is part of the root.
constexpr std::size_t DiskRootLength = 7;

bool IsMissing(DWORD error) {
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

EntryType TypeOfError() {
    return IsMissing(GetLastError()) ? EntryType::Missing : EntryType::Unknown;
}
#endif

} // Anonymous namespace

std::optional<std::vector<fs::path>> ListDirectory(const fs::path& directory) {
    std::vector<fs::path> entries;
#ifdef _WIN32
    WIN32_FIND_DATAW data;
    const auto handle = FindFirstFileW((directory / L"*").c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE) {
        return std::nullopt;
    }
    do {
        const std::wstring_view name{data.cFileName};
        if (name != L"." && name != L"..") {
            entries.push_back(directory / name);
        }
    } while (FindNextFileW(handle, &data));
    const auto error = GetLastError();
    FindClose(handle);
    if (error != ERROR_NO_MORE_FILES) {
        return std::nullopt;
    }
#else
    std::error_code ec;
    for (fs::directory_iterator it{directory, ec}, end; !ec && it != end; it.increment(ec)) {
        entries.push_back(it->path());
    }
    if (ec) {
        return std::nullopt;
    }
#endif
    return entries;
}

fs::path RelativeTo(const fs::path& entry, const fs::path& directory) {
    const auto& text = entry.native();
    const auto& prefix = directory.native();
    if (!text.starts_with(prefix)) {
        return entry;
    }
    auto start = prefix.size();
    while (start < text.size() &&
           (text[start] == fs::path::preferred_separator || text[start] == '/')) {
        ++start;
    }
    return text.substr(start);
}

std::optional<fs::path> RealPath(const fs::path& path) {
#ifdef _WIN32
    const std::wstring full = LongPath(path).native();
    // Follow the longest part that exists, then add the rest.
    auto existing = full;
    while (true) {
        const auto handle =
            CreateFileW(existing.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            std::wstring real(MaxLongPath, L'\0');
            const auto length = GetFinalPathNameByHandleW(
                handle, real.data(), static_cast<DWORD>(real.size()), VOLUME_NAME_DOS);
            CloseHandle(handle);
            if (length == 0 || length >= real.size()) {
                return std::nullopt;
            }
            real.resize(length);
            auto rest = full.substr(existing.size());
            if (real.ends_with(L'\\') && rest.starts_with(L'\\')) {
                rest.erase(0, 1);
            } else if (!rest.empty() && !real.ends_with(L'\\') && !rest.starts_with(L'\\')) {
                rest.insert(0, 1, L'\\');
            }
            return fs::path{real + rest};
        }
        if (!IsMissing(GetLastError())) {
            return std::nullopt;
        }
        const auto separator = existing.find_last_of(L'\\');
        if (separator == std::wstring::npos || existing.size() <= DiskRootLength) {
            // Not even the disk exists.
            return fs::path{full};
        }
        existing.resize(std::max(separator, separator < DiskRootLength ? DiskRootLength : 0));
    }
#else
    std::error_code ec;
    auto real = fs::weakly_canonical(path, ec);
    return ec ? std::nullopt : std::optional{std::move(real)};
#endif
}

fs::path DiskOf([[maybe_unused]] const fs::path& path) {
#ifdef _WIN32
    std::wstring disk(MaxLongPath, L'\0');
    const auto real = RealPath(path);
    if (real &&
        GetVolumePathNameW(real->c_str(), disk.data(), static_cast<DWORD>(disk.size())) != 0) {
        return fs::path{disk.c_str()};
    }
#endif
    return {};
}

EntryType GetEntryType(const fs::path& path) {
#ifdef _WIN32
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return TypeOfError();
    }
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        WIN32_FIND_DATAW data;
        const auto handle = FindFirstFileW(path.c_str(), &data);
        if (handle == INVALID_HANDLE_VALUE) {
            return TypeOfError();
        }
        FindClose(handle);
        // Other marks are not links, such as those of files that a cloud service manages.
        if (data.dwReserved0 == IO_REPARSE_TAG_SYMLINK ||
            data.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT) {
            return EntryType::Other;
        }
    }
    return attributes & FILE_ATTRIBUTE_DIRECTORY ? EntryType::Directory : EntryType::File;
#else
    std::error_code ec;
    switch (fs::symlink_status(path, ec).type()) {
    case fs::file_type::not_found:
        return EntryType::Missing;
    case fs::file_type::regular:
        return EntryType::File;
    case fs::file_type::directory:
        return EntryType::Directory;
    case fs::file_type::none:
    case fs::file_type::unknown:
        return EntryType::Unknown;
    default:
        return EntryType::Other;
    }
#endif
}

std::optional<bool> Exists(const fs::path& path) {
#ifdef _WIN32
    auto type = GetEntryType(path);
    if (type == EntryType::Other) {
        const auto handle =
            CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            type = TypeOfError();
        } else {
            CloseHandle(handle);
        }
    }
    if (type == EntryType::Unknown) {
        return std::nullopt;
    }
    return type != EntryType::Missing;
#else
    std::error_code ec;
    const bool exists = fs::exists(path, ec);
    return ec ? std::nullopt : std::optional{exists};
#endif
}

bool RemoveTree(const fs::path& path) {
#ifdef _WIN32
    const auto type = GetEntryType(path);
    if (type == EntryType::Missing) {
        return true;
    }
    if (type == EntryType::Unknown) {
        return false;
    }
    if (type == EntryType::Directory) {
        // Listed first: removing entries while listing them could skip some.
        const auto entries = ListDirectory(path);
        if (!entries || !std::ranges::all_of(*entries, RemoveTree)) {
            return false;
        }
    }
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return TypeOfError() == EntryType::Missing;
    }
    if (attributes & FILE_ATTRIBUTE_READONLY) {
        SetFileAttributesW(path.c_str(), attributes & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY));
    }
    // Given a link, both remove the link itself.
    const auto removed = attributes & FILE_ATTRIBUTE_DIRECTORY ? RemoveDirectoryW(path.c_str())
                                                               : DeleteFileW(path.c_str());
    return removed != 0 || GetEntryType(path) == EntryType::Missing;
#else
    std::error_code ec;
    fs::remove_all(path, ec);
    return !ec;
#endif
}

} // namespace CloudSync
