// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <utility>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include "yuzu/cloud_sync/scrolling_page.h"
#include "yuzu/cloud_sync/storage_settings.h"
#include "yuzu/cloud_sync/text.h"

namespace CloudSyncUi {

using namespace CloudSync;

namespace {

QHBoxLayout* Row(QWidget* title, std::initializer_list<QWidget*> fields) {
    auto* row = new QHBoxLayout;
    row->addWidget(title);
    row->addStretch();
    for (auto* field : fields) {
        row->addWidget(field);
    }
    return row;
}

} // Anonymous namespace

StorageSettings::StorageSettings(bool with_retention)
    : keep{new QSpinBox}, quota_enabled{new QCheckBox(tr("Storage quota"))},
      quota{new QDoubleSpinBox}, unit{new QComboBox},
      reminder_enabled{new QCheckBox(tr("Reminder at"))}, reminder{new QSpinBox},
      block{new QCheckBox(tr("Suspend uploads when the quota is exceeded"))} {
    keep->setRange(1, static_cast<int>(Limits::MaxKeep));
    quota->setDecimals(1);
    quota->setRange(1.0, 1000.0);
    unit->addItem(tr("MB"), QVariant::fromValue<qulonglong>(Megabyte));
    unit->addItem(tr("GB"), QVariant::fromValue<qulonglong>(Gigabyte));
    unit->addItem(tr("TB"), QVariant::fromValue<qulonglong>(Terabyte));
    reminder->setRange(1, 100);
    reminder->setSuffix(tr("% of the quota"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins({});
    auto* keep_title = new QLabel(tr("Versions kept per save"));
    keep_title->setBuddy(keep);
    keep->setAccessibleName(keep_title->text());
    quota->setAccessibleName(quota_enabled->text());
    unit->setAccessibleName(tr("Unit"));
    reminder->setAccessibleName(reminder_enabled->text());
    for (auto* field : std::initializer_list<QWidget*>{keep, quota, unit, reminder}) {
        field->setFocusPolicy(Qt::StrongFocus);
        field->installEventFilter(this);
    }
    auto* keep_note = new QLabel(
        tr("Older versions are deleted from this computer and from the cloud. The current save and "
           "conflicting versions are always kept."));
    keep_note->setWordWrap(true);
    layout->addLayout(Row(keep_title, {keep}));
    layout->addWidget(keep_note);
    layout->addLayout(Row(quota_enabled, {quota, unit}));
    layout->addLayout(Row(reminder_enabled, {reminder}));
    layout->addWidget(block);
    auto* shared_note =
        new QLabel(tr("These settings apply to all computers connected to this cloud folder."));
    shared_note->setWordWrap(true);
    layout->addWidget(shared_note);
    for (auto* widget : std::initializer_list<QWidget*>{keep_title, keep, keep_note}) {
        widget->setVisible(with_retention);
    }

    const auto edited = [this] {
        UpdateFields();
        emit Edited();
    };
    connect(quota_enabled, &QCheckBox::toggled, this, [this, edited](bool enabled) {
        if (enabled) {
            // What comes with a quota unless the user decides otherwise.
            const QSignalBlocker first{reminder_enabled};
            const QSignalBlocker second{block};
            reminder_enabled->setChecked(true);
            block->setChecked(true);
        }
        edited();
    });
    connect(reminder_enabled, &QCheckBox::toggled, this, edited);
    connect(block, &QCheckBox::toggled, this, edited);
    connect(keep, &QSpinBox::valueChanged, this, edited);
    connect(quota, &QDoubleSpinBox::valueChanged, this, edited);
    connect(reminder, &QSpinBox::valueChanged, this, edited);
    connect(unit, &QComboBox::currentIndexChanged, this, edited);
    Load({});
}

bool StorageSettings::eventFilter(QObject* field, QEvent* event) {
    if (event->type() == QEvent::Wheel && !static_cast<QWidget*>(field)->hasFocus()) {
        event->ignore();
        return true;
    }
    return QWidget::eventFilter(field, event);
}

void StorageSettings::Load(const Limits& limits) {
    loaded = limits;
    const QSignalBlocker blocker{this};
    const QSignalBlocker enabled_blocker{quota_enabled};
    keep->setValue(static_cast<int>(limits.keep));
    int index = 0;
    while (index + 1 < unit->count() && limits.quota >= unit->itemData(index + 1).toULongLong()) {
        ++index;
    }
    unit->setCurrentIndex(index);
    quota->setValue(static_cast<double>(limits.quota) /
                    static_cast<double>(unit->itemData(index).toULongLong()));
    quota_enabled->setChecked(limits.quota_enabled);
    reminder_enabled->setChecked(limits.reminder_enabled);
    reminder->setValue(static_cast<int>(limits.reminder_percent));
    block->setChecked(limits.block_uploads);
    UpdateFields();
}

Limits StorageSettings::Read() const {
    auto limits = loaded;
    limits.keep = static_cast<std::uint32_t>(keep->value());
    limits.quota_enabled = quota_enabled->isChecked();
    // One decimal: a tenth of a unit is a whole number of bytes.
    limits.quota = std::min(static_cast<std::uint64_t>(std::llround(quota->value() * 10.0)) *
                                (unit->currentData().toULongLong() / 10),
                            Limits::MaxQuota);
    limits.reminder_enabled = reminder_enabled->isChecked();
    limits.reminder_percent = static_cast<std::uint32_t>(reminder->value());
    limits.block_uploads = block->isChecked();
    return limits;
}

void StorageSettings::UpdateFields() {
    const bool enabled = quota_enabled->isChecked();
    quota->setEnabled(enabled);
    unit->setEnabled(enabled);
    reminder_enabled->setEnabled(enabled);
    reminder->setEnabled(enabled && reminder_enabled->isChecked());
    block->setEnabled(enabled);
}

QuotaDialog::QuotaDialog(QWidget* parent, const Limits& limits)
    : QDialog(parent), settings{new StorageSettings{false}} {
    setWindowTitle(tr("Storage Quota"));
    auto proposed = limits;
    if (!std::exchange(proposed.quota_enabled, true)) {
        proposed.reminder_enabled = true;
        proposed.block_uploads = true;
    }
    settings->Load(proposed);
    auto* introduction = new QLabel(
        tr("The quota covers the saves of all games and all computers in the cloud folder."));
    introduction->setWordWrap(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    Text::NameButtons(buttons);
    auto* page = new QVBoxLayout;
    page->setContentsMargins({});
    page->addWidget(introduction);
    page->addWidget(settings);
    page->addStretch();
    auto* layout = new QVBoxLayout(this);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    layout->addWidget(new ScrollingPage(page, 420));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    Text::WidenButtons(this);
}

} // namespace CloudSyncUi
