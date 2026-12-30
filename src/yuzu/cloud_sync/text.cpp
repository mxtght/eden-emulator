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
        return tr("The save changed in the meantime. Try again.");
    case Status::UnsafePath:
        return tr("The save holds a file whose name cannot be stored safely.");
    case Status::IoError:
        return tr("A file could not be read or written. Check the free space on the disk, and that "
                  "no other program uses the save.");
    case Status::OtherDisk:
        return tr("This save is a link to another disk: Eden cannot replace it safely. Nothing was "
                  "changed.");
    case Status::Corrupted:
        return tr("The data is damaged, and was not used.");
    case Status::NotFound:
        return tr("The save was not found.");
    case Status::Interrupted:
        return tr(
            "This save is being used, or its last replacement was interrupted. Close the game, "
            "then restart Eden.");
    }
    return {};
}

QString Text::Describe(CloudStatus status) {
    switch (status) {
    case CloudStatus::Success:
        return {};
    case CloudStatus::NotFound:
        return tr("The cloud folder does not hold what was expected. It may have been moved or "
                  "deleted.");
    case CloudStatus::Unavailable:
        return tr("The cloud cannot be reached. Check your Internet connection.");
    case CloudStatus::Rejected:
        return tr("The cloud service refused. Your access may have expired, or your storage may be "
                  "full.");
    }
    return {};
}

QString Text::Describe(ServiceStatus status) {
    switch (status) {
    case ServiceStatus::Disabled:
        return tr("Cloud Save Sync is off.");
    case ServiceStatus::Running:
        return tr("Cloud Save Sync is on.");
    case ServiceStatus::Unsupported:
        return tr("Cloud Save Sync only works on Windows for now.");
    case ServiceStatus::AlreadyRunning:
        return tr("Another Eden window already synchronizes these saves. Close it first.");
    case ServiceStatus::ConnectAgain:
        return tr("The connection settings cannot be read. Connect to the cloud again.");
    case ServiceStatus::IoError:
        return tr("The settings could not be written. Check the free space on the disk.");
    }
    return {};
}

QString Text::Describe(FolderStatus status) {
    switch (status) {
    case FolderStatus::Success:
        return {};
    case FolderStatus::NotFound:
        return tr("This is not an Eden folder.");
    case FolderStatus::PasswordNeeded:
        return tr("This Eden folder is protected by a password.");
    case FolderStatus::WrongPassword:
        return tr("Wrong password.");
    case FolderStatus::NotEncrypted:
        return tr("This Eden folder is not encrypted, although you gave a password. Nothing was "
                  "sent. To encrypt your saves, create another folder.");
    case FolderStatus::Unsupported:
        return tr("This Eden folder was made by a more recent version of Eden.");
    case FolderStatus::Damaged:
        return tr("The information file of this Eden folder is damaged.");
    case FolderStatus::Unavailable:
        return Describe(CloudStatus::Unavailable);
    case FolderStatus::Rejected:
        return Describe(CloudStatus::Rejected);
    case FolderStatus::LocalError:
        return tr("This computer could not prepare the encryption.");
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
        return tr("Found on the computer");
    case Origin::Restore:
        return tr("Chosen by you");
    case Origin::Merge:
        return tr("Conflict settled by you");
    }
    return {};
}

QString Text::Describe(const SyncManager::ApplyResult& result) {
    return result.cloud != CloudStatus::Success ? Describe(result.cloud) : Describe(result.local);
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

QMessageBox::StandardButton Text::Ask(QWidget* parent, const QString& title,
                                      const QString& question,
                                      QMessageBox::StandardButtons buttons) {
    QMessageBox box{QMessageBox::Question, title, question, buttons, parent};
    // Names may come from the cloud.
    box.setTextFormat(Qt::PlainText);
    NameButtons(box.findChild<QDialogButtonBox*>());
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

QString Text::Computer(const std::string& device, const std::string& own_device) {
    return device == own_device ? tr("This computer") : tr("Another computer");
}

QString Text::Version(const VersionInfo& version, const std::string& own_device) {
    return tr("%1 - %2 - %3", "date - computer - size")
        .arg(Date(version.created), Computer(version.device, own_device),
             QLocale().formattedDataSize(static_cast<qint64>(version.size)));
}

QString Text::Save(CloudSync::Service& service, const std::string& save_key) {
    const auto id = service.ReadSaveKey(save_key);
    if (!id) {
        return tr("Save of a profile that is not on this computer (%1)")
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
    const auto parent_directory = QFileDialog::getExistingDirectory(
        parent, Text::tr("Where should the copy of the save be put?"), QDir::homePath());
    if (parent_directory.isEmpty()) {
        return;
    }
    // Never over an existing folder.
    const auto directory = QDir{parent_directory}.filePath(
        QStringLiteral("eden-save-%1-%2")
            .arg(QString::fromStdString(save_key.substr(save_key.rfind('-') + 1)),
                 QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))));
    const auto result = RunTask(
        parent, Text::tr("Copying the save..."), Text::tr("Cancel"),
        [&service] { service.CancelQuestions(); },
        [&] { return manager.Export(save_key, version, directory.toStdU16String()); });
    service.ResumeQuestions();
    if (Succeeded(result)) {
        QMessageBox::information(parent, Text::tr("Cloud Save Sync"),
                                 Text::tr("The save was copied to:\n%1").arg(directory));
    } else {
        QMessageBox::warning(parent, Text::tr("Cloud Save Sync"),
                             Text::tr("The save was not copied.\n%1").arg(Text::Describe(result)));
    }
}

} // namespace CloudSyncUi
