// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_SUPPORT_KEY_INPUT_H_
#define VECOSIM_TESTS_SUPPORT_KEY_INPUT_H_

#include <QString>
#include <Qt>

class QWidget;

namespace vecosim::test {

/**
 * @brief Presses and releases a key in the window of a widget, which hands it to its focus widget as for the user's
 * keys, shortcuts included. Hidden from clang-analyzer, which reports a false use after free inside QTest's key code.
 * @param window Any widget of the window.
 * @param key The key.
 * @param modifiers The modifiers.
 */
void PressKey(QWidget* window, Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier);

/**
 * @brief Types a text into the focus widget of a widget's window, key by key, without shortcut handling.
 * @param window Any widget of the window.
 * @param text The text.
 */
void TypeText(QWidget* window, const QString& text);

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_SUPPORT_KEY_INPUT_H_
