// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/example_systems_menu.h"

#include <optional>
#include <string>
#include <utility>

#include <QAction>

#include "editor/example_copy.h"

namespace vecosim::gui {

ExampleSystemsMenu::ExampleSystemsMenu(QWidget* parent) : QMenu(tr("Open Example &System"), parent) {
    setObjectName(QStringLiteral("example_systems_menu"));
    // Tooltips carry the descriptions, e.g. that the lidar example needs an NVIDIA GPU.
    setToolTipsVisible(true);
    SetExamples({});
}

void ExampleSystemsMenu::SetExamples(std::vector<platform::ExampleSystem> examples) {
    examples_ = std::move(examples);
    clear();
    if (examples_.empty()) {
        QAction* none = addAction(tr("No Example Systems Installed"));
        none->setEnabled(false);
        return;
    }
    for (const platform::ExampleSystem& example : examples_) {
        QAction* action = addAction(QString::fromStdString(example.title));
        action->setObjectName(QStringLiteral("example_system_") + QString::fromStdString(example.name));
        const std::optional<std::string> description = editor::ReadSystemDescription(example.ssd);
        const QString tip = description ? QString::fromStdString(*description) : QString::fromStdString(example.ssd.u8string());
        action->setToolTip(tip);
        action->setStatusTip(tip);
        connect(action, &QAction::triggered, this, [this, example] { emit ExampleChosen(example); });
    }
}

}  // namespace vecosim::gui
