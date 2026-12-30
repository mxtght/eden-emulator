// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <format>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

#include <openssl/evp.h>

#ifdef _WIN32
#include <io.h>
#include <share.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include "cloud_sync/file_util.h"

namespace CloudSync {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t BufferSize = 256 * 1024;
constexpr std::size_t MaxPathLength = 1024;

/// Negative means unlimited, the only value used outside of tests.
std::atomic<std::int64_t> write_budget{-1};

bool WriteAll(std::FILE* file, const char* data, std::size_t size) {
    if (write_budget >= 0 && (write_budget -= static_cast<std::int64_t>(size)) < 0) {
        write_budget = 0;
        return false;
    }
    return std::fwrite(data, 1, size, file) == size;
}

struct FileCloser {
    void operator()(std::FILE* file) const {
        std::fclose(file);
    }
};
using FilePtr = std::unique_ptr<std::FILE, FileCloser>;

FilePtr OpenForRead(const fs::path& path) {
#ifdef _WIN32
    // The emulator may still have the file open for writing. An antivirus or an indexer often holds
    // a file for an instant.
    for (int attempt = 0;; ++attempt) {
        FilePtr file{_wfsopen(path.c_str(), L"rb", _SH_DENYNO)};
        if (file || _doserrno != ERROR_SHARING_VIOLATION || attempt == 4) {
            return file;
        }
        Sleep(5 << attempt);
    }
#else
    return FilePtr{std::fopen(path.c_str(), "rb")};
#endif
}

FilePtr OpenForWrite(const fs::path& path) {
#ifdef _WIN32
    return FilePtr{_wfopen(path.c_str(), L"wb")};
#else
    return FilePtr{std::fopen(path.c_str(), "wb")};
#endif
}

bool FlushToDisk(std::FILE* file) {
#ifdef _WIN32
    return std::fflush(file) == 0 && _commit(_fileno(file)) == 0;
#else
    return std::fflush(file) == 0 && fsync(fileno(file)) == 0;
#endif
}

class Hasher {
public:
    Hasher() : context{EVP_MD_CTX_new(), &EVP_MD_CTX_free} {
        valid = context && EVP_DigestInit_ex(context.get(), EVP_sha256(), nullptr) == 1;
    }

    void Update(const void* data, std::size_t size) {
        valid = valid && EVP_DigestUpdate(context.get(), data, size) == 1;
    }

    std::optional<Hash> Finish() {
        std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
        unsigned int size{};
        if (!valid || EVP_DigestFinal_ex(context.get(), digest.data(), &size) != 1) {
            return std::nullopt;
        }
        Hash result;
        for (unsigned int i = 0; i < size; ++i) {
            result += std::format("{:02x}", digest[i]);
        }
        return result;
    }

private:
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context;
    bool valid{};
};

/// Reads a file to its end, hashing it and writing it to output when there is one.
std::optional<FileDigest> Pump(std::FILE* input, std::FILE* output) {
    const auto buffer = std::make_unique<char[]>(BufferSize);
    Hasher hasher;
    FileDigest digest;
    while (const auto read = std::fread(buffer.get(), 1, BufferSize, input)) {
        hasher.Update(buffer.get(), read);
        digest.size += read;
        if (output && !WriteAll(output, buffer.get(), read)) {
            return std::nullopt;
        }
    }
    auto hash = hasher.Finish();
    if (std::ferror(input) || !hash) {
        return std::nullopt;
    }
    digest.hash = std::move(*hash);
    return digest;
}

fs::path TemporaryName(const fs::path& path) {
    static std::atomic<std::uint32_t> counter{};
    auto name = path;
    name += std::format(".{}.tmp", counter++);
    return name;
}

/// Removes a partially written file. A leftover is harmless: ".tmp" files are never read.
Status Discard(const fs::path& temporary, Status status) {
    std::error_code ec;
    fs::remove(temporary, ec);
    return status;
}

/// Other text would make conversions to native paths throw.
bool IsUtf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i]);
        const std::size_t size = first < 0x80             ? 1
                                 : (first & 0xE0) == 0xC0 ? 2
                                 : (first & 0xF0) == 0xE0 ? 3
                                 : (first & 0xF8) == 0xF0 ? 4
                                                          : 0;
        if (size == 0 || i + size > text.size()) {
            return false;
        }
        std::uint32_t code = size == 1 ? first : first & (0x7Fu >> size);
        for (std::size_t j = 1; j < size; ++j) {
            const auto next = static_cast<unsigned char>(text[i + j]);
            if ((next & 0xC0) != 0x80) {
                return false;
            }
            code = (code << 6) | (next & 0x3Fu);
        }
        constexpr std::array<std::uint32_t, 5> Smallest{0, 0, 0x80, 0x800, 0x10000};
        if (code < Smallest[size] || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000)) {
            return false;
        }
        i += size;
    }
    return true;
}

bool IsReservedOnWindows(std::string_view component) {
    std::string stem{component.substr(0, component.find('.'))};
    std::ranges::transform(stem, stem.begin(), [](char c) {
        return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
    });
    while (!stem.empty() && stem.back() == ' ') {
        stem.pop_back();
    }
    if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" || stem == "CONIN$" ||
        stem == "CONOUT$") {
        return true;
    }
    return stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) &&
           stem[3] >= '0' && stem[3] <= '9';
}

} // Anonymous namespace

bool IsHash(std::string_view text) {
    return text.size() == 64 && std::ranges::all_of(text, [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
           });
}

std::optional<Hash> HashBytes(std::string_view data) {
    Hasher hasher;
    hasher.Update(data.data(), data.size());
    return hasher.Finish();
}

