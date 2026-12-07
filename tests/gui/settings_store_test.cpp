// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/settings_store.h"

#include <optional>

#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

namespace vecosim::gui {

namespace {

// Settings in a temporary INI file, so the user's settings stay untouched.
class TemporarySettings {
   public:
    TemporarySettings() : settings_(directory_.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat) {}

    QSettings& Get() { return settings_; }

   private:
    QTemporaryDir directory_;
    QSettings settings_;
};

}  // namespace

class SettingsStoreTest : public QObject {
    Q_OBJECT

   private slots:

    static void EmptySettingsGiveDefaults() {
        TemporarySettings settings;

        QVERIFY(LoadLightingOptions(settings.Get()) == visualization::LightingOptions {});
        QVERIFY(LoadRenderOptions(settings.Get()) == visualization::RenderOptions {});
        QVERIFY(LoadSceneVisibility(settings.Get()) == visualization::SceneVisibility {});
        QVERIFY(LoadWarningOptions(settings.Get()) == visualization::WarningOptions {});
    }

    static void EmptySettingsGiveTheDefaultCamera() {
        TemporarySettings settings;

        const scene::CameraSettings camera = LoadCameraSettings(settings.Get());

        QCOMPARE(camera.mode, scene::CameraMode::kTrackObject);
        QCOMPARE(camera.speed, scene::kMaximumCameraSpeed);
    }

    static void CameraSettingsRoundTrip() {
        TemporarySettings settings;
        scene::CameraSettings camera;
        camera.mode = scene::CameraMode::kFirstPerson;
        camera.speed = 0.35F;

        SaveCameraSettings(settings.Get(), camera);

        const scene::CameraSettings loaded = LoadCameraSettings(settings.Get());
        QCOMPARE(loaded.mode, scene::CameraMode::kFirstPerson);
        QCOMPARE(loaded.speed, 0.35F);
    }

    static void InvalidCameraSettingsGetDefaultsOrAreClamped() {
        TemporarySettings settings;
        settings.Get().setValue(QStringLiteral("camera/osi_mode"), 7);
        settings.Get().setValue(QStringLiteral("camera/moving_speed"), 5.0);

        scene::CameraSettings camera = LoadCameraSettings(settings.Get());
        QCOMPARE(camera.mode, scene::CameraMode::kTrackObject);
        QCOMPARE(camera.speed, scene::kMaximumCameraSpeed);

        settings.Get().setValue(QStringLiteral("camera/osi_mode"), QStringLiteral("orbit"));
        settings.Get().setValue(QStringLiteral("camera/moving_speed"), 0.0);
        camera = LoadCameraSettings(settings.Get());
        QCOMPARE(camera.mode, scene::CameraMode::kTrackObject);
        QCOMPARE(camera.speed, scene::kMinimumCameraSpeed);
    }

    static void WarningOptionsRoundTrip() {
        TemporarySettings settings;
        visualization::WarningOptions options;
        options.invalid_asset_files = false;
        options.invalid_material_mapping_files = true;
        options.invalid_material_files = false;
        options.missing_open_material = false;

        SaveWarningOptions(settings.Get(), options);

        QVERIFY(LoadWarningOptions(settings.Get()) == options);
    }

    static void InvalidWarningOptionsAreOn() {
        TemporarySettings settings;
        settings.Get().setValue(QStringLiteral("warnings/invalid_material_files"), QStringLiteral("perhaps"));

        QVERIFY(LoadWarningOptions(settings.Get()).invalid_material_files);
    }

    static void EveryColoringRoundTrips() {
        TemporarySettings settings;
        for (const auto coloring : {visualization::SceneColoring::kPrimitiveId, visualization::SceneColoring::kGeometryId, visualization::SceneColoring::kMaterialId,
                                    visualization::SceneColoring::kOpenMaterialExistence, visualization::SceneColoring::kOpenMaterialId}) {
            visualization::LightingOptions options;
            options.scene_coloring = coloring;
            SaveLightingOptions(settings.Get(), options);
            QVERIFY(LoadLightingOptions(settings.Get()) == options);
        }
        settings.Get().setValue(QStringLiteral("lighting/scene_coloring"), 7);
        QCOMPARE(LoadLightingOptions(settings.Get()).scene_coloring, visualization::SceneColoring::kDefault);
    }

