// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <initializer_list>
#include <stop_token>
#include <utility>

#include <QCheckBox>
#include <QDesktopServices>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "yuzu/cloud_sync/connect_dialog.h"
#include "yuzu/cloud_sync/task.h"
#include "yuzu/cloud_sync/text.h"

namespace CloudSyncUi {

using namespace CloudSync;

namespace {

constexpr int MinPasswordLength = 8;

QLabel* MakeText(const QString& text) {
    auto* label = new QLabel(text);
    label->setWordWrap(true);
    label->setTextFormat(Qt::RichText);
    label->setOpenExternalLinks(true);
    return label;
}

QLineEdit* MakeSecret() {
    auto* edit = new QLineEdit;
    edit->setEchoMode(QLineEdit::Password);
    return edit;
}

} // Anonymous namespace

ConnectDialog::ConnectDialog(QWidget* parent)
    : QDialog(parent), transport{CreateHttpTransport()}, pages{new QStackedWidget},
      back{new QPushButton(tr("Back"))}, next{new QPushButton(tr("Next"))} {
    setWindowTitle(tr("Connect to the Cloud"));
    setMinimumSize(520, 420);

    // In the order of Page.
    pages->addWidget(MakeServicePage());
    pages->addWidget(MakeKeyPage());
    pages->addWidget(MakeSignInPage());
    pages->addWidget(MakeFolderPage());
    pages->addWidget(MakePasswordPage());

    auto* cancel = new QPushButton(tr("Cancel"));
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(back);
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(next);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(pages);
    layout->addLayout(buttons);

    next->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(back, &QPushButton::clicked, this, &ConnectDialog::Back);
    connect(next, &QPushButton::clicked, this, &ConnectDialog::Next);
    ShowPage(ServicePage);
}

ConnectDialog::~ConnectDialog() = default;

QWidget* ConnectDialog::MakeServicePage() {
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->addWidget(MakeText(
        tr("<h3>Where should your saves be kept?</h3>Eden connects by itself to the service you "
           "choose. It does not need any other program, and does not talk to them.")));
    use_backblaze = new QRadioButton(tr("Backblaze B2 (recommended)"));
    use_backblaze->setChecked(true);
    use_onedrive = new QRadioButton(tr("OneDrive"));
    layout->addWidget(use_backblaze);
    layout->addWidget(MakeText(
        tr("Made for backups. You create an account and an access key limited to one bucket.")));
    layout->addWidget(use_onedrive);
    layout->addWidget(
        MakeText(tr("Simpler if you already have a Microsoft account. Only personal accounts work. "
                    "Microsoft will give Eden access to all of your OneDrive: Eden only uses the "
                    "folder you choose.")));
    layout->addStretch();
    return page;
}

QWidget* ConnectDialog::MakeKeyPage() {
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->addWidget(MakeText(
        tr("<h3>Backblaze B2 key</h3><ol><li>Open <a "
           "href=\"https://secure.backblaze.com/b2_buckets.htm\">your buckets</a> and create a "
           "<b>private</b> one.</li><li>Open <a "
           "href=\"https://secure.backblaze.com/app_keys.htm\">Application Keys</a> and add a key "
           "with access to this bucket only, <b>Read and Write</b>, with <b>Allow List All Bucket "
           "Names</b> checked.</li><li>Copy both values here. Backblaze shows the key only "
           "once.</li></ol>")));
    auto* form = new QFormLayout;
    key_id = new QLineEdit;
    key_secret = MakeSecret();
    form->addRow(tr("keyID:"), key_id);
    form->addRow(tr("applicationKey:"), key_secret);
    layout->addLayout(form);
    layout->addWidget(
        MakeText(tr("Eden stores them encrypted: only your Windows account can read them.")));
    layout->addStretch();
    return page;
}

QWidget* ConnectDialog::MakeSignInPage() {
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->addWidget(MakeText(tr(
        "<h3>Sign in to OneDrive</h3>Your browser will open the page of Microsoft. Your password "
        "is typed there: Eden never sees it.<br><br>You can take this access back at any time "
        "from <a href=\"https://account.live.com/consent/Manage\">your Microsoft "
        "account</a>.")));
    layout->addStretch();
    return page;
}

QWidget* ConnectDialog::MakeFolderPage() {
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->addWidget(MakeText(
        tr("<h3>Eden folder</h3>A single folder holds the saves of all your games. If you already "
           "use Cloud Save Sync, select its folder. Otherwise, go where you want it and create "
           "it.")));
    folder_path = new QLabel;
    folder_path->setWordWrap(true);
    folder_path->setTextFormat(Qt::PlainText);
    folders = new QListWidget;
    auto* up = new QPushButton(tr("Parent Folder"));
    use_folder = new QPushButton(tr("Use the Selected Eden Folder"));
    create_folder = new QPushButton(tr("Create an Eden Folder Here..."));
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(up);
    buttons->addStretch();
    buttons->addWidget(create_folder);
    buttons->addWidget(use_folder);
    layout->addWidget(folder_path);
    layout->addWidget(folders);
    layout->addWidget(new QLabel(tr("Double-click a folder to open it.")));
    layout->addLayout(buttons);

    connect(up, &QPushButton::clicked, this, [this] {
        if (path.size() > 1) {
            const auto last = path.back();
            path.pop_back();
            if (!Browse()) {
                path.push_back(last);
            }
        }
    });
    connect(folders, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        path.push_back(shown[static_cast<std::size_t>(folders->row(item))]);
        if (!Browse()) {
            path.pop_back();
        }
    });
    connect(folders, &QListWidget::currentRowChanged, this,
            [this](int row) { use_folder->setEnabled(row >= 0); });
    connect(use_folder, &QPushButton::clicked, this, [this] {
        // A copy: the list changes if the folder turns out to be another one.
        const auto directory = shown[static_cast<std::size_t>(folders->currentRow())];
        UseFolder(directory);
    });
    connect(create_folder, &QPushButton::clicked, this, &ConnectDialog::CreateFolder);
    return page;
}

