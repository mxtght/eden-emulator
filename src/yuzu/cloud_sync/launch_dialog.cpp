// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <utility>

#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include "yuzu/cloud_sync/launch_dialog.h"
#include "yuzu/cloud_sync/text.h"

namespace CloudSyncUi {

using namespace CloudSync;

LaunchDialog::LaunchDialog(QWidget* parent, CloudSync::Service& service, SyncManager& manager,
                           std::string save_key, const QString& name, const LaunchPlan& plan,
                           const std::vector<VersionInfo>& history)
    : QDialog(parent) {
    setWindowTitle(tr("Cloud Save Sync"));
    setMinimumWidth(480);
    auto* layout = new QVBoxLayout(this);
    const auto add_text = [layout](const QString& text) {
        auto* label = new QLabel(text);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        layout->addWidget(label);
    };
    const auto describe = [&](const Hash& id) {
        const auto info = std::ranges::find(history, id, &VersionInfo::id);
        return info == history.end() ? tr("Version %1").arg(QString::fromStdString(id.substr(0, 8)))
                                     : Text::Version(*info, service.GetDevice());
    };
    const auto add_button = [this, layout](const QString& text, auto on_click) {
        auto* button = new QPushButton(text);
        button->setAutoDefault(false);
        layout->addWidget(button);
        connect(button, &QPushButton::clicked, this, on_click);
        return button;
    };
    const auto add_copy_button = [&] {
        if (plan.local) {
            add_button(tr("Download a Copy of the Save of This Computer..."),
                       [this, &service, &manager, save_key, local = *plan.local] {
                           SaveCopy(this, service, manager, save_key, local);
                       });
        }
    };

    if (!plan.cloud_checked) {
        add_text(tr("The cloud could not be checked: only the saves kept on this computer are "
                    "shown. The cloud may hold a more recent one."));
    }
    switch (plan.action) {
    case LaunchAction::Update: {
        const auto version = plan.versions.front();
        add_text(
            tr("%1: there is a more recent save than the one in use on this computer.").arg(name));
        add_text(tr("More recent: %1").arg(describe(version)));
        if (plan.local) {
            add_text(tr("In use on this computer: %1").arg(describe(*plan.local)));
        }
        add_text(
            tr("Using the more recent save replaces the one in use on this computer. If you may "
               "need it later, download a copy first."));
        add_copy_button();
        add_button(tr("Use the More Recent Save"), [this, version] {
            choice = Choice{version, {}};
            accept();
        })->setDefault(true);
        add_button(tr("Keep the Save in Use"), [this, plan] {
            if (plan.local) {
                const auto answer = Text::Ask(
                    this, windowTitle(),
                    tr("Also make this save the current one in the cloud?\n\nYour other computers "
                       "will then use it. The more recent save stays in the history.\n\nIf you "
                       "answer No, you will have to choose again once both have "
                       "changed."),
                    QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
                if (answer == QMessageBox::Cancel) {
                    return;
                }
                if (answer == QMessageBox::Yes) {
                    choice = Choice{*plan.local, plan.versions};
                }
            }
            accept();
        });
        break;
    }
    case LaunchAction::OfferRestore: {
        const auto version = plan.versions.front();
        add_text(tr("%1: the save is missing on this computer, but it can be put back.").arg(name));
        add_text(tr("Save found: %1").arg(describe(version)));
        add_button(tr("Get It Back"), [this, version] {
            choice = Choice{version, {}};
            accept();
        })->setDefault(true);
        add_button(tr("Start Without It"), [this] { accept(); });
        break;
    }
    default:
        add_text(tr("%1: there are several saves that progressed separately.").arg(name));
        add_text(
            tr("Choose the save to play with. The others stay in the history: you can get them "
               "back at any time."));
        if (plan.local && !std::ranges::contains(plan.versions, *plan.local)) {
            add_text(tr("On this computer: %1").arg(describe(*plan.local)));
        }
        add_text(
            tr("The save of this computer is replaced, unless you choose it. If you may need it "
               "later, download a copy first."));
        add_copy_button();
        for (const auto& version : plan.versions) {
            auto text = describe(version);
            if (plan.local == version) {
                text = tr("%1 (the save in use here)").arg(text);
            }
            add_button(text, [this, version, plan] {
                auto replaced = plan.versions;
                std::erase(replaced, version);
                choice = Choice{version, std::move(replaced)};
                accept();
            });
        }
        break;
    }
    add_button(tr("Do Not Play Now"), [this] { reject(); });
}

} // namespace CloudSyncUi
