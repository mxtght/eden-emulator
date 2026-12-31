// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <QFuture>
#include <QObject>
#include <QTimer>

#include "cloud_sync/service.h"

class ClickableLabel;
class QAction;
class QMenu;
class QStatusBar;
class QWidget;

namespace CloudSyncUi {

/// Everything the main window needs to know about the cloud synchronization.
class Controller final : public QObject {
    Q_OBJECT

public:
    Controller(QWidget* window, QMenu* menu, QStatusBar* status_bar,
               std::function<bool()> is_game_running);
    ~Controller() override;

    [[nodiscard]] bool IsEnabled() const;
    /// False when there is no usable access: none, or one the service never accepted since the
    /// start.
    [[nodiscard]] bool IsConnected() const;

    /// Compares the saves a game may use with the cloud, and asks the user what to do when needed.
    /// Returns false if the user prefers not to play.
    [[nodiscard]] bool PrepareLaunch(std::uint64_t title);

    void OnGameStopped();

    /// Links the profiles, records every save and tries the cloud again.
    void SendEverything();

    /// The user chose another language.
    void Retranslate();

    /// Gives a chance to what was not sent yet, while telling the user.
    void WaitBeforeClosing();

    /// Moves to another state. The user confirmed.
    void Connect();
    void Disconnect();

    [[nodiscard]] CloudSync::Service& GetService() const {
        return *service;
    }
    [[nodiscard]] bool IsGameRunning() const {
        return is_game_running();
    }
    /// One line on what is happening, and whether the user has to act.
    [[nodiscard]] QString StateText(bool* out_needs_attention = nullptr) const;
    /// Why the space of old versions is not freed. Empty when it is.
    [[nodiscard]] static QString StorageProblem(const CloudSync::SyncState& state);

signals:
    void Changed();

private:
    enum class Decision { Continue, Retry, Cancel };

    /// Starts again if the user moved the save folder.
    void StartService();
    /// Records every save of this computer. Returns how many could not be.
    [[nodiscard]] int RecordAllSaves();
    /// Looks in the background for what changed while nobody was watching, for instance with
    /// another version of Eden. Waits for the end of the game if there is one.
    void ScanSaves();
    void StopScan();
    /// Asks once whether a quota is wanted, and tells when it is almost or fully used. Does nothing
    /// while that would be in the way.
    void ShowStorageMessages();
    void AskForQuota(CloudSync::SyncManager& manager, const CloudSync::Limits& shown,
                     QWidget* parent);
    /// Catches what the game changed without opening its save as expected.
    void RecordLaunchedSaves();
    void Update();
    void OpenDialog();
    /// Tells through out_linked whether saves can be sent that could not be before.
    [[nodiscard]] bool LinkProfiles(bool launching, bool* out_linked = nullptr);
    [[nodiscard]] Decision CheckSave(const std::string& save_key);
    /// Warns that the save will not be synchronized for now.
    [[nodiscard]] bool AskToPlayAnyway(const QString& text);

    QWidget* window;
    std::function<bool()> is_game_running;
    std::shared_ptr<CloudSync::Service> service;
    std::filesystem::path save_root;
    QAction* menu_action;
    ClickableLabel* label;
    QTimer timer;
    /// The cloud did not answer during this launch: one warning is enough.
    bool cloud_skipped{};
    QFuture<void> scan;
    /// Stores the access to OneDrive again, without holding back the interface.
    QFuture<void> credentials_retry;
    std::chrono::steady_clock::time_point next_credentials_retry{};
    /// Saves have to be read again once no game runs.
    bool scan_needed{};
    /// The service started during a game, which opened its saves without it.
    bool unfollowed{};
    /// A launch is being prepared.
    bool preparing{};
    /// The connection is being set up: its own windows come first.
    bool connecting{};
    bool quota_asked{};
    /// The most serious level already announced, with these settings.
    CloudSync::QuotaLevel quota_level_shown{};
    CloudSync::Limits quota_shown_for;
    /// Saves compared before the game that runs.
    std::vector<std::string> launched_saves;
    /// Saves whose damaged versions were already mentioned.
    std::set<std::string> damage_shown;
};

} // namespace CloudSyncUi
