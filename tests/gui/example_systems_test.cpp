// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Help > Open Example System in the main window: the menu lists the examples the
// build copies into <build>/examples, choosing one copies it into a temporary folder with its paths rewritten so that the
// copy still uses the bundled FMUs, the scenario and the 3D models, opens the copy, which validates without Errors, and
// an existing copy is kept unless the user agrees to replace it.

#include "platform/example_systems.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QTest>

#include "editor/system_problems.h"
#include "gui/main_window.h"
#include "gui/orchestration_tab.h"
#include "ssp/ssd_paths.h"
#include "support/collecting_reporter.h"
#include "support/temp_directory.h"

namespace vecosim::gui {

namespace {

constexpr int kInterfaceTimeoutMs = 30000;

const std::filesystem::path kBuildExamples = std::filesystem::u8path(VECOSIM_BUILD_EXAMPLE_DIR);
const std::filesystem::path kBundledFmus = std::filesystem::u8path(VECOSIM_BUNDLED_FMU_DIR);

std::string ReadText(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::string Generic(const std::filesystem::path& path) { return ssp::NormalizePath(path.generic_u8string()); }

const ssp::SsdComponent* FindComponent(const ssp::SsdDocument& document, const std::string& name) {
    const auto found = std::find_if(document.components.begin(), document.components.end(), [&name](const ssp::SsdComponent& component) { return component.name == name; });
    return found == document.components.end() ? nullptr : &*found;
}

std::string ParameterValue(const ssp::SsdComponent& component, const std::string& name) {
    const auto found = std::find_if(component.parameters.begin(), component.parameters.end(), [&name](const ssp::SsdParameter& parameter) { return parameter.name == name; });
    return found == component.parameters.end() ? std::string() : found->value;
}

}  // namespace

class ExampleSystemsTest : public QObject {
    Q_OBJECT

   private slots:

    void init() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        temp_ = std::make_unique<test::TempDirectory>();
        sink_ = std::make_shared<test::CollectingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink_);
        window_ = std::make_unique<MainWindow>(reporter);
        window_->SetExampleCopyRoot(temp_->Path());
        window_->SetExampleCopyPrompter([this](const QString& /*title*/, const QString& question) {
            questions_.push_back(question);
            return choice_;
        });
        // The build tree's examples; the temporary "executable folder" has no installed ones.
        window_->SetExampleSystems(platform::FindExampleSystems(temp_->Path() / "bin", kBuildExamples));
        questions_.clear();
        choice_ = MainWindow::ExampleCopyChoice::kCancel;
    }

