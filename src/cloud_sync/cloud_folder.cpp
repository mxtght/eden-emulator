// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <charconv>
#include <format>
#include <utility>
#include <vector>

#include "cloud_sync/cloud_folder.h"

namespace CloudSync {

namespace {

constexpr std::string_view Header = "eden-cloud-sync ";
constexpr std::string_view Version = "1";
constexpr std::string_view Scheme = "scrypt-aes-256-gcm";
constexpr std::uint64_t MaxFolderFileSize = 4096;
constexpr std::size_t FolderIdSize = 16;
constexpr std::size_t MasterKeySize = 32;

std::vector<std::string_view> Split(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    while (true) {
        const auto position = text.find(separator);
        parts.push_back(text.substr(0, position));
        if (position == std::string_view::npos) {
            return parts;
        }
        text.remove_prefix(position + 1);
    }
}

bool ParseNumber(std::string_view text, std::uint32_t* out_value) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), *out_value);
    return error == std::errc{} && end == text.data() + text.size();
}

FolderStatus ToFolderStatus(CloudStatus status) {
    switch (status) {
    case CloudStatus::Success:
        return FolderStatus::Success;
    case CloudStatus::NotFound:
        return FolderStatus::NotFound;
    case CloudStatus::Unavailable:
        return FolderStatus::Unavailable;
    case CloudStatus::Rejected:
        break;
    }
    return FolderStatus::Rejected;
}

} // Anonymous namespace

FolderStatus OpenFolder(CloudProvider& provider, const std::optional<std::string>& password,
                        FolderInfo* out_info) {
    std::string text;
    if (const auto status = provider.Get(FolderFileName, MaxFolderFileSize, &text);
        status != CloudStatus::Success) {
        return ToFolderStatus(status);
    }
    if (!text.starts_with(Header)) {
        return FolderStatus::Damaged;
    }
    const auto lines = Split(text, '\n');
    if (lines[0].substr(Header.size()) != Version) {
        return FolderStatus::Unsupported;
    }
    if (lines.size() != 5 || !lines[1].starts_with("id ") || !lines[2].starts_with("encryption ") ||
        lines[3] != "end" || !lines[4].empty()) {
        return FolderStatus::Damaged;
    }
    FolderInfo info{.id = std::string{lines[1].substr(3)}, .master_key = std::nullopt};
    if (const auto id = FromHex(info.id); !id || id->size() != FolderIdSize) {
        return FolderStatus::Damaged;
    }
    const auto fields = Split(lines[2].substr(11), ' ');
    if (fields.size() == 1 && fields[0] == "none") {
        if (password) {
            // Saves the user wants hidden must not leave in clear.
            return FolderStatus::NotEncrypted;
        }
        *out_info = std::move(info);
        return FolderStatus::Success;
    }
    if (fields[0] != Scheme) {
        return FolderStatus::Unsupported;
    }
    PasswordCost cost;
    const auto salt = fields.size() == 6 ? FromHex(fields[4]) : std::nullopt;
    const auto wrapped = fields.size() == 6 ? FromHex(fields[5]) : std::nullopt;
    if (!salt || !wrapped || !ParseNumber(fields[1], &cost.log2_n) ||
        !ParseNumber(fields[2], &cost.r) || !ParseNumber(fields[3], &cost.p)) {
        return FolderStatus::Damaged;
    }
    if (!password) {
        return FolderStatus::PasswordNeeded;
    }
    const auto key = DeriveKeyFromPassword(*password, *salt, cost);
    if (!key) {
        return FolderStatus::LocalError;
    }
    info.master_key = Open(*key, *wrapped, info.id);
    if (!info.master_key || info.master_key->size() != MasterKeySize) {
        return FolderStatus::WrongPassword;
    }
    *out_info = std::move(info);
    return FolderStatus::Success;
}

FolderStatus CreateFolder(CloudProvider& provider, const std::optional<std::string>& password,
                          FolderInfo* out_info, const PasswordCost& cost) {
    if (const auto status = OpenFolder(provider, password, out_info);
        status != FolderStatus::NotFound) {
        return status;
    }
    const auto id = ToHex(RandomBytes(FolderIdSize));
    if (id.empty()) {
        return FolderStatus::LocalError;
    }
    std::string encryption = "none";
    if (password) {
        const auto salt = RandomBytes(16);
        const auto master = RandomBytes(MasterKeySize);
        const auto key = DeriveKeyFromPassword(*password, salt, cost);
        const auto wrapped = key && !master.empty() ? Seal(*key, master, id) : std::nullopt;
        if (!wrapped) {
            return FolderStatus::LocalError;
        }
        encryption = std::format("{} {} {} {} {} {}", Scheme, cost.log2_n, cost.r, cost.p,
                                 ToHex(salt), ToHex(*wrapped));
    }
    const auto text =
        std::format("{}{}\nid {}\nencryption {}\nend\n", Header, Version, id, encryption);
    if (const auto status = provider.Put(FolderFileName, text); status != CloudStatus::Success) {
        return ToFolderStatus(status);
    }
    // Another computer may have been faster: what the cloud holds is what counts.
    const auto status = OpenFolder(provider, password, out_info);
    return status == FolderStatus::NotFound ? FolderStatus::Unavailable : status;
}

