// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/validated_line_edit.h"

#include <utility>

#include <QEvent>
#include <QPalette>

#include "gui/design_tokens.h"

namespace vecosim::gui {

ValidatedLineEdit::ValidatedLineEdit(QWidget* parent) : QLineEdit(parent) {
    connect(this, &QLineEdit::textChanged, this, [this] { Check(); });
    // Emitted on Enter and on focus loss: values are committed on Enter or focus loss.
    connect(this, &QLineEdit::editingFinished, this, [this] { Commit(); });
}

void ValidatedLineEdit::SetChecker(Checker checker) {
    checker_ = std::move(checker);
    Check();
}

void ValidatedLineEdit::SetCommitter(Committer committer) { committer_ = std::move(committer); }

void ValidatedLineEdit::SetCommittedText(const QString& text) {
    committed_ = text;
    previous_ = text;
    setText(text);
    setModified(false);
    Check();
}

void ValidatedLineEdit::SetHelp(const QString& tool_tip) {
    tool_tip_ = tool_tip;
    UpdateLook();
}

void ValidatedLineEdit::MarkInvalid(const QString& problem) {
    // The refused text was not committed after all, so that entering it again tries again.
    committed_ = previous_;
    problem_ = problem;
    UpdateLook();
}

bool ValidatedLineEdit::Commit() {
    if (!IsValid() || text() == committed_ || !committer_) {
        return false;
    }
    previous_ = committed_;
    committed_ = text();
    committer_(committed_);
    return true;
}

void ValidatedLineEdit::Check() {
    problem_ = checker_ ? checker_(text()) : QString();
    UpdateLook();
}

void ValidatedLineEdit::UpdateLook() {
    updating_look_ = true;
    if (problem_.isEmpty()) {
        setPalette(QPalette());  // back to the inherited palette
        setToolTip(tool_tip_);
    } else {
        // The error color of the design tokens for the current (light or dark) palette.
        QPalette palette;
        palette.setColor(QPalette::Text, design_tokens::ErrorColor(parentWidget() != nullptr ? parentWidget()->palette() : QPalette()));
        setPalette(palette);
        setToolTip(problem_);
    }
    updating_look_ = false;
}

void ValidatedLineEdit::changeEvent(QEvent* event) {
    QLineEdit::changeEvent(event);
    // A theme change while the text is marked: the error color follows the new palette.
    if (event->type() == QEvent::PaletteChange && !updating_look_ && !problem_.isEmpty()) {
        UpdateLook();
    }
}

}  // namespace vecosim::gui
