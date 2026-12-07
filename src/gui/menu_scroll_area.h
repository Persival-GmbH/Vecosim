// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_MENU_SCROLL_AREA_H_
#define VECOSIM_GUI_MENU_SCROLL_AREA_H_

#include <QScrollArea>

namespace vecosim::gui {

/**
 * @brief Vertically scrolling area of the left menu, wide enough for the menu's fixed texts.
 *
 * The area is as wide as its content needs at least, but not narrower than sidebar_form::SidebarWidth(), plus frame and
 * vertical scroll bar (counted always, so that the width does not jump when the bar appears). The content needs the
 * width of its fixed texts, e.g. "Show occluded detections", which are never cut off whatever the font; it does not
 * grow with names, e.g. a long stream name: the sections share one form layout whose labels wrap and whose combo boxes,
 * stream names and titles elide (sidebar_form). The width only grows, e.g. when a section with a longer fixed text is
 * added, and never shrinks, so it does not jump when sections come and go. The menu only ever scrolls vertically; the
 * user can still widen it with the splitter.
 */
class MenuScrollArea : public QScrollArea {
    Q_OBJECT

   public:
    /**
     * @brief Creates the area and takes ownership of the menu.
     * @param menu The content; resized to the area's width.
     * @param parent Optional Qt parent.
     */
    explicit MenuScrollArea(QWidget* menu, QWidget* parent = nullptr);

    /// @return The menu's width (also the minimum width); the height of a plain scroll area.
    [[nodiscard]] QSize sizeHint() const override;

   protected:
    /// Widens the area when the menu's layout needs more room, e.g. for a new section.
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    [[nodiscard]] int MenuWidth() const;
    void UpdateWidth();

    int content_width_ = 0;  ///< The widest the menu's content has needed so far, at least the sidebar width.
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_MENU_SCROLL_AREA_H_
