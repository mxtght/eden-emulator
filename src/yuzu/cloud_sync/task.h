// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <type_traits>
#include <utility>

#include <QEventLoop>
#include <QFutureWatcher>
#include <QProgressDialog>
#include <QTimer>
#include <QtConcurrentRun>

namespace CloudSyncUi {

/// Without this, Escape hides the window: the others could be used before the end of the work.
class WaitingDialog final : public QProgressDialog {
public:
    using QProgressDialog::QProgressDialog;

    void reject() override {}
};

/// Runs work on another thread behind a small window, and returns its result. cancel is called if
/// the user gives up: work then has to end soon. Every other window is blocked from the start, so
/// that nothing can happen in the middle of what the caller does.
template <typename Work>
auto RunTask(QWidget* parent, const QString& text, const QString& cancel_text,
             const std::function<void()>& cancel, Work&& work) {
    using Result = std::invoke_result_t<Work>;
    WaitingDialog progress{text, cancel_text, 0, 0, parent};
    progress.setWindowTitle(QObject::tr("Cloud Save Sync"));
    progress.setWindowModality(Qt::ApplicationModal);
    // Shown at once to block the others, but quick answers do not make a window flash.
    progress.setMinimumDuration(0);
    progress.setWindowOpacity(0.0);
    QTimer::singleShot(400, &progress, [&progress] { progress.setWindowOpacity(1.0); });
    progress.setAutoClose(false);
    progress.setAutoReset(false);

    QFutureWatcher<Result> watcher;
    QEventLoop loop;
    QObject::connect(&watcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
    QObject::connect(&progress, &QProgressDialog::canceled, &loop, [&] {
        cancel();
        progress.setLabelText(QObject::tr("Stopping..."));
        progress.setCancelButton(nullptr);
        // The window hides itself after this signal.
        QTimer::singleShot(0, &progress, [&progress] { progress.show(); });
    });
    watcher.setFuture(QtConcurrent::run(std::forward<Work>(work)));
    progress.show();
    // The end of the work is only announced through the loop.
    loop.exec();
    return watcher.result();
}

} // namespace CloudSyncUi
