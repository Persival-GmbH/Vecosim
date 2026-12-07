// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/media_icons.h"

#include <QStyle>

namespace vecosim::gui {

namespace {

struct MediaIconSources {
    QIcon::ThemeIcon theme;
    QStyle::StandardPixmap standard;
};

MediaIconSources Sources(const MediaIcon icon) {
    switch (icon) {
        case MediaIcon::kPlay:
            return {QIcon::ThemeIcon::MediaPlaybackStart, QStyle::SP_MediaPlay};
        case MediaIcon::kPause:
            return {QIcon::ThemeIcon::MediaPlaybackPause, QStyle::SP_MediaPause};
        case MediaIcon::kStop:
            return {QIcon::ThemeIcon::MediaPlaybackStop, QStyle::SP_MediaStop};
        case MediaIcon::kPreviousFrame:
            return {QIcon::ThemeIcon::MediaSkipBackward, QStyle::SP_MediaSkipBackward};
        case MediaIcon::kNextFrame:
            return {QIcon::ThemeIcon::MediaSkipForward, QStyle::SP_MediaSkipForward};
    }
    return {QIcon::ThemeIcon::MediaPlaybackStart, QStyle::SP_MediaPlay};
}

}  // namespace

QIcon MediaControlIcon(const MediaIcon icon, const QStyle& style) {
    const MediaIconSources sources = Sources(icon);
    return QIcon::fromTheme(sources.theme, style.standardIcon(sources.standard));
}

}  // namespace vecosim::gui
