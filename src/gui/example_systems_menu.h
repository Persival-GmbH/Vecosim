// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_EXAMPLE_SYSTEMS_MENU_H_
#define VECOSIM_GUI_EXAMPLE_SYSTEMS_MENU_H_

#include <vector>

#include <QMenu>

#include "platform/example_systems.h"

namespace vecosim::gui {

/**
 * @brief The submenu Help > Open Example System: one entry per example system found
 * (platform::FindExampleSystems()), titled after its folder, with its description as tooltip; disabled with the entry
 * "No Example Systems Installed" if there are none.
 */
class ExampleSystemsMenu : public QMenu {
    Q_OBJECT

   public:
    /**
     * @brief Creates the empty menu.
     * @param parent Optional Qt parent.
     */
    explicit ExampleSystemsMenu(QWidget* parent = nullptr);

    /**
     * @brief Lists the example systems; replaces the previous entries.
     * @param examples The examples, in menu order.
     */
    void SetExamples(std::vector<platform::ExampleSystem> examples);

    /// @return The listed examples.
    [[nodiscard]] const std::vector<platform::ExampleSystem>& Examples() const { return examples_; }

   signals:
    /**
     * @brief An example was chosen.
     * @param example The example.
     */
    void ExampleChosen(const vecosim::platform::ExampleSystem& example);

   private:
    std::vector<platform::ExampleSystem> examples_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_EXAMPLE_SYSTEMS_MENU_H_
