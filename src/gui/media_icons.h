// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_MEDIA_ICONS_H_
#define VECOSIM_GUI_MEDIA_ICONS_H_

#include <cstdint>

#include <QIcon>

class QStyle;

namespace vecosim::gui {

/// The media controls of the playback bar and the Orchestration toolbar.
enum class MediaIcon : std::uint8_t {
    kPlay,           ///< Play, Run.
    kPause,          ///< Pause.
    kStop,           ///< Stop.
    kPreviousFrame,  ///< Previous frame.
    kNextFrame,      ///< Next frame.
};

/**
 * @brief Returns the icon of a media control from the platform's icon theme, so that it follows light and dark mode:
 * on Windows, Qt draws it from the system's icon font (Segoe Fluent Icons) in the palette's text color; on Linux it is
 * the desktop's icon theme. The style's standard icon is the fallback where the platform has no such icon; on Windows
 * that one is black and looks disabled in dark mode.
 * @param icon The control.
 * @param style The style of the fallback.
 * @return The icon.
 */
QIcon MediaControlIcon(MediaIcon icon, const QStyle& style);

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_MEDIA_ICONS_H_
