// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/lighting_panel.h"

#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QRadioButton>
#include <QSignalSpy>
#include <QSlider>
#include <QTest>

namespace vecosim::gui {

namespace {

QRadioButton* RadioButton(const LightingPanel& panel, const QString& text) {
    for (auto* button : panel.findChildren<QRadioButton*>()) {
        if (button->text() == text) {
            return button;
        }
    }
    return nullptr;
}

QSlider* Slider(const LightingPanel& panel, const QString& accessible_name) {
    for (auto* slider : panel.findChildren<QSlider*>()) {
        if (slider->accessibleName() == accessible_name) {
            return slider;
        }
    }
    return nullptr;
}

QCheckBox* CheckBox(const LightingPanel& panel, const QString& text) {
    for (auto* box : panel.findChildren<QCheckBox*>()) {
        if (box->text() == text) {
            return box;
        }
    }
    return nullptr;
}

bool HasLabel(const LightingPanel& panel, const QString& text) {
    const auto labels = panel.findChildren<QLabel*>();
    return std::any_of(labels.cbegin(), labels.cend(), [&text](const QLabel* label) { return label->text() == text; });
}

}  // namespace

class LightingPanelTest : public QObject {
    Q_OBJECT

   private slots:

    static void ShowsDefaultOptions() {
        const LightingPanel panel;

        QVERIFY(panel.Options() == visualization::LightingOptions {});
        QVERIFY(RadioButton(panel, QStringLiteral("Sky"))->isChecked());
    }

    // A long fixed text is never shortened, whatever the font: the panel needs its full width, and the left menu is as
    // wide as that (MenuScrollArea).
    static void LongTextsAreShownInFull() {
        LightingPanel panel;
        auto* box = CheckBox(panel, QStringLiteral("Show occluded detections"));
        if (box == nullptr) {
            QFAIL("The check box \"Show occluded detections\" is missing.");
        }
        QVERIFY(box->toolTip().startsWith(QStringLiteral("Render occluded detections")));

        panel.resize(panel.minimumSizeHint().width(), 400);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));

