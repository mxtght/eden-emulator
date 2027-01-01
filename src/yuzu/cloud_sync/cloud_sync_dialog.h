// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <string>
#include <vector>

#include <QDialog>

#include "cloud_sync/service.h"

class QGroupBox;
class QLabel;
class QListWidget;
class QPushButton;
class QTreeWidget;

namespace CloudSyncUi {

class Controller;
class StorageSettings;

/// State of the synchronization, and the way in to everything else.
class CloudSyncDialog final : public QDialog {
    Q_OBJECT

public:
    CloudSyncDialog(QWidget* parent, Controller& controller);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void Refresh();
    void ApplySettings();

    Controller& controller;
    QLabel* state;
    QLabel* details;
    QGroupBox* storage;
    StorageSettings* settings;
    QPushButton* apply;
    QPushButton* connect_button;
    QPushButton* retry;
    QPushButton* history;
    QPushButton* disconnect_button;
    /// Changed by the user, and not applied yet.
    bool edited{};
    /// Those of the cloud: applying replaces them.
    bool unreadable{};
    CloudSync::Limits shown;
    /// Whose settings these are.
    std::weak_ptr<CloudSync::SyncManager> source;
};

/// Every version of every save.
class HistoryDialog final : public QDialog {
    Q_OBJECT

public:
    HistoryDialog(QWidget* parent, Controller& controller);

private:
    void LoadSaves();
    void LoadVersions();
    void UpdateButtons();
    void Restore();
    void Copy();
    [[nodiscard]] const CloudSync::VersionInfo* Selected() const;

    Controller& controller;
    std::vector<std::string> keys;
    std::vector<CloudSync::VersionInfo> versions;
    QListWidget* saves;
    QTreeWidget* list;
    QPushButton* restore;
    QPushButton* copy;
};

} // namespace CloudSyncUi
