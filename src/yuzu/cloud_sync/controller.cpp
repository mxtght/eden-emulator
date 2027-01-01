// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <utility>
#include <vector>

#include <QAction>
#include <QApplication>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QInputDialog>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QStatusBar>
#include <QTranslator>
#include <QtConcurrentRun>

#include "core/core.h"
#include "core/file_sys/vfs/vfs.h"
#include "core/hle/service/acc/profile_manager.h"
#include "core/hle/service/filesystem/save_sync.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/qt_common.h"
#include "yuzu/cloud_sync/cloud_sync_dialog.h"
#include "yuzu/cloud_sync/connect_dialog.h"
#include "yuzu/cloud_sync/controller.h"
#include "yuzu/cloud_sync/launch_dialog.h"
#include "yuzu/cloud_sync/storage_settings.h"
#include "yuzu/cloud_sync/task.h"
#include "yuzu/cloud_sync/text.h"
#include "yuzu/util/clickable_label.h"

import common;
import common.fs;

namespace CloudSyncUi {

using namespace CloudSync;
using namespace std::chrono_literals;

namespace {

/// Below are the programs of the console itself.
constexpr std::uint64_t FirstGameTitle = 0x0100000000010000;

struct LocalProfile {
    std::string id;
    QString name;
};

std::vector<LocalProfile> ListLocalProfiles() {
    std::vector<LocalProfile> profiles;
    const auto& manager = QtCommon::system->GetProfileManager();
    for (const auto& uuid : manager.GetAllUsers()) {
        ::Service::Account::ProfileBase profile{};
        if (uuid.IsInvalid() || !manager.GetProfileBase(uuid, profile)) {
            continue;
        }
        profiles.push_back(
            {uuid.RawString(), QString::fromStdString(Common::StringFromFixedZeroTerminatedBuffer(
                                   reinterpret_cast<const char*>(profile.username.data()),
                                   profile.username.size()))});
    }
    return profiles;
}

void TellLocalProfiles(CloudSync::Service& service) {
    std::vector<std::string> ids;
    for (auto& profile : ListLocalProfiles()) {
        ids.push_back(std::move(profile.id));
    }
    service.SetLocalProfiles(std::move(ids));
}

/// Follows the language of the interface, chosen by Eden or by the system.
void LoadTranslation() {
    static QTranslator translator;
    qApp->removeTranslator(&translator);
    const auto chosen = QString::fromStdString(UISettings::values.language.GetValue());
    // Not the language of the locale: dates may follow another country than the interface.
    const auto language = chosen.isEmpty() ? QLocale().uiLanguages().value(0) : chosen;
    if (translator.load(QStringLiteral("cloud_sync_") +
                            language.section(QRegularExpression{QStringLiteral("[-_]")}, 0, 0),
                        QStringLiteral(":/cloud_sync/"))) {
        qApp->installTranslator(&translator);
    }
}

} // Anonymous namespace

Controller::Controller(QWidget* window_, QMenu* menu, QStatusBar* status_bar,
                       std::function<bool()> is_game_running_)
    : QObject(window_), window{window_}, is_game_running{std::move(is_game_running_)},
      menu_action{(menu->addSeparator(), menu->addAction(QString{}))}, label{new ClickableLabel} {
    StartService();

    connect(menu_action, &QAction::triggered, this, &Controller::OpenDialog);
    label->setContentsMargins(4, 0, 4, 0);
    label->setCursor(Qt::PointingHandCursor);
    label->hide();
    status_bar->addPermanentWidget(label);
    connect(label, &ClickableLabel::clicked, this, &Controller::OpenDialog);
    connect(&timer, &QTimer::timeout, this, &Controller::Update);
    timer.setInterval(1000);
    Retranslate();
}

void Controller::Retranslate() {
    LoadTranslation();
    menu_action->setText(tr("Cloud Save S&ync"));
    Update();
}

Controller::~Controller() {
    SetGlobalService(nullptr);
    StopScan();
    credentials_retry.waitForFinished();
    service->Stop();
}

void Controller::StopScan() {
    scan.cancel();
    scan.waitForFinished();
}

void Controller::ScanSaves() {
    StopScan();
    unfollowed = false;
    const auto manager = service->GetManager();
    // Update starts it later.
    scan_needed = manager && (is_game_running() || preparing);
    if (!manager || scan_needed) {
        return;
    }
    std::vector<std::string> profiles{{}};
    for (const auto& profile : ListLocalProfiles()) {
        profiles.push_back(profile.id);
    }
    std::vector<std::pair<std::string, std::filesystem::path>> found;
    for (const auto& id : ::Service::FileSystem::ListSavesToSync(profiles)) {
        if (auto key = service->GetSaveKey(id)) {
            found.emplace_back(std::move(*key),
                               ::Service::FileSystem::GetSyncedSavePath(*QtCommon::vfs, id));
        }
    }
    scan = QtConcurrent::run(
        [held = manager, found = std::move(found)](QPromise<void>& promise) mutable {
            // Let go before the end is known: the service can then be stopped at once.
            const auto used = std::move(held);
            for (const auto& [key, directory] : found) {
                if (promise.isCanceled()) {
                    return;
                }
                // Failures are part of the state.
                static_cast<void>(used->RecordSave(key, directory));
            }
        });
}

void Controller::StartService() {
    const auto root = Common::FS::GetEdenPath(Common::FS::EdenPath::SaveDir);
    if (service && save_root == root) {
        if (service->GetStatus() == ServiceStatus::AlreadyRunning) {
            // The other window may be closed by now.
            if (service->Start() == ServiceStatus::Running) {
                ScanSaves();
            }
        }
        return;
    }
    if (service) {
        StopScan();
        service->Stop();
    }
    save_root = root;
    // Replacements are prepared next to the saves: moving them must not cross a disk.
    service = std::make_shared<CloudSync::Service>(
        Common::FS::GetEdenPath(Common::FS::EdenPath::EdenDir) / "cloud_sync",
        root / "cloud_sync_work");
    const auto status = service->Start();
    SetGlobalService(service);
    if (status == ServiceStatus::Running) {
        ScanSaves();
    }
}

int Controller::RecordAllSaves() {
    const auto manager = service->GetManager();
    if (!manager) {
        return 0;
    }
    std::vector<std::string> profiles{{}};
    for (const auto& profile : ListLocalProfiles()) {
        profiles.push_back(profile.id);
    }
    return RunTask(
        window, tr("Loading local saves..."), {}, [] {},
        [&] {
            int failures = 0;
            for (const auto& id : ::Service::FileSystem::ListSavesToSync(profiles)) {
                const auto key = service->GetSaveKey(id);
                if (!key) {
                    continue;
                }
                const auto status = manager->RecordSave(
                    *key, ::Service::FileSystem::GetSyncedSavePath(*QtCommon::vfs, id));
                failures += status != Status::Success && status != Status::Unchanged &&
                            status != Status::EmptySave;
            }
            return failures;
        });
}

bool Controller::IsEnabled() const {
    return service->GetStatus() != ServiceStatus::Disabled;
}

bool Controller::IsConnected() const {
    const auto manager = service->GetManager();
    if (!manager) {
        return false;
    }
    const auto state = manager->GetState();
    return state.cloud != CloudStatus::Rejected || state.answered;
}

QString Controller::StorageProblem(const SyncState& state) {
    if (state.limits.unreadable) {
        return tr("The shared settings cannot be read: they are corrupted or come from a more "
                  "recent version of Eden. Old versions are no longer deleted. Apply the settings "
                  "again to replace them.");
    }
    if (state.limits.unsaved) {
        return tr("The storage settings cannot be saved on this computer or shared with the "
                  "others. Some old versions are no longer deleted. Check the available disk "
                  "space.");
    }
    if (state.cleaning == CleaningState::Refused) {
        return tr("Old versions cannot be deleted from the cloud. The access key must allow files "
                  "to be deleted.");
    }
    if (state.cleaning == CleaningState::Suspended) {
        return tr("Some save data is corrupted or missing. Old versions are no longer deleted "
                  "from the cloud.");
    }
    if (state.local_cleaning_blocked) {
        return tr("A local version cannot be read. The space used by old versions on this computer "
                  "is not freed.");
    }
    return {};
}

QString Controller::StateText(bool* out_needs_attention) const {
    bool attention = false;
    QString text;
    const auto manager = service->GetManager();
    if (!manager) {
        attention = IsEnabled();
        text = Text::Describe(service->GetStatus());
    } else {
        const auto state = manager->GetState();
        const auto waiting = static_cast<int>(state.pending);
        QStringList unlinked;
        for (const auto& profile : ListLocalProfiles()) {
            if (!service->GetCloudProfile(profile.id)) {
                unlinked << profile.name;
            }
        }
        if (state.local != Status::Success) {
            attention = true;
            text = (state.local_while_sending ? tr("A save could not be read for upload. A new "
                                                   "attempt will be made automatically: %1")
                                              : tr("A save could not be recorded: %1"))
                       .arg(Text::Describe(state.local));
        } else if (!service->HasSavedCredentials()) {
            attention = true;
            text = tr("The OneDrive credentials could not be stored on this computer. A new "
                      "attempt is in progress. Check the available disk space before closing Eden; "
                      "otherwise, a new sign-in may be required.");
        } else if (unfollowed) {
            attention = true;
            text = tr("The running game was started without synchronization. Its progress will be "
                      "uploaded when it stops. Eden must remain open until then.");
        } else if (state.cloud == CloudStatus::Rejected || state.cloud == CloudStatus::NotFound) {
            attention = true;
            text = Text::Describe(state.cloud);
        } else if (state.uploads_blocked) {
            attention = true;
            text = tr("Storage quota exceeded. Uploads to the cloud are suspended. New saves are "
                      "stored on this computer only.");
        } else if (!unlinked.isEmpty()) {
            attention = true;
            text = tr("The following profiles are not linked to the cloud and their saves are not "
                      "uploaded: %1. Use \"Upload Now\" to link them.")
                       .arg(unlinked.join(QStringLiteral(", ")));
        } else if (state.cloud == CloudStatus::Unavailable) {
            text = tr("Offline. Pending versions: %1").arg(waiting);
        } else if (waiting != 0) {
            text = tr("Upload in progress. Remaining versions: %1").arg(waiting);
        } else if (const auto problem = StorageProblem(state); !problem.isEmpty()) {
            attention = true;
            text = problem;
        } else if (scan_needed && is_game_running()) {
            text = tr("The running game is being synchronized. Other saves will be checked when it "
                      "stops.");
        } else if (state.checking || scan_needed || scan.isRunning()) {
            text = tr("Checking for pending changes...");
        } else {
            text = tr("All saves are synchronized.");
        }
    }
    if (out_needs_attention) {
        *out_needs_attention = attention;
    }
    return text;
}

void Controller::Update() {
    if (service->GetStatus() == ServiceStatus::AlreadyRunning &&
        service->Start() == ServiceStatus::Running) {
        scan_needed = true;
        unfollowed = is_game_running();
    }
    if (scan_needed && !preparing && !is_game_running()) {
        // A question before the game starts is not the end of the game.
        const auto* question = QApplication::activeModalWidget();
        if (!question || qobject_cast<const CloudSyncDialog*>(question)) {
            ScanSaves();
        }
    }
    const bool enabled = IsEnabled();
    if (enabled) {
        TellLocalProfiles(*service);
        const auto now = std::chrono::steady_clock::now();
        if (!service->HasSavedCredentials() && now >= next_credentials_retry &&
            !credentials_retry.isRunning()) {
            next_credentials_retry = now + 30s;
            credentials_retry =
                QtConcurrent::run([retried = service] { retried->RetryCredentials(); });
        }
    }
    label->setVisible(enabled);
    if (enabled != timer.isActive()) {
        enabled ? timer.start() : timer.stop();
    }
    if (enabled) {
        bool attention = false;
        const auto text = StateText(&attention);
        const auto manager = service->GetManager();
        const auto state = manager ? manager->GetState() : SyncState{};
        // Nothing to do for these two.
        const bool is_information = !state.limits.unreadable && !state.limits.unsaved &&
                                    state.cleaning != CleaningState::Refused &&
                                    text == StorageProblem(state);
        // Something more serious may have to be told first.
        const bool not_connected =
            !IsConnected() && (manager ? text == Text::Describe(CloudStatus::Rejected)
                                       : service->GetStatus() == ServiceStatus::ConnectAgain);
        auto short_text =
            not_connected           ? tr("Cloud: not connected")
            : state.uploads_blocked ? tr("Cloud: uploads suspended")
            : attention ? (is_information ? tr("Cloud: warning") : tr("Cloud: action needed"))
            : state.cloud == CloudStatus::Unavailable
                ? tr("Cloud: offline, %1 pending").arg(state.pending)
            : state.pending != 0 ? tr("Cloud: uploading, %1 remaining").arg(state.pending)
            : state.checking || scan_needed || scan.isRunning() ? tr("Cloud: checking")
                                                                : tr("Cloud: up to date");
        const auto& limits = state.limits.limits;
        const auto level = state.usage ? GetQuotaLevel(limits, *state.usage) : QuotaLevel::Normal;
        if (state.usage) {
            short_text += QStringLiteral(" (%1)").arg(Text::Size(*state.usage));
        }
        label->setText(short_text);
        auto tool_tip = text;
        if (level != QuotaLevel::Normal) {
            tool_tip += QLatin1Char('\n') + Text::Quota(limits, *state.usage);
        }
        if (not_connected && state.pending != 0) {
            tool_tip +=
                QLatin1Char('\n') + tr("Versions waiting to be uploaded: %1").arg(state.pending);
        }
        label->setToolTip(tool_tip);
        label->setStyleSheet(not_connected ? QStringLiteral("color: #d0a000;")
                             : attention || level == QuotaLevel::Exceeded
                                 ? QStringLiteral("color: #d04040; font-weight: bold;")
                             : level == QuotaLevel::Reminder
                                 ? QStringLiteral("color: #d0a000; font-weight: bold;")
                                 : QString{});
    }
    emit Changed();
    // Not from here: a message would hold the timer, and what is shown behind it.
    QMetaObject::invokeMethod(this, &Controller::ShowStorageMessages, Qt::QueuedConnection);
}

void Controller::AskForQuota(SyncManager& manager, const Limits& shown, QWidget* parent) {
    auto chosen = shown;
    if (Text::Ask(parent, tr("Cloud Save Sync"),
                  tr("Set a storage quota for the saves in the cloud?\n\nThe quota can be "
                     "changed at any time in the synchronization settings."),
                  QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
        QuotaDialog dialog{parent, shown};
        if (dialog.exec() != QDialog::Accepted) {
            // Asked again next time.
            return;
        }
        chosen = dialog.Result();
    }
    // Another computer may have answered meanwhile: only what was changed here applies.
    if (const auto status = manager.ChangeLimits(shown, chosen); status != Status::Success) {
        QMessageBox::warning(
            parent, tr("Cloud Save Sync"),
            tr("The settings could not be saved.\n%1").arg(Text::Describe(status)));
    }
}

void Controller::ShowStorageMessages() {
    const auto manager = service->GetManager();
    auto* const active = QApplication::activeModalWidget();
    if (!manager || connecting || preparing || is_game_running() ||
        (active && !qobject_cast<CloudSyncDialog*>(active))) {
        return;
    }
    auto* const parent = active ? active : window;
    const auto state = manager->GetState();
    if (state.limits.known && !state.limits.defined && !std::exchange(quota_asked, true)) {
        AskForQuota(*manager, state.limits.limits, parent);
        return;
    }
    if (!state.usage) {
        return;
    }
    const auto& limits = state.limits.limits;
    const auto level = GetQuotaLevel(limits, *state.usage);
    if (std::exchange(quota_shown_for, limits) != limits) {
        quota_level_shown = {};
    }
    // Once each: the size may go back and forth around a limit.
    if (level <= quota_level_shown) {
        return;
    }
    quota_level_shown = level;
    auto text = Text::Quota(limits, *state.usage);
    if (level == QuotaLevel::Exceeded) {
        text = tr("Storage quota exceeded.") + QLatin1Char('\n') + text + QStringLiteral("\n\n") +
               (limits.block_uploads
                    ? tr("Uploads to the cloud are suspended. New saves are stored on this "
                         "computer only.")
                    : tr("Uploads to the cloud continue."));
    }
    QMessageBox::warning(parent, tr("Cloud Save Sync"), text);
}

void Controller::OpenDialog() {
    CloudSyncDialog dialog{window, *this};
    dialog.exec();
}

void Controller::Connect() {
    ConnectDialog dialog{window};
    if (dialog.exec() != QDialog::Accepted || !dialog.Result()) {
        return;
    }
    StopScan();
    connecting = true;
    struct Done {
        bool& connecting;
        ~Done() {
            connecting = false;
        }
    } done{connecting};
    quota_asked = false;
    quota_level_shown = {};
    const auto status = service->Enable(*dialog.Result());
    Update();
    if (status != ServiceStatus::Running) {
        QMessageBox::warning(window, tr("Cloud Save Sync"), Text::Describe(status));
        return;
    }
    static_cast<void>(LinkProfiles(false));
    const int failures = RecordAllSaves();
    Update();
    if (failures != 0) {
        QMessageBox::warning(
            window, tr("Cloud Save Sync"),
            tr("Connection established. Some local saves could not be read: %1.\n%2")
                .arg(failures)
                .arg(Text::Describe(Status::IoError)));
        return;
    }
    bool attention = false;
    if (const auto text = StateText(&attention); attention) {
        QMessageBox::warning(window, tr("Cloud Save Sync"),
                             tr("Connection established.\n%1").arg(text));
        return;
    }
    QMessageBox::information(
        window, tr("Cloud Save Sync"),
        tr("Connection established. Local saves are being uploaded.\n\nEach save will be compared "
           "with the cloud when the game starts, then uploaded each time the game saves."));
}

void Controller::SendEverything() {
    const auto manager = service->GetManager();
    if (!manager) {
        return;
    }
    if (!is_game_running()) {
        static_cast<void>(LinkProfiles(false));
        static_cast<void>(RecordAllSaves());
    }
    manager->RetryUploads();
    Update();
}

void Controller::Disconnect() {
    StopScan();
    const auto status = service->Disable();
    Update();
    if (status != ServiceStatus::Disabled) {
        QMessageBox::warning(window, tr("Cloud Save Sync"), Text::Describe(status));
    }
}

bool Controller::AskToPlayAnyway(const QString& text) {
    QMessageBox box{QMessageBox::Warning, tr("Cloud Save Sync"), text, QMessageBox::NoButton,
                    window};
    box.setTextFormat(Qt::PlainText);
    auto* play = box.addButton(tr("Start the Game"), QMessageBox::AcceptRole);
    // Not a standard button: when Eden starts with a game, it only learns its language once this is
    // shown, and Qt would then put back the English name.
    auto* cancel = box.addButton(tr("Cancel"), QMessageBox::RejectRole);
    Text::WidenButtons(&box);
    // The Enter key never accepts a warning.
    box.setDefaultButton(cancel);
    box.exec();
    return box.clickedButton() == play;
}

bool Controller::LinkProfiles(bool launching, bool* out_linked) {
    // Without a game about to start, there is nothing to give up.
    const auto report = [this, launching](const QString& text) {
        if (launching) {
            return AskToPlayAnyway(text);
        }
        QMessageBox box{QMessageBox::Warning, tr("Cloud Save Sync"), text, QMessageBox::Ok, window};
        box.setTextFormat(Qt::PlainText);
        box.exec();
        return true;
    };
    TellLocalProfiles(*service);
    auto missing = ListLocalProfiles();
    std::erase_if(missing, [this](const LocalProfile& profile) {
        return service->GetCloudProfile(profile.id).has_value();
    });
    if (missing.empty()) {
        return true;
    }
    struct Listing {
        CloudStatus status{};
        std::vector<CloudProfile> profiles;
    };
    const auto cancel = [this] { service->CancelQuestions(); };
    bool canceled = false;
    auto listing = RunTask(
        window, tr("Loading cloud profiles..."), tr("Skip"), cancel,
        [this] {
            Listing found;
            found.status = service->ListCloudProfiles(&found.profiles);
            return found;
        },
        &canceled);
    service->ResumeQuestions();
    if (listing.status != CloudStatus::Success) {
        cloud_skipped = true;
        return report(tr("%1\n\nNew profiles cannot be linked to the cloud at the moment. "
                         "Their saves will remain on this computer until the game is next "
                         "started with a connection available.")
                          .arg(Text::Describe(listing.status, canceled)));
    }
    // Those already used by another profile of this computer cannot be chosen.
    for (const auto& profile : ListLocalProfiles()) {
        if (const auto used = service->GetCloudProfile(profile.id)) {
            std::erase_if(listing.profiles,
                          [&](const CloudProfile& cloud) { return cloud.id == *used; });
        }
    }
    for (const auto& profile : missing) {
        const auto same = std::ranges::find(listing.profiles, profile.id, &CloudProfile::id);
        std::optional<std::string> chosen;
        if (same != listing.profiles.end()) {
            chosen = same->id;
        } else if (!listing.profiles.empty()) {
            QStringList choices;
            std::optional<qsizetype> suggested;
            for (const auto& cloud : listing.profiles) {
                const auto name = QString::fromStdString(cloud.name);
                if (name == profile.name) {
                    suggested = choices.size();
                }
                // The start of the identifier tells apart profiles with the same name.
                choices << tr("%1 (other computer, %2)")
                               .arg(name, QString::fromStdString(cloud.id.substr(0, 4)));
            }
            choices << tr("None (\"%1\" is a new profile)").arg(profile.name);
            // Linking the wrong ones would mix the saves of two people: without the same name, the
            // user has to choose.
            const qsizetype first = suggested ? 0 : 1;
            if (!suggested) {
                choices.prepend(tr("Select a profile"));
            }
            QInputDialog question{window};
            question.setWindowTitle(tr("Cloud Save Sync"));
            question.setCancelButtonText(tr("Skip"));
            question.setComboBoxItems(choices);
            question.setTextValue(choices[suggested.value_or(0)]);
            question.setLabelText(
                tr("Select the cloud profile that corresponds to the local profile \"%1\".\nThe "
                   "saves of both profiles will be synchronized.")
                    .arg(profile.name));
            qsizetype index = -1;
            bool accepted = true;
            while (accepted && index < 0) {
                accepted = question.exec() == QDialog::Accepted;
                index = choices.indexOf(question.textValue()) - first;
            }
            if (!accepted) {
                continue;
            }
            if (index < static_cast<qsizetype>(listing.profiles.size())) {
                chosen = listing.profiles[static_cast<std::size_t>(index)].id;
            }
        }
        if (chosen) {
            if (service->LinkProfile(profile.id, *chosen) != Status::Success) {
                return report(
                    tr("The profile \"%1\" could not be linked to the cloud.").arg(profile.name));
            }
            std::erase_if(listing.profiles,
                          [&](const CloudProfile& cloud) { return cloud.id == *chosen; });
            if (out_linked) {
                *out_linked = true;
            }
            continue;
        }
        const auto published = RunTask(
            window, tr("Adding the profile to the cloud..."), tr("Skip"), cancel,
            [&] { return service->PublishProfile(profile.id, profile.name.toStdString()); },
            &canceled);
        service->ResumeQuestions();
        if (published == CloudStatus::Success) {
            if (out_linked) {
                *out_linked = true;
            }
        } else if (!report(tr("The profile \"%1\" could not be added to the cloud.\n%2")
                               .arg(profile.name, Text::Describe(published, canceled)))) {
            return false;
        }
    }
    return true;
}

bool Controller::PrepareLaunch(std::uint64_t title) {
    if (preparing) {
        return false;
    }
    preparing = true;
    struct Done {
        bool& preparing;
        ~Done() {
            preparing = false;
        }
    } done{preparing};
    StartService();
    if (scan.isRunning()) {
        // Reading other saves would slow down the game. The one being read is finished first.
        scan.cancel();
        RunTask(
            window, tr("Loading local saves..."), {}, [] {},
            [this] {
                scan.waitForFinished();
                return true;
            });
        scan_needed = true;
    }
    if (!IsEnabled() || title < FirstGameTitle) {
        return true;
    }
    const auto manager = service->GetManager();
    if (!manager) {
        return AskToPlayAnyway(tr("%1\n\nProgress will be stored on this computer only.")
                                   .arg(Text::Describe(service->GetStatus())));
    }
    cloud_skipped = false;
    bool linked = false;
    if (!LinkProfiles(true, &linked)) {
        return false;
    }
    if (linked) {
        // Not only those of this game: the others would wait to be played.
        static_cast<void>(RecordAllSaves());
    }

    std::vector<std::string> keys;
    const auto add = [&keys](std::string key) {
        if (!std::ranges::contains(keys, key)) {
            keys.push_back(std::move(key));
        }
    };
    for (const auto& profile : ListLocalProfiles()) {
        if (auto key = service->GetSaveKey({title, profile.id})) {
            add(std::move(*key));
        }
    }
    add(*service->GetSaveKey({title, {}}));
    for (auto& key : service->GetRememberedSaves(title)) {
        add(std::move(key));
    }
    for (const auto& key : keys) {
        Decision decision;
        do {
            decision = CheckSave(key);
        } while (decision == Decision::Retry);
        if (decision == Decision::Cancel) {
            return false;
        }
    }
    launched_saves = std::move(keys);
    Update();
    return true;
}

Controller::Decision Controller::CheckSave(const std::string& save_key) {
    const auto id = service->ReadSaveKey(save_key);
    const auto manager = service->GetManager();
    if (!id || !manager) {
        return Decision::Continue;
    }
    const auto directory = ::Service::FileSystem::GetSyncedSavePath(*QtCommon::vfs, *id);
    struct Check {
        LaunchPlan plan;
        std::vector<VersionInfo> history;
    };
    if (cloud_skipped) {
        service->CancelQuestions();
    }
    const auto check = RunTask(
        window, tr("Comparing the save with the cloud..."), tr("Skip"),
        [this] { service->CancelQuestions(); },
        [&] {
            Check found;
            found.plan = manager->PrepareLaunch(save_key, directory);
            if (!found.plan.versions.empty()) {
                static_cast<void>(
                    manager->GetHistory(save_key, &found.history, nullptr, directory));
            }
            return found;
        });
    service->ResumeQuestions();

    const auto continue_or_cancel = [](bool go_on) {
        return go_on ? Decision::Continue : Decision::Cancel;
    };
    const auto name = Text::Save(*service, save_key);
    if (check.plan.damaged && damage_shown.insert(save_key).second &&
        !AskToPlayAnyway(tr("Some cloud versions of the save for %1 cannot be read and were "
                            "ignored. A more recent save may be missing.\n\nIf the game is "
                            "started, its progress will be uploaded normally.")
                             .arg(name))) {
        damage_shown.erase(save_key);
        return Decision::Cancel;
    }
    switch (check.plan.action) {
    case LaunchAction::Play:
        return Decision::Continue;
    case LaunchAction::CloudUnavailable:
        if (std::exchange(cloud_skipped, true)) {
            return Decision::Continue;
        }
        return continue_or_cancel(AskToPlayAnyway(
            tr("The cloud could not be checked and may contain a more recent save.\n\nThe game can "
               "be started. Its progress will be uploaded when the connection is restored. If "
               "progress was also made on another computer, both saves will be kept and a "
               "selection will be required.")));
    case LaunchAction::LocalError:
        return continue_or_cancel(
            AskToPlayAnyway(tr("The save of %1 could not be checked.\n%2")
                                .arg(name, Text::Describe(check.plan.error))));
    default:
        break;
    }

    if (!check.plan.cloud_checked) {
        // The dialog says it.
        cloud_skipped = true;
    }
    LaunchDialog dialog{window, *service, *manager, save_key, name, check.plan, check.history};
    if (dialog.exec() != QDialog::Accepted) {
        return Decision::Cancel;
    }
    const auto choice = dialog.GetChoice();
    if (!choice) {
        return Decision::Continue;
    }
    bool canceled = false;
    const auto result = RunTask(
        window, tr("Restoring the save..."), tr("Cancel"), [this] { service->CancelQuestions(); },
        [&] {
            if (choice->replaced.empty()) {
                return manager->Update(save_key, directory, choice->version, check.plan.twins);
            }
            auto replaced = choice->replaced;
            replaced.append_range(check.plan.twins);
            return manager->Choose(save_key, directory, choice->version, std::move(replaced));
        },
        &canceled);
    service->ResumeQuestions();
    if (Succeeded(result)) {
        return Decision::Continue;
    }
    if (result.local == Status::ChangedDuringCopy) {
        return Decision::Retry;
    }
    return continue_or_cancel(AskToPlayAnyway(
        tr("The save of %1 was not replaced.\n%2").arg(name, Text::Describe(result, canceled))));
}

void Controller::RecordLaunchedSaves() {
    const auto keys = std::exchange(launched_saves, {});
    const auto manager = service->GetManager();
    if (!manager || keys.empty()) {
        return;
    }
    RunTask(
        window, tr("Loading local saves..."), {}, [] {},
        [&] {
            for (const auto& key : keys) {
                if (const auto id = service->ReadSaveKey(key)) {
                    // Failures are part of the state.
                    static_cast<void>(manager->RecordSave(
                        key, ::Service::FileSystem::GetSyncedSavePath(*QtCommon::vfs, *id)));
                }
            }
            return true;
        });
}

void Controller::OnGameStopped() {
    if (!IsEnabled()) {
        return;
    }
    RecordLaunchedSaves();
    // It was about the game that just stopped. Its saves are still read: see scan_needed.
    unfollowed = false;
    // Also reads the other saves if they have to be.
    Update();
    // At once: Eden may be closing.
    ShowStorageMessages();
    const auto unlinked = service->TakeUnlinkedProfiles();
    if (!unlinked.empty()) {
        QMessageBox::warning(
            window, tr("Cloud Save Sync"),
            tr("The game used a profile that is not linked to the cloud. Its progress is stored on "
               "this computer only and will be uploaded the next time the game is started."));
    }
    const auto manager = service->GetManager();
    const auto state = manager ? manager->GetState() : SyncState{};
    if (state.local != Status::Success) {
        QMessageBox::warning(window, tr("Cloud Save Sync"), StateText());
    }
}

void Controller::WaitBeforeClosing() {
    const auto manager = service->GetManager();
    if (!manager) {
        return;
    }
    if (scan_needed) {
        ScanSaves();
    }
    const auto done = [&] {
        const auto state = manager->GetState();
        // Nothing leaves while uploads are suspended.
        return !scan.isRunning() &&
               (manager->WaitForUploads(0ms) || (state.uploads_blocked && !state.checking));
    };
    const bool scanning = scan.isRunning();
    if (done()) {
        return;
    }
    // Waiting longer is useless when the cloud cannot be reached.
    static constexpr auto Patience = 8s;
    QProgressDialog progress{
        scanning ? tr("Checking for progress that has not been uploaded.\nIf Eden is closed now, "
                      "the check will resume at the next startup.")
                 : tr("The latest progress is being uploaded to the cloud.\nIf Eden is closed now, "
                      "the upload will resume at the next startup."),
        tr("Close Now"), 0, 0, window};
    progress.setWindowTitle(tr("Cloud Save Sync"));
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(0);
    progress.show();
    QEventLoop loop;
    QTimer poll;
    connect(&progress, &QProgressDialog::canceled, &loop, &QEventLoop::quit);
    std::optional<std::chrono::steady_clock::time_point> stuck_since;
    connect(&poll, &QTimer::timeout, &loop, [&] {
        const auto state = manager->GetState();
        if (done()) {
            loop.quit();
        } else if (scan.isRunning()) {
            stuck_since.reset();
        } else if (state.cloud == CloudStatus::Success && state.local == Status::Success) {
            stuck_since.reset();
        } else if (const auto now = std::chrono::steady_clock::now(); !stuck_since) {
            stuck_since = now;
            progress.setLabelText(
                tr("The latest progress could not be uploaded and is stored on this computer "
                   "only.\nA new attempt will be made at the next startup."));
        } else if (now - *stuck_since > Patience) {
            loop.quit();
        }
    });
    poll.start(100);
    loop.exec();
    progress.hide();
    if (scanning && !scan.isRunning() && manager->GetState().local != Status::Success) {
        // That progress is recorded nowhere else.
        QMessageBox::warning(window, tr("Cloud Save Sync"), StateText());
    }
}

} // namespace CloudSyncUi
