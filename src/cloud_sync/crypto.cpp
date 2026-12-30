// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <limits>
#include <memory>

#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>

#include "cloud_sync/crypto.h"

namespace CloudSync {

namespace {

constexpr std::size_t KeySize = 32;
constexpr std::size_t NonceSize = 12;
constexpr std::size_t TagSize = 16;

using CipherContext = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;
using Cipher = std::unique_ptr<EVP_CIPHER, decltype(&EVP_CIPHER_free)>;

const unsigned char* In(std::string_view data) {
    return reinterpret_cast<const unsigned char*>(data.data());
}

unsigned char* Out(std::string& data) {
    return reinterpret_cast<unsigned char*>(data.data());
}

bool FitsInt(std::string_view data) {
    return data.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max()) - 64;
}

std::optional<std::string> Digest(const EVP_MD* type, std::string_view data) {
    std::string digest(EVP_MAX_MD_SIZE, '\0');
    unsigned int size{};
    if (EVP_Digest(data.data(), data.size(), Out(digest), &size, type, nullptr) != 1) {
        return std::nullopt;
    }
    digest.resize(size);
    return digest;
}

std::optional<std::string> Hmac(std::string_view key, std::string_view data) {
    std::string digest(EVP_MAX_MD_SIZE, '\0');
    unsigned int size{};
    if (!HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()), In(data), data.size(),
              Out(digest), &size)) {
        return std::nullopt;
    }
    digest.resize(size);
    return digest;
}

/// Authenticated encryption shared by both modes. Decrypting checks the tag before returning.
std::optional<std::string> Crypt(const EVP_CIPHER* cipher, bool encrypt, std::string_view key,
                                 std::string_view nonce, std::string_view context,
                                 std::string_view input, std::string* tag) {
    CipherContext ctx{EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free};
    if (!ctx || !cipher || !FitsInt(input) || !FitsInt(context)) {
        return std::nullopt;
    }
    if (EVP_CipherInit_ex(ctx.get(), cipher, nullptr, In(key), nonce.empty() ? nullptr : In(nonce),
                          encrypt ? 1 : 0) != 1) {
        return std::nullopt;
    }
    if (!encrypt && EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_AEAD_SET_TAG, TagSize,
                                        tag->data()) != 1) {
        return std::nullopt;
    }
    int size{};
    if (EVP_CipherUpdate(ctx.get(), nullptr, &size, In(context),
                         static_cast<int>(context.size())) != 1) {
        return std::nullopt;
    }
    std::string output(input.size() + TagSize, '\0');
    int written{};
    if (!input.empty() && EVP_CipherUpdate(ctx.get(), Out(output), &written, In(input),
                                           static_cast<int>(input.size())) != 1) {
        return std::nullopt;
    }
    if (EVP_CipherFinal_ex(ctx.get(), Out(output) + written, &size) != 1) {
        return std::nullopt;
    }
    output.resize(static_cast<std::size_t>(written) + static_cast<std::size_t>(size));
    if (encrypt) {
        tag->assign(TagSize, '\0');
        if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_AEAD_GET_TAG, TagSize, tag->data()) != 1) {
            return std::nullopt;
        }
    }
    return output;
}

std::string Base64(std::string_view bytes) {
    std::string text((bytes.size() + 2) / 3 * 4 + 1, '\0');
    const int size = EVP_EncodeBlock(Out(text), In(bytes), static_cast<int>(bytes.size()));
    text.resize(static_cast<std::size_t>(size));
    return text;
}

} // Anonymous namespace

std::string ToHex(std::string_view bytes) {
    constexpr std::string_view Digits = "0123456789abcdef";
    std::string text;
    text.reserve(bytes.size() * 2);
    for (const char c : bytes) {
        const auto byte = static_cast<unsigned char>(c);
        text += Digits[byte >> 4];
        text += Digits[byte & 15];
    }
    return text;
}

