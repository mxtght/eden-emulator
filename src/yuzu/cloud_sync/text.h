// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <span>
#include <string>

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QString>

#include "cloud_sync/service.h"

namespace CloudSyncUi {

/// Words shared by the windows of the cloud synchronization.
class Text {
    Q_DECLARE_TR_FUNCTIONS(CloudSyncText)

public:
    static QString Describe(CloudSync::Status status);
    static QString Describe(CloudSync::CloudStatus status);
    static QString Describe(CloudSync::ServiceStatus status);
    static QString Describe(CloudSync::FolderStatus status);
    static QString Describe(CloudSync::Origin origin);
    /// The first trouble of the two.
    static QString Describe(const CloudSync::SyncManager::ApplyResult& result);
    /// Giving up looks like a service that does not answer. Any other failure is a real one, even
    /// after the user gave up.
    static QString Describe(CloudSync::CloudStatus status, bool canceled);
    static QString Describe(const CloudSync::SyncManager::ApplyResult& result, bool canceled);

    /// Eden does not ship the translation of the standard buttons.
    static void NameButtons(QDialogButtonBox* box);
    /// The themes of Eden leave no room around the text of a button. To be called again when a text
    /// changes.
    static void WidenButtons(const QWidget* window);
    /// The Enter key never means yes when there is a No.
    static QMessageBox::StandardButton Ask(QWidget* parent, const QString& title,
                                           const QString& question,
                                           QMessageBox::StandardButtons buttons);

    static QString Service(CloudSync::ServiceKind kind);
    static QString Date(std::int64_t seconds);
    /// In MB, then GB, then TB, as cloud services count.
    static QString Size(std::uint64_t bytes);
    /// How much of the quota is used, with the sizes.
    static QString Quota(const CloudSync::Limits& limits, std::uint64_t used);
    static QString Computer(const std::string& device, const std::string& own_device);
    /// Date, computer and size on one line.
    static QString Version(const CloudSync::VersionInfo& version, const std::string& own_device);
    /// Name of the game and of the profile.
    static QString Save(CloudSync::Service& service, const std::string& save_key);
};

inline bool Succeeded(const CloudSync::SyncManager::ApplyResult& result) {
    return result.cloud == CloudSync::CloudStatus::Success &&
           result.local == CloudSync::Status::Success;
}

/// Lets the user choose where to write a copy of a version, and says what happened.
void SaveCopy(QWidget* parent, CloudSync::Service& service, CloudSync::SyncManager& manager,
              const std::string& save_key, const CloudSync::Hash& version);

} // namespace CloudSyncUi