    static void SceneVisibilityRoundTrip() {
        TemporarySettings settings;
        visualization::SceneVisibility visibility;
        visibility.stationary_environment = false;
        visibility.lanes = true;
        visibility.lane_boundaries = true;
        visibility.stationary_objects = false;
        visibility.moving_objects = false;
        visibility.coordinate_systems = false;
        visibility.short_information = true;
        visibility.bounding_boxes = true;
        visibility.environmental_effects = false;

        SaveSceneVisibility(settings.Get(), visibility);

        QVERIFY(LoadSceneVisibility(settings.Get()) == visibility);
    }

    static void InvalidSceneVisibilityGivesDefaults() {
        TemporarySettings settings;
        settings.Get().setValue(QStringLiteral("visualizing_elements/coordinate_systems"), QStringLiteral("maybe"));
        settings.Get().setValue(QStringLiteral("visualizing_elements/lanes"), 7);

        QVERIFY(LoadSceneVisibility(settings.Get()) == visualization::SceneVisibility {});
    }

    static void LightingOptionsRoundTrip() {
        TemporarySettings settings;
        visualization::LightingOptions options;
        options.mode = visualization::LightingMode::kDirectionalLight;
        options.sun_elevation_degrees = 120.0F;
        options.sun_azimuth_degrees = 33.0F;
        options.scene_coloring = visualization::SceneColoring::kAmbient;

        SaveLightingOptions(settings.Get(), options);

        QVERIFY(LoadLightingOptions(settings.Get()) == options);
    }

    static void RenderOptionsRoundTrip() {
        TemporarySettings settings;
        visualization::RenderOptions options;
        options.light_color = FromQColor(QColor(255, 128, 0));
        options.light_intensity = 42.5F;
        options.background_color = FromQColor(QColor(10, 20, 30));
        options.sky = visualization::Sky::kFullyClouded;
        options.anti_aliasing_samples = 0;
        options.shadows = visualization::ShadowQuality::kUltra;

        SaveRenderOptions(settings.Get(), options);

        QVERIFY(LoadRenderOptions(settings.Get()) == options);
    }

    static void InvalidValuesGiveDefaults() {
        TemporarySettings settings;
        settings.Get().setValue(QStringLiteral("lighting/mode"), 7);
        settings.Get().setValue(QStringLiteral("lighting/scene_coloring"), QStringLiteral("bright"));
        settings.Get().setValue(QStringLiteral("visualization/light_color"), QStringLiteral("not a color"));
        settings.Get().setValue(QStringLiteral("visualization/sky"), -1);
        settings.Get().setValue(QStringLiteral("visualization/anti_aliasing_samples"), 6);
        settings.Get().setValue(QStringLiteral("visualization/shadows"), 5);
        settings.Get().setValue(QStringLiteral("visualization/light_intensity"), QStringLiteral("nan"));
        settings.Get().setValue(QStringLiteral("lighting/elevation"), QStringLiteral("inf"));

        QVERIFY(LoadLightingOptions(settings.Get()) == visualization::LightingOptions {});
        QVERIFY(LoadRenderOptions(settings.Get()) == visualization::RenderOptions {});
    }

    static void TcpConnectionSettingsRoundTrip() {
        TemporarySettings settings;
        QVERIFY(LoadTcpConnectionSettings(settings.Get()) == net::TcpConnectionSettings {});
        const net::TcpConnectionSettings tcp {"localhost", 4000, osi::OsiMessageType::kGroundTruth, net::MessagePattern::kClientServer};

        SaveTcpConnectionSettings(settings.Get(), tcp);

        QVERIFY(LoadTcpConnectionSettings(settings.Get()) == tcp);
    }

    static void InvalidTcpConnectionSettingsGiveDefaults() {
        TemporarySettings settings;
        settings.Get().setValue(QStringLiteral("tcp_connection/host"), QStringLiteral("not a host"));
        settings.Get().setValue(QStringLiteral("tcp_connection/port"), 70000);
        settings.Get().setValue(QStringLiteral("tcp_connection/message_type"), 3);
        settings.Get().setValue(QStringLiteral("tcp_connection/pattern"), QStringLiteral("cs"));

        QVERIFY(LoadTcpConnectionSettings(settings.Get()) == net::TcpConnectionSettings {});
    }