std::optional<std::string> FromHex(std::string_view text) {
    const auto digit = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    };
    if (text.size() % 2 != 0) {
        return std::nullopt;
    }
    std::string bytes;
    for (std::size_t i = 0; i < text.size(); i += 2) {
        const int high = digit(text[i]);
        const int low = digit(text[i + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        bytes += static_cast<char>(high * 16 + low);
    }
    return bytes;
}

std::string ToBase64(std::string_view bytes) {
    return Base64(bytes);
}

std::string ToBase64Url(std::string_view bytes) {
    auto text = Base64(bytes);
    for (char& c : text) {
        c = c == '+' ? '-' : c == '/' ? '_' : c;
    }
    text.erase(text.find_last_not_of('=') + 1);
    return text;
}

std::string RandomBytes(std::size_t count) {
    std::string bytes(count, '\0');
    if (RAND_bytes(Out(bytes), static_cast<int>(count)) != 1) {
        return {};
    }
    return bytes;
}

std::optional<std::string> Sha256(std::string_view data) {
    return Digest(EVP_sha256(), data);
}

std::optional<std::string> Sha1Hex(std::string_view data) {
    const auto digest = Digest(EVP_sha1(), data);
    return digest ? std::optional{ToHex(*digest)} : std::nullopt;
}

std::optional<std::string> DeriveKeyFromPassword(std::string_view password, std::string_view salt,
                                                 const PasswordCost& cost) {
    // The cost may come from the cloud: bound the memory it can make us use (512 MiB).
    if (cost.log2_n < 14 || cost.log2_n > 19 || cost.r != 8 || cost.p < 1 || cost.p > 4 ||
        salt.size() < 16) {
        return std::nullopt;
    }
    std::string key(KeySize, '\0');
    constexpr std::uint64_t MaxMemory = 600ull * 1024 * 1024;
    if (EVP_PBE_scrypt(password.data(), password.size(), In(salt), salt.size(),
                       std::uint64_t{1} << cost.log2_n, cost.r, cost.p, MaxMemory, Out(key),
                       key.size()) != 1) {
        return std::nullopt;
    }
    return key;
}

std::optional<std::string> Seal(std::string_view key, std::string_view data,
                                std::string_view context) {
    const auto nonce = RandomBytes(NonceSize);
    if (key.size() != KeySize || nonce.empty()) {
        return std::nullopt;
    }
    std::string tag;
    const auto encrypted = Crypt(EVP_aes_256_gcm(), true, key, nonce, context, data, &tag);
    if (!encrypted) {
        return std::nullopt;
    }
    return nonce + *encrypted + tag;
}

std::optional<std::string> Open(std::string_view key, std::string_view sealed,
                                std::string_view context) {
    if (key.size() != KeySize || sealed.size() < SealOverhead) {
        return std::nullopt;
    }
    std::string tag{sealed.substr(sealed.size() - TagSize)};
    return Crypt(EVP_aes_256_gcm(), false, key, sealed.substr(0, NonceSize), context,
                 sealed.substr(NonceSize, sealed.size() - SealOverhead), &tag);
}

std::optional<FolderKeys> FolderKeys::Derive(std::string_view master) {
    if (master.size() != KeySize) {
        return std::nullopt;
    }
    const auto content = Hmac(master, "eden-cloud-sync content");
    const auto names_mac = Hmac(master, "eden-cloud-sync names 1");
    const auto names_key = Hmac(master, "eden-cloud-sync names 2");
    const auto directories = Hmac(master, "eden-cloud-sync directories");
    if (!content || !names_mac || !names_key || !directories) {
        return std::nullopt;
    }
    FolderKeys keys;
    keys.content = *content;
    keys.names = *names_mac + *names_key;
    keys.directories = *directories;
    return keys;
}

std::optional<std::string> FolderKeys::EncryptName(std::string_view directory,
                                                   std::string_view name) const {
    const Cipher cipher{EVP_CIPHER_fetch(nullptr, "AES-256-SIV", nullptr), &EVP_CIPHER_free};
    // Most names are hashes: storing their bytes keeps paths short.
    const auto bytes = FromHex(name);
    const auto packed = bytes ? 'h' + *bytes : 't' + std::string{name};
    std::string tag;
    const auto encrypted = Crypt(cipher.get(), true, names, {}, directory, packed, &tag);
    return encrypted ? std::optional{ToHex(tag + *encrypted)} : std::nullopt;
}

std::optional<std::string> FolderKeys::DecryptName(std::string_view directory,
                                                   std::string_view text) const {
    const auto bytes = FromHex(text);
    if (!bytes || bytes->size() <= TagSize) {
        return std::nullopt;
    }
    const Cipher cipher{EVP_CIPHER_fetch(nullptr, "AES-256-SIV", nullptr), &EVP_CIPHER_free};
    auto tag = bytes->substr(0, TagSize);
    const auto packed = Crypt(cipher.get(), false, names, {}, directory,
                              std::string_view{*bytes}.substr(TagSize), &tag);
    if (!packed || packed->empty()) {
        return std::nullopt;
    }
    return packed->front() == 'h' ? ToHex(packed->substr(1)) : packed->substr(1);
}

std::optional<std::string> FolderKeys::HideDirectory(std::string_view name) const {
    const auto digest = Hmac(directories, name);
    return digest ? std::optional{ToHex(digest->substr(0, 16))} : std::nullopt;
}

} // namespace CloudSync