        QCOMPARE(box->text(), QStringLiteral("Show occluded detections"));
        QVERIFY2(box->width() >= box->sizeHint().width(), qPrintable(QStringLiteral("%1 < %2").arg(box->width()).arg(box->sizeHint().width())));
    }

    static void HasTheLightSourcesInOrder() {
        const LightingPanel panel;

        const auto buttons = panel.findChildren<QRadioButton*>();
        QCOMPARE(buttons.size(), 3);
        QCOMPARE(buttons.at(0)->text(), QStringLiteral("Sky"));
        QCOMPARE(buttons.at(1)->text(), QStringLiteral("Light from view point"));
        QCOMPARE(buttons.at(2)->text(), QStringLiteral("Directional light"));
        QCOMPARE(buttons.at(0)->toolTip(), QStringLiteral("Show sky effect"));
        QCOMPARE(buttons.at(1)->toolTip(), QStringLiteral("Light origin at the view point"));
        QVERIFY(buttons.at(2)->toolTip().contains(QStringLiteral("Set the position of the light source with the sliders below")));
        QVERIFY(HasLabel(panel, QStringLiteral("Lighting:")));
        QVERIFY(HasLabel(panel, QStringLiteral("Rendering:")));
    }

    static void LightSourcesAreMutuallyExclusive() {
        const LightingPanel panel;

        RadioButton(panel, QStringLiteral("Light from view point"))->setChecked(true);

        QVERIFY(!RadioButton(panel, QStringLiteral("Sky"))->isChecked());
        QCOMPARE(panel.Options().mode, visualization::LightingMode::kLightFromViewPoint);
    }

    static void EmitsOnceWhenLightSourceChanges() {
        const LightingPanel panel;
        const QSignalSpy changed(&panel, &LightingPanel::OptionsChanged);

        RadioButton(panel, QStringLiteral("Directional light"))->setChecked(true);

        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed.at(0).at(0).value<visualization::LightingOptions>().mode, visualization::LightingMode::kDirectionalLight);
    }

    static void ShowsSunSlidersOnlyForDirectionalLight() {
        const LightingPanel panel;
        auto* elevation = Slider(panel, QStringLiteral("Elevation"));
        auto* azimuth = Slider(panel, QStringLiteral("Azimuth"));
        QVERIFY(!elevation->isVisibleTo(&panel));

        RadioButton(panel, QStringLiteral("Directional light"))->setChecked(true);
        QVERIFY(elevation->isVisibleTo(&panel));
        QVERIFY(azimuth->isVisibleTo(&panel));

        RadioButton(panel, QStringLiteral("Light from view point"))->setChecked(true);
        QVERIFY(!elevation->isVisibleTo(&panel));
        QVERIFY(!azimuth->isVisibleTo(&panel));
    }

    static void SunSlidersCoverHalfACircleInDegrees() {
        const LightingPanel panel;
        auto* elevation = Slider(panel, QStringLiteral("Elevation"));
        const QSignalSpy changed(&panel, &LightingPanel::OptionsChanged);

        QCOMPARE(elevation->minimum(), 0);
        QCOMPARE(elevation->maximum(), 180);
        QCOMPARE(Slider(panel, QStringLiteral("Azimuth"))->maximum(), 180);
        elevation->setValue(30);

        QCOMPARE(changed.count(), 1);
        QCOMPARE(panel.Options().sun_elevation_degrees, 30.0F);
        QVERIFY(HasLabel(panel, QStringLiteral("30°")));
    }

    static void MapsRenderingToSceneColoring() {
        const LightingPanel panel;
        auto* rendering = panel.findChild<QComboBox*>();
        QCOMPARE(rendering->itemText(0), QStringLiteral("Default"));
        QCOMPARE(rendering->itemText(1), QStringLiteral("Ambient"));

        rendering->setCurrentIndex(1);

        QCOMPARE(panel.Options().scene_coloring, visualization::SceneColoring::kAmbient);
    }

    static void OffersTheIdColoringsWithTheTooltipAsBefore() {
        const LightingPanel panel;
        auto* rendering = panel.findChild<QComboBox*>();

        QCOMPARE(rendering->toolTip(), QStringLiteral("Color all objects in the scene based on mesh attributes"));
        QCOMPARE(rendering->count(), 5);
        QCOMPARE(rendering->itemText(2), QStringLiteral("Primitive ID"));
        QCOMPARE(rendering->itemText(3), QStringLiteral("Geometry ID"));
        QCOMPARE(rendering->itemText(4), QStringLiteral("Material ID"));
        QVERIFY(!panel.OpenMaterialColoringsAvailable());
        rendering->setCurrentIndex(3);
        QCOMPARE(panel.Options().scene_coloring, visualization::SceneColoring::kGeometryId);
    }

    static void OffersTheOpenMaterialColoringsWhileATraceIsLoaded() {
        LightingPanel panel;
        auto* rendering = panel.findChild<QComboBox*>();
        const QSignalSpy changed(&panel, &LightingPanel::OptionsChanged);

        panel.SetOpenMaterialColoringsAvailable(true);
        panel.SetOpenMaterialColoringsAvailable(true);

        QCOMPARE(changed.count(), 0);
        QVERIFY(panel.OpenMaterialColoringsAvailable());
        QCOMPARE(rendering->count(), 7);
        QCOMPARE(rendering->itemText(5), QStringLiteral("OpenMATERIAL 3D existence"));
        QCOMPARE(rendering->itemText(6), QStringLiteral("OpenMATERIAL 3D ID"));
        rendering->setCurrentIndex(6);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(panel.Options().scene_coloring, visualization::SceneColoring::kOpenMaterialId);
    }

    static void RemovingTheEntriesKeepsTheOpenMaterialChoiceButRendersDefault() {
        LightingPanel panel;
        panel.SetOpenMaterialColoringsAvailable(true);
        visualization::LightingOptions options;
        options.scene_coloring = visualization::SceneColoring::kOpenMaterialExistence;
        panel.SetOptions(options);
        const QSignalSpy changed(&panel, &LightingPanel::OptionsChanged);

        panel.SetOpenMaterialColoringsAvailable(false);

        auto* rendering = panel.findChild<QComboBox*>();
        QCOMPARE(rendering->count(), 5);
        QCOMPARE(rendering->currentText(), QStringLiteral("Default"));
        QCOMPARE(panel.Options().scene_coloring, visualization::SceneColoring::kOpenMaterialExistence);
        QCOMPARE(panel.RenderedOptions().scene_coloring, visualization::SceneColoring::kDefault);
        QCOMPARE(changed.count(), 1);  // what is rendered changed
    }

    static void RemovingUnselectedOpenMaterialColoringsKeepsTheSelection() {
        LightingPanel panel;
        panel.SetOpenMaterialColoringsAvailable(true);
        visualization::LightingOptions options;
        options.scene_coloring = visualization::SceneColoring::kMaterialId;
        panel.SetOptions(options);
        const QSignalSpy changed(&panel, &LightingPanel::OptionsChanged);

        panel.SetOpenMaterialColoringsAvailable(false);

        QCOMPARE(panel.Options().scene_coloring, visualization::SceneColoring::kMaterialId);
        QCOMPARE(changed.count(), 0);
    }

    static void SavedOpenMaterialColoringSurvivesUntilTheEntriesAppear() {
        LightingPanel panel;
        visualization::LightingOptions options;
        options.scene_coloring = visualization::SceneColoring::kOpenMaterialId;
        panel.SetOptions(options);  // e.g. restored from the settings before a trace is opened
        auto* rendering = panel.findChild<QComboBox*>();
        QCOMPARE(rendering->currentText(), QStringLiteral("Default"));
        QCOMPARE(panel.RenderedOptions().scene_coloring, visualization::SceneColoring::kDefault);

        // A lighting change before a trace is opened keeps the saved coloring.
        const QSignalSpy changed(&panel, &LightingPanel::OptionsChanged);
        Slider(panel, QStringLiteral("Elevation"))->setValue(30);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed.at(0).at(0).value<visualization::LightingOptions>().scene_coloring, visualization::SceneColoring::kOpenMaterialId);

        // The entries appear with the trace and the saved coloring is selected again.
        panel.SetOpenMaterialColoringsAvailable(true);
        QCOMPARE(rendering->currentText(), QStringLiteral("OpenMATERIAL 3D ID"));
        QCOMPARE(panel.RenderedOptions().scene_coloring, visualization::SceneColoring::kOpenMaterialId);
        QCOMPARE(changed.count(), 2);
    }

    static void ChoosingAnotherColoringReplacesAHiddenChoice() {
        LightingPanel panel;
        visualization::LightingOptions options;
        options.scene_coloring = visualization::SceneColoring::kOpenMaterialId;
        panel.SetOptions(options);

        panel.findChild<QComboBox*>()->setCurrentIndex(2);
        panel.SetOpenMaterialColoringsAvailable(true);

        QCOMPARE(panel.Options().scene_coloring, visualization::SceneColoring::kPrimitiveId);
        QCOMPARE(panel.findChild<QComboBox*>()->currentText(), QStringLiteral("Primitive ID"));
    }

    static void EntriesFollowTheSceneColoringOrder() {
        LightingPanel panel;
        panel.SetOpenMaterialColoringsAvailable(true);
        auto* rendering = panel.findChild<QComboBox*>();
        for (int index = 0; index < rendering->count(); ++index) {
            rendering->setCurrentIndex(index);
            QCOMPARE(static_cast<int>(panel.Options().scene_coloring), index);
        }
    }

    static void SetOptionsDoesNotEmit() {
        LightingPanel panel;
        const QSignalSpy changed(&panel, &LightingPanel::OptionsChanged);
        visualization::LightingOptions options;
        options.mode = visualization::LightingMode::kDirectionalLight;
        options.sun_elevation_degrees = 120.0F;
        options.sun_azimuth_degrees = 60.0F;
        options.scene_coloring = visualization::SceneColoring::kAmbient;

        panel.SetOptions(options);

        QCOMPARE(changed.count(), 0);
        QVERIFY(panel.Options() == options);
        QVERIFY(Slider(panel, QStringLiteral("Elevation"))->isVisibleTo(&panel));
    }

    static void HasShowBoundingBoxesUnderRendering() {
        const LightingPanel panel;
        const auto* box = CheckBox(panel, QStringLiteral("Show bounding boxes"));

        QVERIFY(box != nullptr);
        QCOMPARE(box->toolTip(), QStringLiteral("Draw a wireframe of the bounding box around every shown moving and stationary object"));
        QVERIFY(!panel.ShowBoundingBoxes());
    }

    static void EmitsWhenShowBoundingBoxesChanges() {
        const LightingPanel panel;
        const QSignalSpy changed(&panel, &LightingPanel::ShowBoundingBoxesChanged);
        const QSignalSpy options_changed(&panel, &LightingPanel::OptionsChanged);

        CheckBox(panel, QStringLiteral("Show bounding boxes"))->setChecked(true);

        QCOMPARE(changed.count(), 1);
        QVERIFY(changed.at(0).at(0).toBool());
        QVERIFY(panel.ShowBoundingBoxes());
        QCOMPARE(options_changed.count(), 0);
    }

    static void SetShowBoundingBoxesDoesNotEmit() {
        LightingPanel panel;
        const QSignalSpy changed(&panel, &LightingPanel::ShowBoundingBoxesChanged);

        panel.SetShowBoundingBoxes(true);

        QCOMPARE(changed.count(), 0);
        QVERIFY(panel.ShowBoundingBoxes());
    }

    static void HasShowOccludedDetectionsAboveShowBoundingBoxes() {
        const LightingPanel panel;
        const auto boxes = panel.findChildren<QCheckBox*>();

        QCOMPARE(boxes.size(), 2);
        QCOMPARE(boxes.at(0)->text(), QStringLiteral("Show occluded detections"));
        QCOMPARE(boxes.at(0)->toolTip(), QStringLiteral("Render occluded detections on top so they are always visible"));
        QCOMPARE(boxes.at(1)->text(), QStringLiteral("Show bounding boxes"));
        QVERIFY(!panel.ShowOccludedDetections());
    }

    static void EmitsWhenShowOccludedDetectionsChanges() {
        LightingPanel panel;
        const QSignalSpy changed(&panel, &LightingPanel::ShowOccludedDetectionsChanged);

        panel.SetShowOccludedDetections(true);
        QCOMPARE(changed.count(), 0);
        CheckBox(panel, QStringLiteral("Show occluded detections"))->setChecked(false);

        QCOMPARE(changed.count(), 1);
        QVERIFY(!changed.at(0).at(0).toBool());
        QVERIFY(!panel.ShowOccludedDetections());
    }

    static void SetOptionsClampsAngles() {
        LightingPanel panel;
        visualization::LightingOptions options;
        options.sun_elevation_degrees = 500.0F;
        options.sun_azimuth_degrees = -20.0F;

        panel.SetOptions(options);

        QCOMPARE(panel.Options().sun_elevation_degrees, 180.0F);
        QCOMPARE(panel.Options().sun_azimuth_degrees, 0.0F);
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::LightingPanelTest)
#include "lighting_panel_test.moc"