    void cleanup() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        window_.reset();
        temp_.reset();
    }

    void listsTheBuildTreesExamplesInTheHelpMenu() {  // NOLINT(readability-identifier-naming): Qt Test slot
        auto* menu = window_->findChild<QMenu*>(QStringLiteral("example_systems_menu"));
        QVERIFY(menu != nullptr);
        auto* help = window_->findChild<QMenu*>(QStringLiteral("help_menu"));
        QVERIFY(help != nullptr);
        QVERIFY(help->actions().contains(menu->menuAction()));
        QCOMPARE(menu->menuAction()->text(), QStringLiteral("Open Example &System"));
        auto* two_vehicles = menu->findChild<QAction*>(QStringLiteral("example_system_two_vehicles"));
        QVERIFY(two_vehicles != nullptr);
        QCOMPARE(two_vehicles->text(), QStringLiteral("Two vehicles"));
        QVERIFY(two_vehicles->toolTip().contains(QStringLiteral("esmini")));
#ifdef VECOSIM_BUNDLED_LIDAR
        // Only where the lidar model is staged (Linux).
        auto* lidar = menu->findChild<QAction*>(QStringLiteral("example_system_two_vehicles_with_lidar"));
        QVERIFY(lidar != nullptr);
        QVERIFY(lidar->toolTip().contains(QStringLiteral("NVIDIA GPU")));
#endif
    }

    void showsADisabledEntryWithoutExamples() {  // NOLINT(readability-identifier-naming): Qt Test slot
        window_->SetExampleSystems({});

        auto* menu = window_->findChild<QMenu*>(QStringLiteral("example_systems_menu"));
        QVERIFY(menu != nullptr);
        QCOMPARE(menu->actions().size(), 1);
        QVERIFY(!menu->actions().front()->isEnabled());
    }

    void opensACopyThatUsesTheBundledFmusAndTheScenario() {  // NOLINT(readability-identifier-naming): Qt Test slot
        auto* action = window_->findChild<QAction*>(QStringLiteral("example_system_two_vehicles"));
        QVERIFY(action != nullptr);

        action->trigger();

        const std::filesystem::path copy = temp_->Path() / "vecosim-examples" / "two_vehicles" / "two_vehicles.ssd";
        QVERIFY(std::filesystem::is_regular_file(copy));
        OrchestrationTab* tab = window_->GetOrchestrationTab();
        QCOMPARE(tab->SystemPath(), QString::fromStdString(copy.u8string()));
        QVERIFY(window_->ShowsOrchestration());
        QVERIFY(!tab->IsModified());
        QVERIFY(questions_.empty());
        const ssp::SsdDocument* document = tab->Document();
        QVERIFY(document != nullptr);
        const ssp::SsdComponent* esmini = FindComponent(*document, "esmini");
        QVERIFY(esmini != nullptr);
        QCOMPARE(esmini->source, Generic(kBundledFmus / "esmini.fmu"));
        QCOMPARE(ParameterValue(*esmini, "xosc_path"), Generic(kBuildExamples / "xosc" / "two_vehicles.xosc"));
        const ssp::SsdComponent* writer = FindComponent(*document, "trace writer");
        QVERIFY(writer != nullptr);
        QCOMPARE(ParameterValue(*writer, "output_folder"), Generic(copy.parent_path() / "output"));
#ifdef VECOSIM_BUNDLED_ESMINI
        // The copy validates without Errors once the esmini FMU's interface is read.
        QTRY_VERIFY_WITH_TIMEOUT(tab->InterfacesComplete(), kInterfaceTimeoutMs);
        QCOMPARE(editor::CountProblems(tab->Problems()).errors, std::size_t {0});
#endif
        QCOMPARE(sink_->Count(report::Severity::kError), std::size_t {0});
    }

    void keepsAnExistingCopyUnlessTheUserAgreesToReplaceIt() {  // NOLINT(readability-identifier-naming): Qt Test slot
        auto* action = window_->findChild<QAction*>(QStringLiteral("example_system_two_vehicles"));
        QVERIFY(action != nullptr);
        action->trigger();
        const std::filesystem::path copy = temp_->Path() / "vecosim-examples" / "two_vehicles" / "two_vehicles.ssd";
        const std::string fresh = ReadText(copy);
        // The user changes the copy (here: another system name) and saves it.
        std::string changed = fresh;
        const std::string name = "name=\"two_vehicles\"";
        for (auto position = changed.find(name); position != std::string::npos; position = changed.find(name)) {
            changed.replace(position, name.size(), "name=\"my_vehicles\"");
        }
        std::ofstream(copy, std::ios::binary) << changed;

        choice_ = MainWindow::ExampleCopyChoice::kKeep;
        QVERIFY(window_->OpenExampleSystem(Example("two_vehicles")));
        QCOMPARE(questions_.size(), std::size_t {1});
        QCOMPARE(ReadText(copy), changed);
        QCOMPARE(window_->GetOrchestrationTab()->Document()->name, std::string("my_vehicles"));

        choice_ = MainWindow::ExampleCopyChoice::kCancel;
        QVERIFY(!window_->OpenExampleSystem(Example("two_vehicles")));
        QCOMPARE(ReadText(copy), changed);

        choice_ = MainWindow::ExampleCopyChoice::kReplace;
        QVERIFY(window_->OpenExampleSystem(Example("two_vehicles")));
        QCOMPARE(ReadText(copy), fresh);
        QCOMPARE(window_->GetOrchestrationTab()->Document()->name, std::string("two_vehicles"));
        QCOMPARE(questions_.size(), std::size_t {3});
    }

    void reportsAnExampleThatCannotBeRead() {  // NOLINT(readability-identifier-naming): Qt Test slot
        const platform::ExampleSystem missing {"missing", "Missing", temp_->Path() / "missing" / "missing.ssd"};

        QVERIFY(!window_->OpenExampleSystem(missing));

        QVERIFY(sink_->Count(report::Severity::kError) > 0);
        QVERIFY(!window_->GetOrchestrationTab()->HasSystem() || window_->GetOrchestrationTab()->IsUntitled());
    }

   private:  // NOLINT(readability-redundant-access-specifiers): ends the moc slot section
    [[nodiscard]] static platform::ExampleSystem Example(const std::string& name) {
        return platform::ExampleSystem {name, platform::ExampleSystemTitle(name), kBuildExamples / "systems" / name / (name + ".ssd")};
    }

    std::unique_ptr<test::TempDirectory> temp_;
    std::shared_ptr<test::CollectingSink> sink_;
    std::unique_ptr<MainWindow> window_;
    std::vector<QString> questions_;
    MainWindow::ExampleCopyChoice choice_ = MainWindow::ExampleCopyChoice::kCancel;
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::ExampleSystemsTest)
#include "example_systems_test.moc"
