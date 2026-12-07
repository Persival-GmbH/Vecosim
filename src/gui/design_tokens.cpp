// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/design_tokens.h"

namespace vecosim::gui::design_tokens {

namespace {

// The semantic colors the palette lacks, for light and dark palettes.
constexpr QRgb kErrorLight = 0xffc62828;
constexpr QRgb kErrorDark = 0xffff6e6e;
constexpr QRgb kWarningLight = 0xffb26a00;
constexpr QRgb kWarningDark = 0xffffc04d;

}  // namespace

// How much text is mixed into the base for borders and headers, and window text into the window for the grid.
constexpr qreal kBorderMix = 0.4;
constexpr qreal kHeaderMix = 0.08;
constexpr qreal kGridMix = 0.25;

QColor Mix(const QColor& from, const QColor& to, const qreal amount) {
    const auto channel = [amount](const qreal a, const qreal b) { return a + (b - a) * amount; };
    return QColor::fromRgbF(static_cast<float>(channel(from.redF(), to.redF())), static_cast<float>(channel(from.greenF(), to.greenF())),
                            static_cast<float>(channel(from.blueF(), to.blueF())));
}

QColor BorderColor(const QPalette& palette) { return Mix(palette.color(QPalette::Base), palette.color(QPalette::Text), kBorderMix); }

QColor HeaderColor(const QPalette& palette) { return Mix(palette.color(QPalette::Base), palette.color(QPalette::Text), kHeaderMix); }

QColor GridColor(const QPalette& palette) { return Mix(palette.color(QPalette::Window), palette.color(QPalette::WindowText), kGridMix); }

bool IsDark(const QPalette& palette) { return palette.color(QPalette::Window).lightness() < palette.color(QPalette::WindowText).lightness(); }

QColor ErrorColor(const QPalette& palette) { return QColor::fromRgb(IsDark(palette) ? kErrorDark : kErrorLight); }

QColor WarningColor(const QPalette& palette) { return QColor::fromRgb(IsDark(palette) ? kWarningDark : kWarningLight); }

QColor SeverityColor(const QPalette& palette, const report::Severity severity) {
    switch (severity) {
        case report::Severity::kError:
            return ErrorColor(palette);
        case report::Severity::kWarning:
            return WarningColor(palette);
        case report::Severity::kInfo:
            break;
    }
    return palette.color(QPalette::Highlight);
}

}  // namespace vecosim::gui::design_tokens