std::optional<FileDigest> HashFile(const fs::path& path) {
    const auto file = OpenForRead(path);
    return file ? Pump(file.get(), nullptr) : std::nullopt;
}

std::string PathToUtf8(const fs::path& path) {
#ifdef _WIN32
    // Windows accepts names that are not text: the standard conversion would throw. The one of
    // MinGW also damages long paths.
    const auto& wide = path.native();
    if (wide.empty()) {
        return {};
    }
    const auto convert = [&wide](char* out, int size) {
        return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(),
                                   static_cast<int>(wide.size()), out, size, nullptr, nullptr);
    };
    std::string text(static_cast<std::size_t>(convert(nullptr, 0)), '\0');
    if (text.empty() || convert(text.data(), static_cast<int>(text.size())) == 0) {
        // Never a safe path.
        return "\xFF";
    }
    std::ranges::replace(text, '\\', '/');
    return text;
#else
    const auto text = path.generic_u8string();
    return {text.begin(), text.end()};
#endif
}

fs::path Utf8ToPath(std::string_view text) {
    return fs::path{std::u8string{text.begin(), text.end()}}.make_preferred();
}

fs::path LongPath(const fs::path& path) {
#ifdef _WIN32
    // Not std::filesystem: with MinGW, it takes a network path or a long path for a relative one.
    std::wstring text = path.native();
    std::ranges::replace(text, L'/', L'\\');
    if (!text.starts_with(LR"(\\?\)")) {
        const auto size = GetFullPathNameW(text.c_str(), 0, nullptr, nullptr);
        std::wstring full(size, L'\0');
        const auto length = GetFullPathNameW(text.c_str(), size, full.data(), nullptr);
        if (length == 0 || length >= size) {
            return path;
        }
        full.resize(length);
        text = std::move(full);
    }
    if (text.starts_with(LR"(\\?\)") || text.starts_with(LR"(\\.\)")) {
        return text;
    }
    if (text.starts_with(LR"(\\)")) {
        return LR"(\\?\UNC\)" + text.substr(2);
    }
    return LR"(\\?\)" + text;
#else
    return path;
#endif
}

bool IsSafeRelativePath(std::string_view path) {
    if (path.empty() || path.size() > MaxPathLength || !IsUtf8(path)) {
        return false;
    }
    while (true) {
        const auto separator = path.find('/');
        const auto component = path.substr(0, separator);
        if (component.empty() || component.back() == '.' || component.back() == ' ' ||
            IsReservedOnWindows(component)) {
            // A trailing dot also covers "." and "..".
            return false;
        }
        for (const char c : component) {
            if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F ||
                std::string_view{"<>:\"|?*\\"}.contains(c)) {
                return false;
            }
        }
        if (separator == std::string_view::npos) {
            return true;
        }
        path.remove_prefix(separator + 1);
    }
}

std::optional<std::string> ReadSmallFile(const fs::path& path, std::uint64_t max_size) {
    const auto file = OpenForRead(path);
    if (!file) {
        return std::nullopt;
    }
    std::string data;
    const auto buffer = std::make_unique<char[]>(BufferSize);
    while (const auto read = std::fread(buffer.get(), 1, BufferSize, file.get())) {
        if (data.size() + read > max_size) {
            return std::nullopt;
        }
        data.append(buffer.get(), read);
    }
    return std::ferror(file.get()) ? std::nullopt : std::optional{std::move(data)};
}

Status WriteFileAtomic(const fs::path& path, std::string_view data) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    const auto temporary = TemporaryName(path);
    auto file = OpenForWrite(temporary);
    if (!file) {
        return Status::IoError;
    }
    const bool written = WriteAll(file.get(), data.data(), data.size()) && FlushToDisk(file.get());
    if (std::fclose(file.release()) != 0 || !written || !RenameDurable(temporary, path)) {
        return Discard(temporary, Status::IoError);
    }
    return Status::Success;
}

Status CopyFileAtomic(const fs::path& source, const fs::path& destination,
                      const FileDigest& expected) {
    std::error_code ec;
    fs::create_directories(destination.parent_path(), ec);
    const auto input = OpenForRead(source);
    if (!input) {
        return Status::IoError;
    }
    const auto temporary = TemporaryName(destination);
    auto output = OpenForWrite(temporary);
    if (!output) {
        return Status::IoError;
    }
    const auto digest = Pump(input.get(), output.get());
    const bool written = digest && FlushToDisk(output.get());
    if (std::fclose(output.release()) != 0 || !written) {
        return Discard(temporary, Status::IoError);
    }
    if (digest->hash != expected.hash || digest->size != expected.size) {
        return Discard(temporary, Status::Corrupted);
    }
    return RenameDurable(temporary, destination) ? Status::Success
                                                 : Discard(temporary, Status::IoError);
}

bool RenameDurable(const fs::path& from, const fs::path& to) {
#ifdef _WIN32
    // An antivirus or an indexer often holds a file for an instant.
    for (int attempt = 0;; ++attempt) {
        if (MoveFileExW(from.c_str(), to.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        const auto error = GetLastError();
        if ((error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION) || attempt == 8) {
            return false;
        }
        Sleep(static_cast<DWORD>(std::min(5 << attempt, 200)));
    }
#else
    std::error_code ec;
    fs::rename(from, to, ec);
    if (ec) {
        return false;
    }
    for (const auto& parent : {from.parent_path(), to.parent_path()}) {
        if (const int directory = open(parent.c_str(), O_RDONLY); directory >= 0) {
            fsync(directory);
            close(directory);
        }
    }
    return true;
#endif
}

void SetWriteBudgetForTesting(std::optional<std::uint64_t> bytes) {
    write_budget = bytes ? static_cast<std::int64_t>(*bytes) : -1;
}

} // namespace CloudSync
