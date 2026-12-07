// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/collapsible_section.h"

#include <QHBoxLayout>
#include <QSizePolicy>
#include <QToolButton>
#include <QVBoxLayout>

#include "gui/sidebar_form.h"

namespace vecosim::gui {

CollapsibleSection::CollapsibleSection(const QString& title, QWidget* parent)
    : QWidget(parent), header_(new QToolButton(this)), header_row_(new QHBoxLayout()), content_(new QWidget(this)), title_(title) {
    header_->setCheckable(true);
    header_->setAutoRaise(true);
    header_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    header_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // A long title (e.g. a stream name) is elided, so that it never widens the left menu.
    sidebar_form::SetElidedText(header_, title);
    // The 3D view keeps the keyboard focus for the movement keys.
    header_->setFocusPolicy(Qt::NoFocus);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    header_row_->setContentsMargins(0, 0, 0, 0);
    header_row_->addWidget(header_);
    layout->addLayout(header_row_);
    layout->addWidget(content_);

    connect(header_, &QToolButton::toggled, this, &CollapsibleSection::SetExpanded);
    SetExpanded(false);
}

QString CollapsibleSection::Title() const { return title_; }

void CollapsibleSection::SetHeaderIndent(const int indent) { header_row_->setContentsMargins(indent, 0, 0, 0); }

bool CollapsibleSection::IsExpanded() const { return header_->isChecked(); }

void CollapsibleSection::SetExpanded(const bool expanded) {
    header_->setChecked(expanded);
    header_->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
    content_->setVisible(expanded);
}

}  // namespace vecosim::gui
