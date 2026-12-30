// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <utility>

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "core/hle/service/filesystem/save_sync.h"
#include "qt_common/qt_common.h"
#include "yuzu/cloud_sync/cloud_sync_dialog.h"
#include "yuzu/cloud_sync/controller.h"
#include "yuzu/cloud_sync/scrolling_page.h"
#include "yuzu/cloud_sync/task.h"
#include "yuzu/cloud_sync/text.h"

namespace CloudSyncUi {

using namespace CloudSync;

CloudSyncDialog::CloudSyncDialog(QWidget* parent, Controller& controller_)
    : QDialog(parent), controller{controller_}, state{new QLabel}, details{new QLabel},
      connect_button{new QPushButton(tr("Connect..."))}, retry{new QPushButton(tr("Upload Now"))},
      history{new QPushButton(tr("Saves and History..."))},
      disconnect_button{new QPushButton(tr("Disconnect..."))} {
    setWindowTitle(tr("Cloud Save Sync"));
    auto* introduction =
        new QLabel(tr("Save data is uploaded to personal cloud storage each time a game saves, "
                      "protecting it against the loss of this computer."));
    introduction->setWordWrap(true);
    state->setWordWrap(true);
    state->setTextFormat(Qt::PlainText);
    details->setWordWrap(true);
    details->setTextFormat(Qt::PlainText);
    auto* actions = new QHBoxLayout;
    for (auto* button : {connect_button, retry, history, disconnect_button}) {
        button->setAutoDefault(false);
        actions->addWidget(button);
    }
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    Text::NameButtons(close);
    auto* layout = new QVBoxLayout(this);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    auto* texts = new QVBoxLayout;
    texts->setContentsMargins({});
    texts->addWidget(introduction);
    texts->addWidget(state);
    texts->addWidget(details);
    texts->addStretch();
    layout->addWidget(new ScrollingPage(texts, 460));
    layout->addLayout(actions);
    layout->addWidget(close);

    connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(&controller, &Controller::Changed, this, &CloudSyncDialog::Refresh);
    connect(connect_button, &QPushButton::clicked, this, [this] {
        controller.Connect();
        Refresh();
    });
    connect(retry, &QPushButton::clicked, this, [this] { controller.SendEverything(); });
    connect(history, &QPushButton::clicked, this, [this] {
        HistoryDialog dialog{this, controller};
        dialog.exec();
    });
    connect(disconnect_button, &QPushButton::clicked, this, [this] {
        const auto answer =
            Text::Ask(this, windowTitle(),
                      tr("Disable synchronization on this computer?\n\nLocal and cloud saves are "
                         "kept. The cloud credentials are removed from this computer."),
                      QMessageBox::Yes | QMessageBox::No);
        if (answer == QMessageBox::Yes) {
            controller.Disconnect();
            Refresh();
        }
    });
    Text::WidenButtons(this);
    Refresh();
}

void CloudSyncDialog::Refresh() {
    const auto& service = controller.GetService();
    const auto manager = service.GetManager();
    const auto connection = service.GetConnection();
    const bool playing = controller.IsGameRunning();
    state->setText(controller.StateText());
    connect_button->setVisible(!manager);
    disconnect_button->setVisible(controller.IsEnabled());
    retry->setVisible(manager != nullptr);
    history->setVisible(manager != nullptr);
    connect_button->setEnabled(!playing);
    disconnect_button->setEnabled(!playing);
    connect_button->setToolTip(playing ? tr("Unavailable while a game is running.") : QString{});
    disconnect_button->setToolTip(connect_button->toolTip());

    QStringList lines;
    if (manager && connection) {
        const auto current = manager->GetState();
        lines << tr("Service: %1").arg(Text::Service(connection->kind));
        lines << tr("Folder: %1").arg(QString::fromStdString(connection->directory_label));
        lines << (connection->folder.master_key ? tr("Encryption: enabled")
                                                : tr("Encryption: disabled"));
        lines << tr("Last successful upload: %1")
                     .arg(current.last_upload
                              ? Text::Date(std::chrono::duration_cast<std::chrono::seconds>(
                                               current.last_upload->time_since_epoch())
                                               .count())
                              : tr("none in this session"));
        if (current.last_delay) {
            lines << tr("Upload delay: %1 s")
                         .arg(static_cast<double>(current.last_delay->count()) / 1000.0, 0, 'f', 1);
        }
        lines << tr("Pending versions: %1").arg(current.pending);
    }
    details->setText(lines.join(QLatin1Char('\n')));
}

HistoryDialog::HistoryDialog(QWidget* parent, Controller& controller_)
    : QDialog(parent), controller{controller_}, saves{new QListWidget}, list{new QTreeWidget},
      restore{new QPushButton(tr("Restore This Version..."))},
      copy{new QPushButton(tr("Export a Copy..."))} {
    setWindowTitle(tr("Saves and History"));
    resize(QSize{1240, 460}.boundedTo(screen()->availableGeometry().size() * 9 / 10));
    list->setRootIsDecorated(false);
    list->setHeaderLabels(
        {tr("Date"), tr("State"), tr("Computer"), tr("Location"), tr("Size"), tr("Origin")});
    auto* columns = new QHBoxLayout;
    // A long name goes on below instead of being cut.
    saves->setWordWrap(true);
    saves->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    columns->addWidget(saves, 1);
    columns->addWidget(list, 4);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    Text::NameButtons(close);
    close->addButton(copy, QDialogButtonBox::ActionRole);
    close->addButton(restore, QDialogButtonBox::ActionRole);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(columns);
    layout->addWidget(close);

    connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(saves, &QListWidget::currentRowChanged, this, &HistoryDialog::LoadVersions);
    connect(list, &QTreeWidget::itemSelectionChanged, this, &HistoryDialog::UpdateButtons);
    connect(restore, &QPushButton::clicked, this, &HistoryDialog::Restore);
    connect(copy, &QPushButton::clicked, this, &HistoryDialog::Copy);
    Text::WidenButtons(this);
    UpdateButtons();
    // Once the window is there.
    QMetaObject::invokeMethod(this, &HistoryDialog::LoadSaves, Qt::QueuedConnection);
}

void HistoryDialog::LoadSaves() {
    auto& service = controller.GetService();
    const auto manager = service.GetManager();
    if (!manager) {
        return;
    }
    std::vector<std::string> found;
    bool canceled = false;
    const auto status = RunTask(
        this, tr("Loading saves..."), tr("Skip"), [&service] { service.CancelQuestions(); },
        [&] { return manager->ListSaves(&found); }, &canceled);
    service.ResumeQuestions();
    if (status != CloudStatus::Success) {
        QMessageBox::warning(this, windowTitle(),
                             tr("%1\nOnly local versions are displayed.")
                                 .arg(canceled && status == CloudStatus::Unavailable
                                          ? tr("The cloud check was skipped.")
                                          : Text::Describe(status)));
    }
    keys = std::move(found);
    const QSignalBlocker blocker{saves};
    saves->clear();
    for (const auto& key : keys) {
        saves->addItem(Text::Save(service, key));
    }
}

void HistoryDialog::LoadVersions() {
    auto& service = controller.GetService();
    const auto manager = service.GetManager();
    const int row = saves->currentRow();
    list->clear();
    versions.clear();
    if (!manager || row < 0) {
        UpdateButtons();
        return;
    }
    const auto& key = keys[static_cast<std::size_t>(row)];
    const auto id = service.ReadSaveKey(key);
    const auto directory = id ? ::Service::FileSystem::GetSyncedSavePath(*QtCommon::vfs, *id)
                              : std::filesystem::path{};
    std::vector<VersionInfo> found;
    bool damaged = false;
    bool canceled = false;
    const auto status = RunTask(
        this, tr("Loading history..."), tr("Skip"), [&service] { service.CancelQuestions(); },
        [&] { return manager->GetHistory(key, &found, &damaged, directory); }, &canceled);
    service.ResumeQuestions();
    if (status != CloudStatus::Success) {
        QMessageBox::warning(this, windowTitle(),
                             tr("%1\nOnly local versions are displayed.")
                                 .arg(canceled && status == CloudStatus::Unavailable
                                          ? tr("The cloud check was skipped.")
                                          : Text::Describe(status)));
    }
    if (damaged) {
        QMessageBox::warning(this, windowTitle(),
                             tr("Some cloud versions cannot be read and are not displayed."));
    }
    versions = std::move(found);
    for (const auto& version : versions) {
        const auto place = version.in_cloud && version.on_this_computer ? tr("Cloud and computer")
                           : version.in_cloud                           ? tr("Cloud")
                                                                        : tr("This computer only");
        list->addTopLevelItem(new QTreeWidgetItem(
            {Text::Date(version.created), version.current ? tr("Current") : QString{},
             Text::Computer(version.device, service.GetDevice()), place,
             QLocale().formattedDataSize(static_cast<qint64>(version.size)),
             Text::Describe(version.origin)}));
    }
    for (int column = 0; column < list->columnCount(); ++column) {
        list->resizeColumnToContents(column);
    }
    UpdateButtons();
}

const VersionInfo* HistoryDialog::Selected() const {
    const auto items = list->selectedItems();
    const int row = items.isEmpty() ? -1 : list->indexOfTopLevelItem(items.front());
    return row < 0 || static_cast<std::size_t>(row) >= versions.size()
               ? nullptr
               : &versions[static_cast<std::size_t>(row)];
}

void HistoryDialog::UpdateButtons() {
    const auto* version = Selected();
    const int row = saves->currentRow();
    const bool here =
        row >= 0 &&
        controller.GetService().ReadSaveKey(keys[static_cast<std::size_t>(row)]).has_value();
    copy->setEnabled(version != nullptr);
    restore->setEnabled(version && here && !controller.IsGameRunning());
    restore->setToolTip(controller.IsGameRunning() ? tr("Unavailable while a game is running.")
                                                   : QString{});
}

void HistoryDialog::Restore() {
    auto& service = controller.GetService();
    const auto manager = service.GetManager();
    const auto* selected = Selected();
    if (!manager || !selected) {
        return;
    }
    // A copy: the list is loaded again below.
    const auto version = *selected;
    const auto key = keys[static_cast<std::size_t>(saves->currentRow())];
    const auto id = service.ReadSaveKey(key);
    const auto chosen = version.id;
    if (!id) {
        return;
    }
    const auto directory = ::Service::FileSystem::GetSyncedSavePath(*QtCommon::vfs, *id);
    // Another program may have changed the save since: what is about to be replaced has to be
    // known, and offered for export.
    const auto recorded = RunTask(
        this, tr("Loading local saves..."), {}, [] {},
        [&] { return manager->RecordSave(key, directory); });
    if (recorded != Status::Success && recorded != Status::Unchanged &&
        recorded != Status::EmptySave) {
        QMessageBox::warning(this, windowTitle(),
                             tr("The save was not replaced.\n%1").arg(Text::Describe(recorded)));
        return;
    }
    // Otherwise the most recent versions would compete with the one chosen.
    std::vector<VersionInfo> known;
    if (recorded != Status::EmptySave) {
        // Even unchanged: it may have been recorded since the list was loaded.
        known = versions;
        LoadVersions();
    }
    QMessageBox question{
        QMessageBox::Question, windowTitle(),
        tr("Restore this version?\n%1\n\nIt will replace the current save on all synchronized "
           "computers. The current save remains available in the history.")
            .arg(Text::Version(version, service.GetDevice())),
        QMessageBox::Yes | QMessageBox::No, this};
    question.setTextFormat(Qt::PlainText);
    Text::NameButtons(question.findChild<QDialogButtonBox*>());
    // As before any replacement.
    const auto current = std::ranges::find_if(versions, &VersionInfo::current);
    QPushButton* download =
        recorded == Status::EmptySave || current == versions.end()
            ? nullptr
            : question.addButton(tr("Export the Current Save..."), QMessageBox::ActionRole);
    Text::WidenButtons(&question);
    question.setDefaultButton(QMessageBox::No);
    while (true) {
        question.exec();
        if (download && question.clickedButton() == download) {
            SaveCopy(this, service, *manager, key, Hash{current->id});
            continue;
        }
        if (question.standardButton(question.clickedButton()) != QMessageBox::Yes) {
            return;
        }
        break;
    }
    std::vector<Hash> replaced;
    for (const auto& other : versions) {
        if (other.latest && other.id != chosen) {
            replaced.push_back(other.id);
        }
    }
    // Those the cloud showed before are still there, even if it no longer answers.
    for (const auto& other : known) {
        if (other.latest && other.id != chosen &&
            !std::ranges::contains(versions, other.id, &VersionInfo::id)) {
            replaced.push_back(other.id);
        }
    }
    bool canceled = false;
    const auto result = RunTask(
        this, tr("Restoring the save..."), tr("Cancel"), [&service] { service.CancelQuestions(); },
        [&] { return manager->Choose(key, directory, chosen, replaced); }, &canceled);
    service.ResumeQuestions();
    if (Succeeded(result)) {
        QMessageBox::information(this, windowTitle(), tr("The save was restored."));
    } else {
        QMessageBox::warning(
            this, windowTitle(),
            tr("The save was not replaced.\n%1").arg(Text::Describe(result, canceled)));
    }
    LoadVersions();
}

void HistoryDialog::Copy() {
    const auto manager = controller.GetService().GetManager();
    const auto* version = Selected();
    if (manager && version) {
        SaveCopy(this, controller.GetService(), *manager,
                 keys[static_cast<std::size_t>(saves->currentRow())], Hash{version->id});
    }
}

} // namespace CloudSyncUi
