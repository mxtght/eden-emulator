// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>

#include <QEvent>
#include <QLayout>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>

namespace CloudSyncUi {

/// Always asks for the size of what it shows, whatever the font and the language, and scrolls when
/// the screen is too small. What has to stay in sight, such as the way out, goes outside.
class ScrollingPage final : public QScrollArea {
public:
    ScrollingPage(QLayout* layout, int least_width_) : least_width{least_width_} {
        auto* page = new QWidget;
        page->setLayout(layout);
        setFrameShape(QFrame::NoFrame);
        setFocusPolicy(Qt::NoFocus);
        setWidgetResizable(true);
        setWidget(page);
        // Same background as the window.
        page->setAutoFillBackground(false);
        viewport()->setAutoFillBackground(false);
    }

    QSize sizeHint() const override {
        const auto available = screen()->availableGeometry().size();
        const auto* page = widget();
        int width = std::max(least_width, page->minimumSizeHint().width());
        int height =
            page->hasHeightForWidth() ? page->heightForWidth(width) : page->sizeHint().height();
        // The rest is for what is outside.
        if (const int most = available.height() * 2 / 3; height > most) {
            height = most;
            width += verticalScrollBar()->sizeHint().width();
        }
        if (const int most = available.width() * 9 / 10; width > most) {
            width = most;
            height += horizontalScrollBar()->sizeHint().height();
        }
        return {width, height};
    }
    QSize minimumSizeHint() const override {
        return sizeHint();
    }

protected:
    bool eventFilter(QObject* object, QEvent* event) override {
        if (object == widget() && event->type() == QEvent::LayoutRequest) {
            // The contents changed: the window has to follow.
            updateGeometry();
        }
        if (object == widget() &&
            (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Resize)) {
            // The first time a page is shown, Qt may enlarge it without moving what it holds.
            QTimer::singleShot(0, widget(), [page = widget()] {
                if (page->layout()->geometry().size() != page->size()) {
                    page->layout()->invalidate();
                    page->layout()->activate();
                }
            });
        }
        return QScrollArea::eventFilter(object, event);
    }

private:
    const int least_width;
};

} // namespace CloudSyncUi
