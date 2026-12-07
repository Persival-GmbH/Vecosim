// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/menu_scroll_area.h"

#include <algorithm>

#include <QEvent>
#include <QScrollBar>

#include "gui/sidebar_form.h"

namespace vecosim::gui {

MenuScrollArea::MenuScrollArea(QWidget* menu, QWidget* parent) : QScrollArea(parent) {
    setWidget(menu);
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    UpdateWidth();
}

QSize MenuScrollArea::sizeHint() const { return {MenuWidth(), QScrollArea::sizeHint().height()}; }

bool MenuScrollArea::eventFilter(QObject* watched, QEvent* event) {
    const bool handled = QScrollArea::eventFilter(watched, event);
    if (watched == widget() && event->type() == QEvent::LayoutRequest) {
        UpdateWidth();
    }
    return handled;
}

int MenuScrollArea::MenuWidth() const {
    // The vertical scroll bar is counted always, so the width does not jump when it appears.
    return content_width_ + verticalScrollBar()->sizeHint().width() + 2 * frameWidth();
}

void MenuScrollArea::UpdateWidth() {
    // Only ever wider: the width does not jump back and forth when sections come and go.
    const int content_width = std::max({content_width_, sidebar_form::SidebarWidth(*this), widget() != nullptr ? widget()->minimumSizeHint().width() : 0});
    if (content_width == content_width_) {
        return;
    }
    content_width_ = content_width;
    setMinimumWidth(MenuWidth());
    updateGeometry();
}

}  // namespace vecosim::gui
