// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_SYSTEM_CANVAS_VIEW_H_
#define VECOSIM_GUI_SYSTEM_CANVAS_VIEW_H_

#include <optional>

#include <QGraphicsView>
#include <QPoint>
#include <QPointF>
#include <QString>
#include <QStringList>

class QMimeData;

namespace vecosim::gui {

/**
 * @brief The view of the orchestration canvas: wheel zoom around the cursor, panning with the middle mouse
 * button, rubber-band selection with the left one, Fit (key F) and 100%.
 *
 * Keyboard: with a SystemScene, Tab and Shift+Tab select the next and previous node (SystemScene::
 * FocusNextNode()), wrapping around; without nodes they move the keyboard focus on as usual, and Ctrl+Tab is left to
 * the parents (the main window's tabs). The arrow keys ask to move the selected nodes (MoveRequested()) by
 * kKeyboardStep, with Shift by kLargeKeyboardStep; without selected nodes, or while a mouse button is held, they
 * scroll. Escape clears the selection.
 * These keys act only while the canvas has the keyboard focus, so they never take keys from a text field.
 *
 * The scene is not owned. The view keeps the scene's palette and font equal to its own, so a switch between light and
 * dark mode at run time repaints the canvas in the new colors.
 *
 * While drops are allowed (SetDropsAllowed()), it takes `.fmu` files from the file manager and entries dragged
 * from the library (LibraryPanel::kMimeType) and asks for them to be added at the drop point.
 */
class SystemCanvasView : public QGraphicsView {
    Q_OBJECT

   public:
    /// Smallest zoom factor.
    static constexpr double kMinimumZoom = 0.25;
    /// Largest zoom factor.
    static constexpr double kMaximumZoom = 4.0;
    /// Distance an arrow key moves the selected nodes, in scene units.
    static constexpr double kKeyboardStep = 1.0;
    /// Distance Shift and an arrow key move the selected nodes, in scene units: one grid spacing.
    static constexpr double kLargeKeyboardStep = 24.0;

    /**
     * @brief Creates the view.
     * @param scene The scene, not owned; may be nullptr.
     * @param parent Optional Qt parent.
     */
    explicit SystemCanvasView(QGraphicsScene* scene, QWidget* parent = nullptr);

    /// @return The zoom factor; 1 is 100%.
    [[nodiscard]] double Zoom() const;

    /**
     * @brief Sets the zoom factor, limited to kMinimumZoom to kMaximumZoom, around the view's center.
     * @param zoom The zoom factor.
     */
    void SetZoom(double zoom);

    /// @brief Shows the whole system, at most at 100% and at least at kMinimumZoom (a very large system then only fits
    /// partly and is centered).
    void FitAll();

    /**
     * @brief Allows or refuses drops (refused while a run is active).
     * @param allowed Whether drops are taken.
     */
    void SetDropsAllowed(bool allowed) { drops_allowed_ = allowed; }

    /// @return The center of the visible area in scene coordinates.
    [[nodiscard]] QPointF VisibleCenter() const;

   signals:
    /**
     * @brief `.fmu` files were dropped.
     * @param files The files.
     * @param scene_position The drop point in scene coordinates.
     */
    void FmusDropped(const QStringList& files, const QPointF& scene_position);

    /**
     * @brief A library entry was dropped.
     * @param entry The entry (LibraryPanel::kMimeType).
     * @param scene_position The drop point in scene coordinates.
     */
    void LibraryEntryDropped(const QString& entry, const QPointF& scene_position);

    /**
     * @brief An arrow key asks to move the selected nodes (only while the scene is editable and nodes are selected).
     * @param delta The distance in scene units.
     * @param sequence Number of the key sequence: presses of arrow keys without another key (Tab included), a mouse
     * press or a focus change in between have the same number, so that they can form one undo step.
     */
    void MoveRequested(const QPointF& delta, int sequence);

   protected:
    bool event(QEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

   private:
    void SyncSceneStyle();
    [[nodiscard]] bool Accepts(const QMimeData* mime_data) const;
    bool HandleTab(const QKeyEvent& event);
    bool HandleArrow(const QKeyEvent& event);

    bool drops_allowed_ = true;
    int move_sequence_ = 0;  ///< Number of the current sequence of arrow keys (MoveRequested()).

    std::optional<QPoint> pan_start_;  ///< Last mouse position while panning with the middle button.
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_SYSTEM_CANVAS_VIEW_H_
