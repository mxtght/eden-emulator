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
#include "yuzu/cloud_sync/scrolling_page.h"
#include "yuzu/cloud_sync/text.h"

namespace CloudSyncUi {

using namespace CloudSync;

LaunchDialog::LaunchDialog(QWidget* parent, CloudSync::Service& service, SyncManager& manager,
                           std::string save_key, const QString& name, const LaunchPlan& plan,
                           const std::vector<VersionInfo>& history)
    : QDialog(parent) {
    setWindowTitle(tr("Cloud Save Sync"));
    auto* layout = new QVBoxLayout;
    layout->setContentsMargins({});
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
    const auto make_button = [this](const QString& text, auto on_click) {
        auto* button = new QPushButton(text);
        button->setAutoDefault(false);
        connect(button, &QPushButton::clicked, this, on_click);
        return button;
    };
    const auto add_button = [layout, &make_button](const QString& text, auto on_click) {
        auto* button = make_button(text, on_click);
        layout->addWidget(button);
        return button;
    };
    const auto add_copy_button = [&] {
        if (plan.local) {
            add_button(tr("Export the Local Save..."),
                       [this, &service, &manager, save_key, local = *plan.local] {
                           SaveCopy(this, service, manager, save_key, local);
                       });
        }
    };

    if (!plan.cloud_checked) {
        add_text(tr("The cloud could not be checked. Only local versions are displayed; the cloud "
                    "may contain a more recent save."));
    }
    switch (plan.action) {
    case LaunchAction::Update: {
        const auto version = plan.versions.front();
        add_text(tr("%1: a more recent save is available.").arg(name));
        add_text(tr("Most recent save: %1").arg(describe(version)));
        if (plan.local) {
            add_text(tr("Local save: %1").arg(describe(*plan.local)));
        }
        add_text(tr("Using the most recent save replaces the local save. Export the local save "
                    "first if it needs to be kept."));
        add_copy_button();
        // Not the default one: the Enter key that started the game must not replace a save.
        add_button(tr("Use the Most Recent Save"), [this, version] {
            choice = Choice{version, {}};
            accept();
        });
        add_button(tr("Keep the Local Save"), [this, plan] {
            if (plan.local) {
                const auto answer =
                    Text::Ask(this, windowTitle(),
                              tr("Set the local save as the current version in the cloud?\n\nIt "
                                 "will be used by the other synchronized computers. The most "
                                 "recent save remains in the history, within the retention "
                                 "limit.\n\nOtherwise, a "
                                 "new selection will be required once both saves have changed."),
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
        add_text(tr("%1: no local save was found, but a previous save can be restored.").arg(name));
        add_text(tr("Available save: %1").arg(describe(version)));
        add_button(tr("Restore the Save"), [this, version] {
            choice = Choice{version, {}};
            accept();
        })->setDefault(true);
        add_button(tr("Start Without Restoring"), [this] { accept(); });
        break;
    }
    default:
        add_text(tr("%1: several conflicting saves were found.").arg(name));
        add_text(
            tr("Select the save to use. The other saves become old versions, which are deleted "
               "beyond the retention limit."));
        if (plan.local && !std::ranges::contains(plan.versions, *plan.local)) {
            add_text(tr("Local save: %1").arg(describe(*plan.local)));
        }
        add_text(tr("The local save is replaced unless it is selected. Export it first if a "
                    "separate copy is needed."));
        add_copy_button();
        for (const auto& version : plan.versions) {
            auto text = describe(version);
            if (plan.local == version) {
                text = tr("%1 (local save)").arg(text);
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
    auto* window_layout = new QVBoxLayout(this);
    window_layout->setSizeConstraint(QLayout::SetFixedSize);
    window_layout->addWidget(new ScrollingPage(layout, 480));
    // Always in sight, however many saves there are.
    window_layout->addWidget(make_button(tr("Cancel Launch"), [this] { reject(); }));
    Text::WidenButtons(this);
}

} // namespace CloudSyncUi
