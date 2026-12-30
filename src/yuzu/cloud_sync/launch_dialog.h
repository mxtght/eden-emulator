// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <string>
#include <vector>

#include <QDialog>

#include "cloud_sync/service.h"

namespace CloudSyncUi {

/// Asks which version of a save a game should start with. Accepted unless the user gives up
/// playing.
class LaunchDialog final : public QDialog {
    Q_OBJECT

public:
    LaunchDialog(QWidget* parent, CloudSync::Service& service, CloudSync::SyncManager& manager,
                 std::string save_key, const QString& name, const CloudSync::LaunchPlan& plan,
                 const std::vector<CloudSync::VersionInfo>& history);

    struct Choice {
        CloudSync::Hash version;
        /// Empty for a mere update.
        std::vector<CloudSync::Hash> replaced;
    };
    /// Empty to play with the save as it is.
    [[nodiscard]] const std::optional<Choice>& GetChoice() const {
        return choice;
    }

private:
    std::optional<Choice> choice;
};

} // namespace CloudSyncUi