QWidget* ConnectDialog::MakePasswordPage() {
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    password_text = MakeText({});
    encrypt = new QCheckBox(tr("Encrypt my saves before sending them"));
    password = MakeSecret();
    password_again = MakeSecret();
    understood = new QCheckBox(tr("I wrote this password down in a safe place"));
    password_form = new QFormLayout;
    password_form->addRow(tr("Password:"), password);
    password_form->addRow(tr("Password again:"), password_again);
    layout->addWidget(password_text);
    layout->addWidget(encrypt);
    layout->addLayout(password_form);
    layout->addWidget(understood);
    layout->addStretch();
    connect(encrypt, &QCheckBox::toggled, this, [this](bool checked) {
        for (QWidget* widget :
             std::initializer_list<QWidget*>{password, password_again, understood}) {
            widget->setEnabled(checked);
        }
    });
    return page;
}

void ConnectDialog::ShowPage(Page page) {
    pages->setCurrentIndex(page);
    back->setVisible(page != ServicePage);
    // The folder page has its own buttons.
    next->setVisible(page != FolderPage);
    next->setText(page == PasswordPage ? tr("Start Synchronizing")
                  : page == SignInPage ? tr("Open My Browser")
                                       : tr("Next"));
    if (page == PasswordPage) {
        password->clear();
        password_again->clear();
        understood->setChecked(false);
        encrypt->setVisible(creating);
        encrypt->setChecked(!creating);
        password->setEnabled(!creating);
        password_again->setEnabled(false);
        understood->setEnabled(false);
        understood->setVisible(creating);
        password_form->setRowVisible(password_again, creating);
        password_text->setText(
            creating
                ? tr("<h3>Encryption</h3>Encrypted saves cannot be read by anyone else, not even "
                     "by "
                     "the cloud service.<br><br><b>If you lose this password, the saves kept in "
                     "the "
                     "cloud are lost too.</b> Nobody can recover it. The saves on this computer "
                     "are "
                     "never encrypted.")
                : tr("<h3>Protected folder</h3>Enter the password chosen when this Eden folder was "
                     "created."));
    }
}

void ConnectDialog::Fail(const QString& text) {
    QMessageBox box{QMessageBox::Warning, windowTitle(), text, QMessageBox::Ok, this};
    // It may hold names that come from the cloud.
    box.setTextFormat(Qt::PlainText);
    box.exec();
}

void ConnectDialog::Back() {
    switch (pages->currentIndex()) {
    case FolderPage:
        ShowPage(connection.kind == ServiceKind::OneDrive ? SignInPage : KeyPage);
        break;
    case PasswordPage:
        ShowPage(FolderPage);
        break;
    default:
        ShowPage(ServicePage);
    }
}

