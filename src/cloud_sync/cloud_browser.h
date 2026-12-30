// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "cloud_sync/cloud_provider.h"

namespace CloudSync {

struct CloudDirectory {
    /// Only has a meaning for the service it comes from.
    std::string id;
    std::string name;
};

/// Lets the user choose where the Eden folder goes. An empty identifier is the root.
class CloudBrowser {
public:
    virtual ~CloudBrowser() = default;

    [[nodiscard]] virtual CloudStatus ListDirectories(std::string_view parent,
                                                      std::vector<CloudDirectory>* out) = 0;
    /// Opens the directory if it already exists.
    [[nodiscard]] virtual CloudStatus CreateDirectory(std::string_view parent,
                                                      std::string_view name,
                                                      CloudDirectory* out) = 0;
};

} // namespace CloudSync