    static void OutOfRangeNumbersAreClamped() {
        TemporarySettings settings;
        settings.Get().setValue(QStringLiteral("lighting/elevation"), 400.0);
        settings.Get().setValue(QStringLiteral("lighting/azimuth"), -5.0);
        settings.Get().setValue(QStringLiteral("visualization/light_intensity"), 1000.0);

        QCOMPARE(LoadLightingOptions(settings.Get()).sun_elevation_degrees, 180.0F);
        QCOMPARE(LoadLightingOptions(settings.Get()).sun_azimuth_degrees, 0.0F);
        QCOMPARE(LoadRenderOptions(settings.Get()).light_intensity, 100.0F);
    }

    static void PointCloudStylesRoundTripPerKindAndSensor() {
        TemporarySettings settings;
        const visualization::PointCloudId lidar {visualization::PointCloudKind::kLidarDetection, 3};
        const visualization::PointCloudId radar {visualization::PointCloudKind::kRadarDetection, 3};
        visualization::PointCloudStyle style = visualization::DefaultStyle(lidar.kind);
        style.visible = false;
        style.channel = visualization::PointChannel::kRadialVelocity;
        style.color = glm::vec3(1.0F, 0.0F, 0.0F);
        style.size_pixels = 12.5F;
        style.shape = visualization::PointShape::kRose;
        style.ranges[visualization::PointChannel::kRadialVelocity] = visualization::RangeSetting {-5.0, std::nullopt};
        style.ranges[visualization::PointChannel::kIntensity] = visualization::RangeSetting {std::nullopt, 80.0};

        SavePointCloudStyle(settings.Get(), lidar, style);

        QVERIFY(LoadPointCloudStyle(settings.Get(), lidar) == style);
        // Another kind with the same sensor ID has its own settings.
        QVERIFY(LoadPointCloudStyle(settings.Get(), radar) == visualization::DefaultStyle(radar.kind));
        QVERIFY(settings.Get().contains(QStringLiteral("sensors/lidar_detection_3/channel")));
    }

    static void PointCloudStylesOfLiveStreamsAreKeptPerProducer() {
        TemporarySettings settings;
        const visualization::PointCloudId trace {visualization::PointCloudKind::kLidarDetection, 0};
        const visualization::PointCloudId lidar {visualization::PointCloudKind::kLidarDetection, 0, "Lidar.OSMPSensorDataOut"};
        const visualization::PointCloudId other {visualization::PointCloudKind::kLidarDetection, 0, "a/b.out"};
        visualization::PointCloudStyle style = visualization::DefaultStyle(lidar.kind);
        style.size_pixels = 2.0F;

        SavePointCloudStyle(settings.Get(), lidar, style);

        QVERIFY(LoadPointCloudStyle(settings.Get(), lidar) == style);
        QVERIFY(LoadPointCloudStyle(settings.Get(), trace) == visualization::DefaultStyle(trace.kind));
        QVERIFY(LoadPointCloudStyle(settings.Get(), other) == visualization::DefaultStyle(other.kind));
        QVERIFY(settings.Get().contains(QStringLiteral("sensors/Lidar.OSMPSensorDataOut/lidar_detection_0/size")));
        SavePointCloudStyle(settings.Get(), other, style);
        QVERIFY(settings.Get().contains(QStringLiteral("sensors/a%2Fb.out/lidar_detection_0/size")));
    }

    static void AutoBoundsAreRemovedFromTheSettings() {
        TemporarySettings settings;
        const visualization::PointCloudId id {visualization::PointCloudKind::kLidarReflection, 1};
        visualization::PointCloudStyle style = visualization::DefaultStyle(id.kind);
        style.ranges[visualization::PointChannel::kSignalStrength] = visualization::RangeSetting {1.0, 2.0};
        SavePointCloudStyle(settings.Get(), id, style);

        style.ranges.clear();
        SavePointCloudStyle(settings.Get(), id, style);

        QVERIFY(LoadPointCloudStyle(settings.Get(), id).ranges.empty());
    }

