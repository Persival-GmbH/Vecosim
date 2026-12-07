// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_ABOUT_DIALOG_H_
#define VECOSIM_GUI_ABOUT_DIALOG_H_

#include <string>
#include <vector>

#include <QDialog>
#include <QString>

#include "about/third_party_components.h"

class QTextBrowser;
class QTreeWidget;
class QTreeWidgetItem;

namespace vecosim::gui {

/**
 * @brief Returns an embedded license text.
 * @param license_file License file relative to the source tree's root, e.g. "licenses/glm.txt" or "LICENSE".
 * @return The text; empty if the file is not embedded.
 */
QString LoadLicenseText(const std::string& license_file);

/**
 * @brief The About dialog: Vecosim's name, version, purpose, copyright and license, and all third-party
 * components with version, license and purpose, and in a section of their own the sensor models shipped
 * with Vecosim; the full license text of the selected entry is shown below the list.
 *
 * Qt is listed with the version in use and a link to the source code of exactly that version. "About Qt"
 * opens Qt's own About box.
 */
class AboutDialog : public QDialog {
    Q_OBJECT

   public:
    /**
     * @brief Creates the dialog with Vecosim selected.
     * @param parent Optional Qt parent.
     */
    explicit AboutDialog(QWidget* parent = nullptr);

    /// @return The list of Vecosim, its third-party components and the section of the bundled sensor models.
    [[nodiscard]] QTreeWidget* ComponentList() const;

    /// @return The heading row "Bundled sensor models", followed by the models; nullptr if there are none.
    [[nodiscard]] QTreeWidgetItem* BundledModelsSection() const { return bundled_models_section_; }

    /// @return The view showing the details and the license text of the selected entry.
    [[nodiscard]] QTextBrowser* LicenseView() const;

   private:
    void FillComponentList();
    void ShowSelectedComponent();

    std::vector<about::ThirdPartyComponent> entries_;  ///< Vecosim, its third-party components, the bundled sensor models, in list order.
    QTreeWidget* component_list_;
    QTextBrowser* license_view_;
    QTreeWidgetItem* bundled_models_section_ = nullptr;  ///< Owned by component_list_.
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_ABOUT_DIALOG_H_
