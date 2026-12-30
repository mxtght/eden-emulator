// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QDialog>

#include "cloud_sync/service.h"

class QCheckBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QRadioButton;
class QStackedWidget;

namespace CloudSyncUi {

/// Leads the user from the choice of a service to an Eden folder.
class ConnectDialog final : public QDialog {
    Q_OBJECT

public:
    explicit ConnectDialog(QWidget* parent);
    ~ConnectDialog() override;

    /// Set once the dialog is accepted.
    [[nodiscard]] const std::optional<CloudSync::Connection>& Result() const {
        return result;
    }

private:
    enum Page { ServicePage, KeyPage, SignInPage, FolderPage, PasswordPage };

    [[nodiscard]] QWidget* MakeServicePage();
    [[nodiscard]] QWidget* MakeKeyPage();
    [[nodiscard]] QWidget* MakeSignInPage();
    [[nodiscard]] QWidget* MakeFolderPage();
    [[nodiscard]] QWidget* MakePasswordPage();

    void ShowPage(Page page);
    void Next();
    void Back();
    void SignIn();
    /// Opens the browser of the service at its first level.
    void StartBrowsing();
    /// Shows what is in the last directory of path. Returns false on failure.
    bool Browse();
    void UseFolder(const CloudSync::CloudDirectory& directory);
    void CreateFolder();
    void Finish();
    void Fail(const QString& text);

    [[nodiscard]] std::unique_ptr<CloudSync::CloudProvider> MakeProvider(
        const std::string& directory);
    [[nodiscard]] QString PathText() const;

    std::unique_ptr<CloudSync::HttpTransport> transport;
    std::shared_ptr<CloudSync::OneDriveAccount> account;
    std::unique_ptr<CloudSync::CloudBrowser> browser;
    /// From the first level to the directory being shown.
    std::vector<CloudSync::CloudDirectory> path;
    std::vector<CloudSync::CloudDirectory> shown;
    CloudSync::Connection connection;
    /// The folder does not exist yet: a password is optional, and has to be chosen.
    bool creating{};
    std::optional<CloudSync::Connection> result;

    QStackedWidget* pages;
    QPushButton* back;
    QPushButton* next;
    QRadioButton* use_backblaze{};
    QRadioButton* use_onedrive{};
    QLineEdit* key_id{};
    QLineEdit* key_secret{};
    QLabel* folder_path{};
    QListWidget* folders{};
    QPushButton* create_folder{};
    QPushButton* use_folder{};
    QLabel* password_text{};
    QCheckBox* encrypt{};
    QFormLayout* password_form{};
    QLineEdit* password{};
    QLineEdit* password_again{};
    QCheckBox* understood{};
};

} // namespace CloudSyncUi
