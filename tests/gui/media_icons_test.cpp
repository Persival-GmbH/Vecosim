// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/media_icons.h"

#include <array>

#include <QApplication>
#include <QImage>
#include <QStyle>
#include <QTest>

namespace vecosim::gui {

namespace {

constexpr int kIconSize = 16;

constexpr std::array<MediaIcon, 5> kIcons {MediaIcon::kPlay, MediaIcon::kPause, MediaIcon::kStop, MediaIcon::kPreviousFrame, MediaIcon::kNextFrame};

QImage Image(const QIcon& icon) { return icon.pixmap(kIconSize, kIconSize).toImage(); }

}  // namespace

class MediaIconsTest : public QObject {
    Q_OBJECT

   private slots:

    static void EveryControlHasAnIcon() {
        for (const MediaIcon icon : kIcons) {
            const QIcon media_icon = MediaControlIcon(icon, *QApplication::style());
            QVERIFY(!media_icon.isNull());
            QVERIFY(!Image(media_icon).isNull());
        }
    }

    static void PlayPauseAndStopLookDifferent() {
        const QImage play = Image(MediaControlIcon(MediaIcon::kPlay, *QApplication::style()));
        QVERIFY(play != Image(MediaControlIcon(MediaIcon::kPause, *QApplication::style())));
        QVERIFY(play != Image(MediaControlIcon(MediaIcon::kStop, *QApplication::style())));
    }

    // Without an icon theme, e.g. on a platform without one, the style's standard icon is shown.
    static void FallsBackToTheStylesStandardIcon() {
        const QString theme = QIcon::themeName();
        const QString fallback_theme = QIcon::fallbackThemeName();
        QIcon::setThemeName(QStringLiteral("vecosim-test-without-icons"));
        QIcon::setFallbackThemeName(QStringLiteral("vecosim-test-without-icons"));
        if (QIcon::hasThemeIcon(QIcon::ThemeIcon::MediaPlaybackStart)) {
            QIcon::setThemeName(theme);
            QIcon::setFallbackThemeName(fallback_theme);
            QSKIP("The platform provides theme icons without an icon theme (e.g. Windows' icon font).");
        }

        const QImage play = Image(MediaControlIcon(MediaIcon::kPlay, *QApplication::style()));
        const QImage stop = Image(MediaControlIcon(MediaIcon::kStop, *QApplication::style()));
        QIcon::setThemeName(theme);
        QIcon::setFallbackThemeName(fallback_theme);

        QCOMPARE(play, Image(QApplication::style()->standardIcon(QStyle::SP_MediaPlay)));
        QCOMPARE(stop, Image(QApplication::style()->standardIcon(QStyle::SP_MediaStop)));
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::MediaIconsTest)
#include "media_icons_test.moc"
