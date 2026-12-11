// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_LIBRARY_PANEL_H_
#define VECOSIM_GUI_LIBRARY_PANEL_H_

#include <optional>

#include <QString>
#include <QStringList>
#include <QWidget>

#include "cosim/system_model.h"

class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace vecosim::gui {

/**
 * @brief The library of the orchestration tab: the built-in nodes, the FMUs shipped with Vecosim
 * (Bundled, hidden while there are none), the FMUs the user added last (Recent FMUs; while there are none, a disabled
 * hint "FMUs you add appear here") and "Add FMU...".
 *
 * Entries are added to the system by dragging them onto the canvas (as kMimeType data) or by double-clicking them
 * (EntryActivated()); FMUs show their file as tooltip, bundled FMUs that Vecosim knows their display name, description
 * and requirements. An entry is a text: EntryForKind() for the built-in nodes, or
 * EntryForFmu() with the FMU's path.
 */
class LibraryPanel : public QWidget {
    Q_OBJECT

   public:
    /// MIME type of a library entry dragged onto the canvas; the data is the entry as UTF-8.
    static constexpr const char* kMimeType = "application/x-vecosim-library-entry";

    /**
     * @brief Returns the entry of a built-in node.
     * @param kind kVisualizer, kTraceWriter or kTracePlayer.
     * @return E.g. "builtin:visualizer".
     */
    static QString EntryForKind(cosim::NodeKind kind);

    /**
     * @brief Returns the entry of an FMU.
     * @param fmu The FMU file.
     * @return "fmu:" and the path.
     */
    static QString EntryForFmu(const QString& fmu);

    /**
     * @brief Reads an entry as a built-in node.
     * @param entry The entry.
     * @return The kind; no value if the entry is not a built-in node.
     */
    static std::optional<cosim::NodeKind> KindOfEntry(const QString& entry);

    /**
     * @brief Reads an entry as an FMU.
     * @param entry The entry.
     * @return The FMU's path; empty if the entry is not an FMU.
     */
    static QString FmuOfEntry(const QString& entry);

    /**
     * @brief Creates the library with its built-in nodes.
     * @param parent Optional Qt parent.
     */
    explicit LibraryPanel(QWidget* parent = nullptr);

    /**
     * @brief Lists the FMUs shipped with Vecosim; the section is hidden while the list is empty.
     * @param fmus The FMU paths.
     */
    void SetBundledFmus(const QStringList& fmus);

    /**
     * @brief Lists the recent FMUs.
     * @param fmus The FMU paths, most recent first.
     */
    void SetRecentFmus(const QStringList& fmus);

    /**
     * @brief Sets the tooltip of a listed FMU, e.g. its model name once its interface is read; a bundled FMU that
     * Vecosim knows also gets its display name (`fmi::FindKnownBundledFmu()`).
     * @param fmu The FMU path.
     * @param description The text shown above the path.
     * @param display_name The name a bundled entry shows instead of its file name; empty keeps the file name. Recent
     * FMUs always show their file name.
     */
    void DescribeFmu(const QString& fmu, const QString& description, const QString& display_name = QString());

    /// @return The tree with the sections Built-in, Bundled and Recent FMUs.
    [[nodiscard]] QTreeWidget* Tree() const { return tree_; }

    /// @return The section of the FMUs shipped with Vecosim.
    [[nodiscard]] QTreeWidgetItem* BundledSection() const { return bundled_; }

    /// @return Whether the Recent FMUs section shows its empty-state hint instead of FMUs.
    [[nodiscard]] bool ShowsRecentFmusHint() const;

    /// @return The section of the recent FMUs; while there are none, its only child is the hint.
    [[nodiscard]] QTreeWidgetItem* RecentSection() const { return recent_; }

   signals:
    /// "Add FMU..." was clicked.
    void AddFmuRequested();

    /**
     * @brief An entry was double-clicked, to add it to the system.
     * @param entry The entry.
     */
    void EntryActivated(const QString& entry);

   private:
    static void Fill(QTreeWidgetItem* section, const QStringList& fmus);

    QTreeWidget* tree_;
    QTreeWidgetItem* built_in_;
    QTreeWidgetItem* bundled_;
    QTreeWidgetItem* recent_;
    QPushButton* add_button_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_LIBRARY_PANEL_H_
