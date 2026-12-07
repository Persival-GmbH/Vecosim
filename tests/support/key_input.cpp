// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "support/key_input.h"

#include <QApplication>
#include <QKeyEvent>
#include <QTest>
#include <QWidget>
#include <QWindow>

namespace vecosim::test {

void PressKey(QWidget* window, const Qt::Key key, const Qt::KeyboardModifiers modifiers) {
    // Hidden from clang-tidy's static analyzer, which reports a false use after free inside QTest's key event code
    // (QPointer, qsharedpointer_impl.h), as in playback_bar_test.cpp.
#ifndef __clang_analyzer__
    QTest::keyClick(window->window()->windowHandle(), key, modifiers);
#else
    static_cast<void>(window);
    static_cast<void>(key);
    static_cast<void>(modifiers);
#endif
}

void TypeText(QWidget* window, const QString& text) {
    // Plain text needs no shortcut handling: the keys go to the focus widget directly.
    QWidget* target = window->window()->focusWidget();
    if (target == nullptr) {
        return;
    }
    for (const QChar character : text) {
        QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, QString(character));
        QApplication::sendEvent(target, &press);
        QKeyEvent release(QEvent::KeyRelease, 0, Qt::NoModifier, QString(character));
        QApplication::sendEvent(target, &release);
    }
}

}  // namespace vecosim::test