void ConnectDialog::Next() {
    if (!transport) {
        Fail(Text::Describe(ServiceStatus::Unsupported));
        return;
    }
    switch (pages->currentIndex()) {
    case ServicePage:
        connection = {.kind = use_onedrive->isChecked() ? ServiceKind::OneDrive
                                                        : ServiceKind::Backblaze};
        ShowPage(use_onedrive->isChecked() ? SignInPage : KeyPage);
        break;
    case KeyPage:
        connection.key = {.id = key_id->text().trimmed().toStdString(),
                          .secret = key_secret->text().trimmed().toStdString()};
        if (connection.key.id.empty() || connection.key.secret.empty()) {
            Fail(tr("Both values are needed."));
            return;
        }
        browser = std::make_unique<BackblazeBrowser>(*transport, connection.key);
        StartBrowsing();
        break;
    case SignInPage:
        SignIn();
        break;
    case PasswordPage:
        Finish();
        break;
    default:
        break;
    }
}

void ConnectDialog::SignIn() {
    const std::shared_ptr<LoginListener> listener = CreateLoginListener();
    const auto login = listener ? BeginOneDriveLogin(listener->Port()) : std::nullopt;
    if (!login || !QDesktopServices::openUrl(QUrl(QString::fromStdString(login->url)))) {
        Fail(tr("Your browser could not be opened."));
        return;
    }
    std::stop_source stop;
    const auto message = tr("You can close this page and go back to Eden.").toStdString();
    const auto cancel = [&] {
        stop.request_stop();
        transport->Cancel();
    };
    struct Answer {
        bool refused{};
        CloudStatus status{CloudStatus::Rejected};
        std::string token;
    };
    const auto answer =
        RunTask(this, tr("Waiting for you to sign in, in your browser..."), tr("Cancel"), cancel,
                [&]() -> Answer {
                    while (const auto target = listener->Wait(stop.get_token(), message)) {
                        if (const auto code = ReadOneDriveAnswer(*login, *target)) {
                            Answer signed_in;
                            signed_in.status =
                                FinishOneDriveLogin(*transport, *login, *code, &signed_in.token);
                            return signed_in;
                        }
                        // Browsers also ask for an icon.
                        if (target->contains("error=")) {
                            break;
                        }
                    }
                    return {.refused = true};
                });
    transport->Resume();
    activateWindow();
    if (stop.stop_requested()) {
        return;
    }
    if (answer.status != CloudStatus::Success) {
        Fail(answer.refused ? tr("Microsoft did not give access to Eden.")
                            : Text::Describe(answer.status));
        return;
    }
    connection.refresh_token = answer.token;
    // Calls may happen on another thread, but never while the connection is read here.
    account = std::make_shared<OneDriveAccount>(
        answer.token, [this](const std::string& token) { connection.refresh_token = token; });
    browser = std::make_unique<OneDriveBrowser>(*transport, account);
    StartBrowsing();
}

void ConnectDialog::StartBrowsing() {
    path = {{.id = {}, .name = Text::Service(connection.kind).toStdString()}};
    if (Browse()) {
        ShowPage(FolderPage);
    }
}

bool ConnectDialog::Browse() {
    struct Listing {
        CloudStatus status{};
        std::vector<CloudDirectory> directories;
    };
    auto listing = RunTask(
        this, tr("Reading your folders..."), tr("Cancel"), [this] { transport->Cancel(); },
        [this] {
            Listing found;
            found.status = browser->ListDirectories(path.back().id, &found.directories);
            return found;
        });
    transport->Resume();
    if (listing.status != CloudStatus::Success) {
        const bool wrong_key =
            listing.status == CloudStatus::Rejected && pages->currentIndex() == KeyPage;
        Fail(wrong_key ? tr("Backblaze refused this key. Check both values, and that the key gives "
                            "the access described here.")
                       : Text::Describe(listing.status));
        return false;
    }
    if (connection.kind == ServiceKind::Backblaze && path.size() == 1 &&
        listing.directories.empty()) {
        Fail(tr("This key gives access to no private bucket. Anyone could read your saves in a "
                "public one."));
        return false;
    }
    shown = std::move(listing.directories);
    folders->clear();
    for (const auto& directory : shown) {
        folders->addItem(QString::fromStdString(directory.name));
    }
    folder_path->setTextFormat(Qt::PlainText);
    folder_path->setText(PathText());
    use_folder->setEnabled(false);
    // The first level of Backblaze only has buckets, which hold the folders.
    create_folder->setEnabled(connection.kind == ServiceKind::OneDrive || path.size() > 1);
    return true;
}

