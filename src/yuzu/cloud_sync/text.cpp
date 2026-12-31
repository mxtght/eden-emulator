// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QLocale>
#include <QPushButton>

#include "core/core.h"
#include "core/file_sys/control_metadata.h"
#include "core/file_sys/patch_manager.h"
#include "core/hle/service/acc/profile_manager.h"
#include "qt_common/qt_common.h"
#include "yuzu/cloud_sync/task.h"
#include "yuzu/cloud_sync/text.h"

import common;
import common.fs;

namespace CloudSyncUi {

using namespace CloudSync;

QString Text::Describe(Status status) {
    switch (status) {
    case Status::Success:
    case Status::Unchanged:
        return {};
    case Status::EmptySave:
        return tr("This save is empty.");
    case Status::ChangedDuringCopy:
        return tr("The save was modified during the operation. Try again.");
    case Status::UnsafePath:
        return tr("The save contains a file with an unsupported name.");
    case Status::IoError:
        return tr("A file could not be read or written. Check the available disk space and make "
                  "sure that no other program is using the save.");
    case Status::OtherDisk:
        return tr("This save is a link to another disk and cannot be replaced safely. No changes "
                  "were made.");
    case Status::Corrupted:
        return tr("The data is corrupted and was not used.");
    case Status::NotFound:
        return tr("The save was not found.");
    case Status::Interrupted:
        return tr("This save is in use, or its last replacement was interrupted. Close the game, "
                  "then restart Eden.");
    }
    return {};
}

QString Text::Describe(CloudStatus status) {
    switch (status) {
    case CloudStatus::Success:
        return {};
    case CloudStatus::NotFound:
        return tr("The cloud folder does not contain the expected data. It may have been moved or "
                  "deleted.");
    case CloudStatus::Unavailable:
        return tr("The cloud service cannot be reached. Check the Internet connection.");
    case CloudStatus::Rejected:
        return tr("The request was rejected by the cloud service. The access may have expired, or "
                  "the storage may be full.");
    }
    return {};
}

QString Text::Describe(ServiceStatus status) {
    switch (status) {
    case ServiceStatus::Disabled:
        return tr("Cloud Save Sync is disabled.");
    case ServiceStatus::Running:
        return tr("Cloud Save Sync is enabled.");
    case ServiceStatus::Unsupported:
        return tr("Cloud Save Sync is currently only available on Windows.");
    case ServiceStatus::AlreadyRunning:
        return tr("These saves are already being synchronized by another instance of Eden. Close "
                  "it before continuing.");
    case ServiceStatus::ConnectAgain:
        return tr(
            "The connection settings cannot be read. A new connection to the cloud is required.");
    case ServiceStatus::IoError:
        return tr("The settings could not be saved. Check the available disk space.");
    }
    return {};
}

QString Text::Describe(FolderStatus status) {
    switch (status) {
    case FolderStatus::Success:
        return {};
    case FolderStatus::NotFound:
        return tr("The selected folder is not an Eden folder.");
    case FolderStatus::PasswordNeeded:
        return tr("This Eden folder is protected by a password.");
    case FolderStatus::WrongPassword:
        return tr("Incorrect password.");
    case FolderStatus::NotEncrypted:
        return tr("A password was entered, but this Eden folder is not encrypted. No data was "
                  "uploaded. To encrypt saves, create another folder.");
    case FolderStatus::Unsupported:
        return tr("This Eden folder was created by a more recent version of Eden.");
    case FolderStatus::Damaged:
        return tr("The information file of this Eden folder is corrupted.");
    case FolderStatus::Unavailable:
        return Describe(CloudStatus::Unavailable);
    case FolderStatus::Rejected:
        return Describe(CloudStatus::Rejected);
    case FolderStatus::LocalError:
        return tr("Encryption could not be initialized on this computer.");
    }
    return {};
}

QString Text::Describe(Origin origin) {
    switch (origin) {
    case Origin::Commit:
        return tr("Saved by the game");
    case Origin::Idle:
        return tr("During the game");
    case Origin::Shutdown:
        return tr("When the game stopped");
    case Origin::Untracked:
        return tr("Detected on the computer");
    case Origin::Restore:
        return tr("Restored");
    case Origin::Merge:
        return tr("Conflict resolved");
    }
    return {};
}

QString Text::Describe(const SyncManager::ApplyResult& result) {
    return result.cloud != CloudStatus::Success ? Describe(result.cloud) : Describe(result.local);
}

QString Text::Describe(CloudStatus status, bool canceled) {
    return canceled && status == CloudStatus::Unavailable ? tr("The operation was canceled.")
                                                          : Describe(status);
}

QString Text::Describe(const SyncManager::ApplyResult& result, bool canceled) {
    return result.local == Status::Success ? Describe(result.cloud, canceled) : Describe(result);
}

void Text::NameButtons(QDialogButtonBox* box) {
    for (const auto& [kind, name] :
         {std::pair{QDialogButtonBox::Yes, tr("Yes")}, std::pair{QDialogButtonBox::No, tr("No")},
          std::pair{QDialogButtonBox::Cancel, tr("Cancel")},
          std::pair{QDialogButtonBox::Close, tr("Close")}}) {
        if (auto* button = box->button(kind)) {
            button->setText(name);
        }
    }
}

void Text::WidenButtons(const QWidget* window) {
    for (auto* button : window->findChildren<QPushButton*>()) {
        button->ensurePolished();
        const auto needed = button->sizeHint();
        button->setMinimumSize(needed.width() + 2 * button->fontMetrics().averageCharWidth(),
                               needed.height());
    }
}

QMessageBox::StandardButton Text::Ask(QWidget* parent, const QString& title,
                                      const QString& question,
                                      QMessageBox::StandardButtons buttons) {
    QMessageBox box{QMessageBox::Question, title, question, buttons, parent};
    // Names may come from the cloud.
    box.setTextFormat(Qt::PlainText);
    NameButtons(box.findChild<QDialogButtonBox*>());
    WidenButtons(&box);
    box.setDefaultButton(QMessageBox::No);
    return static_cast<QMessageBox::StandardButton>(box.exec());
}

QString Text::Service(ServiceKind kind) {
    return kind == ServiceKind::OneDrive ? QStringLiteral("OneDrive")
                                         : QStringLiteral("Backblaze B2");
}

QString Text::Date(std::int64_t seconds) {
    return QLocale().toString(QDateTime::fromSecsSinceEpoch(seconds), QLocale::ShortFormat);
}

QString Text::Size(std::uint64_t bytes) {
    // Rounded down, like the part of the quota: 999.9 MB is not 1000 MB yet.
    const auto format = [](const QString& text, std::uint64_t value, std::uint64_t unit) {
        const auto tenths = value / (unit / 10);
        const auto number =
            QLocale().toString(static_cast<double>(tenths) / 10.0, 'f', tenths % 10 == 0 ? 0 : 1);
        // Never at the end of a line without its unit.
        return QString{text}.replace(QLatin1Char(' '), QChar::Nbsp).arg(number);
    };
    if (bytes >= Terabyte) {
        return format(tr("%1 TB"), bytes, Terabyte);
    }
    if (bytes >= Gigabyte) {
        return format(tr("%1 GB"), bytes, Gigabyte);
    }
    if (bytes != 0 && bytes < Megabyte / 10) {
        return format(tr("less than %1 MB"), Megabyte / 10, Megabyte);
    }
    // Decimals only help for small ones.
    return format(tr("%1 MB"), bytes < 10 * Megabyte ? bytes : bytes / Megabyte * Megabyte,
                  Megabyte);
}

QString Text::Quota(const Limits& limits, std::uint64_t used) {
    return tr("%1% of the storage quota is used (%2 of %3).")
        .arg(QString::number(GetQuotaPercent(limits, used)), Size(used), Size(limits.quota));
}

QString Text::Computer(const std::string& device, const std::string& own_device) {
    return device == own_device ? tr("This computer") : tr("Another computer");
}

QString Text::Version(const VersionInfo& version, const std::string& own_device) {
    return tr("%1 - %2 - %3", "date - computer - size")
        .arg(Date(version.created), Computer(version.device, own_device), Size(version.size));
}

QString Text::Save(CloudSync::Service& service, const std::string& save_key) {
    const auto id = service.ReadSaveKey(save_key);
    if (!id) {
        return tr("Save of a profile not present on this computer (%1)")
            .arg(QString::fromStdString(save_key.substr(save_key.rfind('-') + 1)));
    }
    auto name = QStringLiteral("%1").arg(id->title, 16, 16, QLatin1Char('0')).toUpper();
    const FileSys::PatchManager patches{id->title, QtCommon::system->GetFileSystemController(),
                                        QtCommon::system->GetContentProvider()};
    if (const auto metadata = patches.GetControlMetadata().first) {
        name = QString::fromStdString(metadata->GetApplicationName());
    }
    if (id->profile.empty()) {
        return name;
    }
    ::Service::Account::ProfileBase profile{};
    if (!QtCommon::system->GetProfileManager().GetProfileBase(Common::UUID{id->profile}, profile)) {
        return name;
    }
    return tr("%1 (%2)", "game (profile)")
        .arg(name,
             QString::fromStdString(Common::StringFromFixedZeroTerminatedBuffer(
                 reinterpret_cast<const char*>(profile.username.data()), profile.username.size())));
}

void SaveCopy(QWidget* parent, CloudSync::Service& service, SyncManager& manager,
              const std::string& save_key, const Hash& version) {
    const auto parent_directory =
        QFileDialog::getExistingDirectory(parent, Text::tr("Export Destination"), QDir::homePath());
    if (parent_directory.isEmpty()) {
        return;
    }
    // Never over an existing folder.
    const auto directory = QDir{parent_directory}.filePath(
        QStringLiteral("eden-save-%1-%2")
            .arg(QString::fromStdString(save_key.substr(save_key.rfind('-') + 1)),
                 QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))));
    bool canceled = false;
    const auto result = RunTask(
        parent, Text::tr("Exporting the save..."), Text::tr("Cancel"),
        [&service] { service.CancelQuestions(); },
        [&] { return manager.Export(save_key, version, directory.toStdU16String()); }, &canceled);
    service.ResumeQuestions();
    if (Succeeded(result)) {
        QMessageBox::information(parent, Text::tr("Cloud Save Sync"),
                                 Text::tr("The save was exported to:\n%1").arg(directory));
    } else {
        QMessageBox::warning(
            parent, Text::tr("Cloud Save Sync"),
            Text::tr("The save was not exported.\n%1").arg(Text::Describe(result, canceled)));
    }
}

} // namespace CloudSyncUi