CloudStatus CheckFolder(CloudProvider& provider, std::string_view id) {
    std::string text;
    if (const auto status = provider.Get(FolderFileName, MaxFolderFileSize, &text);
        status != CloudStatus::Success) {
        return status;
    }
    return text.starts_with(Header) && text.contains(std::format("\nid {}\n", id))
               ? CloudStatus::Success
               : CloudStatus::NotFound;
}

EncryptedProvider::EncryptedProvider(CloudProvider& provider_, FolderKeys keys_)
    : provider{provider_}, keys{std::move(keys_)} {}

std::optional<std::string> EncryptedProvider::HideDirectory(std::string_view directory) const {
    // The first level only says what kind of object this is.
    std::string hidden;
    for (const auto part : Split(directory, '/')) {
        if (hidden.empty()) {
            hidden = part;
            continue;
        }
        const auto name = keys.HideDirectory(part);
        if (!name) {
            return std::nullopt;
        }
        hidden += '/' + *name;
    }
    return hidden;
}

std::optional<std::string> EncryptedProvider::HideName(std::string_view name) const {
    const auto separator = name.rfind('/');
    if (separator == std::string_view::npos) {
        return std::nullopt;
    }
    const auto directory = name.substr(0, separator);
    const auto hidden_directory = HideDirectory(directory);
    const auto hidden_name = keys.EncryptName(directory, name.substr(separator + 1));
    if (!hidden_directory || !hidden_name) {
        return std::nullopt;
    }
    return *hidden_directory + '/' + *hidden_name;
}

CloudStatus EncryptedProvider::Put(std::string_view name, std::string_view data) {
    const auto hidden = HideName(name);
    const auto sealed = Seal(keys.ContentKey(), data, name);
    if (!hidden || !sealed) {
        return CloudStatus::Rejected;
    }
    return provider.Put(*hidden, *sealed);
}

CloudStatus EncryptedProvider::Renew(std::string_view name, std::string_view data) {
    const auto hidden = HideName(name);
    const auto sealed = Seal(keys.ContentKey(), data, name);
    if (!hidden || !sealed) {
        return CloudStatus::Rejected;
    }
    return provider.Renew(*hidden, *sealed);
}

CloudStatus EncryptedProvider::ListObjects(std::string_view directory,
                                           std::vector<CloudObject>* out_objects) {
    const auto hidden = HideDirectory(directory);
    if (!hidden) {
        return CloudStatus::Rejected;
    }
    const auto status = provider.ListObjects(*hidden, out_objects);
    if (status == CloudStatus::Success) {
        for (auto& object : *out_objects) {
            // As in List.
            object.name = keys.DecryptName(directory, object.name).value_or(object.name);
        }
    }
    return status;
}

CloudStatus EncryptedProvider::Remove(const CloudObject& object) {
    return provider.Remove(object);
}

CloudStatus EncryptedProvider::ListInside(std::string_view directory,
                                          const std::vector<std::string>& names,
                                          std::vector<std::vector<CloudObject>>* out_objects,
                                          std::size_t* out_others) {
    std::vector<std::string> hidden;
    for (const auto& name : names) {
        auto hidden_name = keys.HideDirectory(name);
        if (!hidden_name) {
            return CloudStatus::Rejected;
        }
        hidden.push_back(std::move(*hidden_name));
    }
    const auto status = provider.ListInside(directory, hidden, out_objects, out_others);
    if (status == CloudStatus::Success) {
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto inside = std::format("{}/{}", directory, names[i]);
            for (auto& object : (*out_objects)[i]) {
                // As in List.
                object.name = keys.DecryptName(inside, object.name).value_or(object.name);
            }
        }
    }
    return status;
}

std::chrono::milliseconds EncryptedProvider::MeasureDelay() const {
    return provider.MeasureDelay();
}

CloudStatus EncryptedProvider::MeasureUsage(std::uint64_t* out_size) {
    return provider.MeasureUsage(out_size);
}

CloudStatus EncryptedProvider::Get(std::string_view name, std::uint64_t max_size,
                                   std::string* out_data) {
    const auto hidden = HideName(name);
    if (!hidden) {
        return CloudStatus::Rejected;
    }
    std::string sealed;
    if (const auto status = provider.Get(*hidden, max_size + SealOverhead, &sealed);
        status != CloudStatus::Success) {
        return status;
    }
    auto data = Open(keys.ContentKey(), sealed, name);
    if (!data) {
        // Damaged or tampered with: as good as missing.
        return CloudStatus::NotFound;
    }
    *out_data = std::move(*data);
    return CloudStatus::Success;
}

CloudStatus EncryptedProvider::List(std::string_view directory,
                                    std::vector<std::string>* out_names) {
    const auto hidden = HideDirectory(directory);
    if (!hidden) {
        return CloudStatus::Rejected;
    }
    std::vector<std::string> hidden_names;
    if (const auto status = provider.List(*hidden, &hidden_names); status != CloudStatus::Success) {
        return status;
    }
    out_names->clear();
    for (const auto& name : hidden_names) {
        // Unreadable names are kept as they are, so that the caller notices the damage.
        out_names->push_back(keys.DecryptName(directory, name).value_or(name));
    }
    return CloudStatus::Success;
}

} // namespace CloudSync
