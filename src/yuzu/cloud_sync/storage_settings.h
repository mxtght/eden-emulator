// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDialog>
#include <QWidget>

#include "cloud_sync/limits.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;

namespace CloudSyncUi {

/// The limits shared by every computer, as fields.
class StorageSettings final : public QWidget {
    Q_OBJECT

public:
    /// Without the retention, only the quota is shown: the rest is kept as it was loaded.
    explicit StorageSettings(bool with_retention);

    void Load(const CloudSync::Limits& limits);
    [[nodiscard]] CloudSync::Limits Read() const;

signals:
    /// The user changed something.
    void Edited();

private:
    /// The wheel scrolls the page unless the field was selected.
    bool eventFilter(QObject* field, QEvent* event) override;
    void UpdateFields();

    CloudSync::Limits loaded;
    /// How the quota was shown: it may have been rounded, and must not look changed.
    double shown_quota{};
    int shown_unit{};
    QSpinBox* keep;
    QCheckBox* quota_enabled;
    QDoubleSpinBox* quota;
    QComboBox* unit;
    QCheckBox* reminder_enabled;
    QSpinBox* reminder;
    QLabel* reminder_unit;
    QCheckBox* block;
};

/// Asks for the quota only, already enabled.
class QuotaDialog final : public QDialog {
    Q_OBJECT

public:
    QuotaDialog(QWidget* parent, const CloudSync::Limits& limits);

    [[nodiscard]] CloudSync::Limits Result() const {
        return settings->Read();
    }

private:
    StorageSettings* settings;
};

} // namespace CloudSyncUi