QString ConnectDialog::PathText() const {
    QString text;
    for (const auto& directory : path) {
        text += QString::fromStdString(directory.name) + QStringLiteral(" / ");
    }
    return text;
}

std::unique_ptr<CloudProvider> ConnectDialog::MakeProvider(const std::string& directory) {
    if (connection.kind == ServiceKind::OneDrive) {
        return std::make_unique<OneDriveProvider>(*transport, account, directory);
    }
    return std::make_unique<BackblazeProvider>(*transport, connection.key, directory);
}

void ConnectDialog::UseFolder(const CloudDirectory& directory) {
    FolderInfo info;
    const auto provider = MakeProvider(directory.id);
    const auto status = RunTask(
        this, tr("Opening the folder..."), tr("Cancel"), [this] { transport->Cancel(); },
        [&] { return OpenFolder(*provider, std::nullopt, &info); });
    transport->Resume();
    connection.directory = directory.id;
    connection.directory_label = PathText().toStdString() + directory.name;
    creating = false;
    if (status == FolderStatus::Success) {
        const auto answer = Text::Ask(
            this, windowTitle(),
            tr("This Eden folder is not encrypted: anyone who gets into your cloud account can "
               "read "
               "your saves. If you had chosen a password for it, someone changed it: do not go "
               "on.\n\nUse it anyway?"),
            QMessageBox::Yes | QMessageBox::No);
        if (answer != QMessageBox::Yes) {
            return;
        }
        connection.folder = std::move(info);
        result = connection;
        accept();
    } else if (status == FolderStatus::PasswordNeeded) {
        ShowPage(PasswordPage);
    } else if (status == FolderStatus::NotFound) {
        Fail(tr("\"%1\" is not an Eden folder. Open it if you want to create one inside, or create "
                "one next to it.")
                 .arg(QString::fromStdString(directory.name)));
    } else {
        Fail(Text::Describe(status));
    }
}

void ConnectDialog::CreateFolder() {
    QInputDialog question{this};
    question.setWindowTitle(windowTitle());
    question.setCancelButtonText(tr("Cancel"));
    question.setLabelText(tr("Name of the new folder:"));
    question.setTextValue(QStringLiteral("Eden Saves"));
    const bool accepted = question.exec() == QDialog::Accepted;
    const auto name = question.textValue().trimmed();
    if (!accepted || name.isEmpty()) {
        return;
    }
    struct Created {
        CloudStatus status{};
        CloudDirectory directory;
        FolderStatus existing{};
    };
    const auto created = RunTask(
        this, tr("Creating the folder..."), tr("Cancel"), [this] { transport->Cancel(); },
        [&] {
            Created made;
            made.status =
                browser->CreateDirectory(path.back().id, name.toStdString(), &made.directory);
            if (made.status == CloudStatus::Success) {
                FolderInfo info;
                made.existing = OpenFolder(*MakeProvider(made.directory.id), std::nullopt, &info);
            }
            return made;
        });
    transport->Resume();
    if (created.status != CloudStatus::Success) {
        Fail(Text::Describe(created.status));
        return;
    }
    if (created.existing != FolderStatus::NotFound) {
        // There already was an Eden folder with this name.
        UseFolder(created.directory);
        return;
    }
    connection.directory = created.directory.id;
    connection.directory_label = PathText().toStdString() + name.toStdString();
    creating = true;
    ShowPage(PasswordPage);
}

void ConnectDialog::Finish() {
    std::optional<std::string> secret;
    if (encrypt->isChecked()) {
        secret = password->text().toStdString();
        if (creating) {
            if (password->text().size() < MinPasswordLength) {
                Fail(tr("Choose a password of at least %1 characters.").arg(MinPasswordLength));
                return;
            }
            if (password->text() != password_again->text()) {
                Fail(tr("The two passwords are different."));
                return;
            }
            if (!understood->isChecked()) {
                Fail(tr("Write the password down first: without it, the cloud saves are lost."));
                return;
            }
        }
    }
    FolderInfo info;
    const auto provider = MakeProvider(connection.directory);
    const auto status = RunTask(
        this, tr("Preparing the Eden folder..."), tr("Cancel"), [this] { transport->Cancel(); },
        [&] {
            return creating ? CloudSync::CreateFolder(*provider, secret, &info)
                            : OpenFolder(*provider, secret, &info);
        });
    transport->Resume();
    if (status != FolderStatus::Success) {
        Fail(Text::Describe(status));
        return;
    }
    connection.folder = std::move(info);
    result = connection;
    accept();
}

} // namespace CloudSyncUi