    static void InvalidPointCloudSettingsGiveDefaults() {
        TemporarySettings settings;
        const visualization::PointCloudId id {visualization::PointCloudKind::kRadarDetection, 0};
        settings.Get().setValue(QStringLiteral("sensors/radar_detection_0/channel"), QStringLiteral("intensity"));  // not offered by radars
        settings.Get().setValue(QStringLiteral("sensors/radar_detection_0/shape"), QStringLiteral("hexagon"));
        settings.Get().setValue(QStringLiteral("sensors/radar_detection_0/size"), 1000.0);
        settings.Get().setValue(QStringLiteral("sensors/radar_detection_0/rcs/minimum"), QStringLiteral("x"));

        const visualization::PointCloudStyle style = LoadPointCloudStyle(settings.Get(), id);

        QCOMPARE(style.channel, visualization::PointChannel::kRcs);
        QCOMPARE(style.shape, visualization::PointShape::kCircle);
        QCOMPARE(style.size_pixels, visualization::kMaximumPointSize);
        QVERIFY(style.ranges.empty());
    }

    static void DetectedObjectOptionsRoundTripPerKind() {
        TemporarySettings settings;
        QVERIFY(LoadDetectedObjectOptions(settings.Get()) == visualization::DetectedObjectOptions {});
        visualization::DetectedObjectOptions options;
        options.moving.visible = false;
        options.stationary.color = glm::vec3(0.0F, 1.0F, 0.0F);

        SaveDetectedObjectOptions(settings.Get(), options);

        QVERIFY(LoadDetectedObjectOptions(settings.Get()) == options);
        QVERIFY(settings.Get().contains(QStringLiteral("detected_objects/moving/show")));
        QVERIFY(settings.Get().contains(QStringLiteral("detected_objects/stationary/color")));
    }

    static void InvalidDetectedObjectSettingsGiveDefaults() {
        TemporarySettings settings;
        settings.Get().setValue(QStringLiteral("detected_objects/moving/show"), QStringLiteral("maybe"));
        settings.Get().setValue(QStringLiteral("detected_objects/stationary/color"), QStringLiteral("not a color"));

        QVERIFY(LoadDetectedObjectOptions(settings.Get()) == visualization::DetectedObjectOptions {});
    }

    static void PacingChoiceRoundTrip() {
        TemporarySettings settings;
        QVERIFY(!LoadPacingChoice(settings.Get()).has_value());

        SavePacingChoice(settings.Get(), cosim::PacingMode::kUnlimited);
        QCOMPARE(LoadPacingChoice(settings.Get()), std::optional<cosim::PacingMode>(cosim::PacingMode::kUnlimited));
        QCOMPARE(settings.Get().value(QStringLiteral("live_run/pacing")).toString(), QStringLiteral("unlimited"));

        SavePacingChoice(settings.Get(), cosim::PacingMode::kRealTimeLimited);
        QCOMPARE(LoadPacingChoice(settings.Get()), std::optional<cosim::PacingMode>(cosim::PacingMode::kRealTimeLimited));
    }

    static void InvalidPacingChoiceGivesNoChoice() {
        TemporarySettings settings;
        settings.Get().setValue(QStringLiteral("live_run/pacing"), QStringLiteral("warp"));

        QVERIFY(!LoadPacingChoice(settings.Get()).has_value());
    }

    static void RecentSystemsRoundTripMostRecentFirstAndLimited() {
        TemporarySettings settings;
        QVERIFY(LoadRecentSystems(settings.Get()).isEmpty());
        QStringList systems;
        for (int index = 0; index < kMaxRecentSystems + 2; ++index) {
            systems = WithRecentSystem(systems, QStringLiteral("/systems/%1.ssd").arg(index));
        }
        systems = WithRecentSystem(systems, QStringLiteral("/systems/5.ssd"));

        SaveRecentSystems(settings.Get(), systems);

        const QStringList loaded = LoadRecentSystems(settings.Get());
        QCOMPARE(loaded.size(), kMaxRecentSystems);
        QCOMPARE(loaded.front(), QStringLiteral("/systems/5.ssd"));
        QCOMPARE(loaded.count(QStringLiteral("/systems/5.ssd")), 1);
        QCOMPARE(loaded.at(1), QStringLiteral("/systems/11.ssd"));
    }

    static void ShowOccludedDetectionsRoundTrip() {
        TemporarySettings settings;
        QVERIFY(!LoadShowOccludedDetections(settings.Get()));

        SaveShowOccludedDetections(settings.Get(), true);

        QVERIFY(LoadShowOccludedDetections(settings.Get()));
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::SettingsStoreTest)
#include "settings_store_test.moc"
