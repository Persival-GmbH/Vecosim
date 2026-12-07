// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/settings_store.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <string>

#include <QSettings>
#include <QUrl>

namespace vecosim::gui {

namespace {

// The camera mode for OSI traces and TCP streams; asset inspection will get its own key.
const QString kCameraMode = QStringLiteral("camera/osi_mode");
const QString kCameraSpeed = QStringLiteral("camera/moving_speed");
const QString kLightingMode = QStringLiteral("lighting/mode");
const QString kSunElevation = QStringLiteral("lighting/elevation");
const QString kSunAzimuth = QStringLiteral("lighting/azimuth");
const QString kSceneColoring = QStringLiteral("lighting/scene_coloring");
const QString kLightColor = QStringLiteral("visualization/light_color");
const QString kLightIntensity = QStringLiteral("visualization/light_intensity");
const QString kBackgroundColor = QStringLiteral("visualization/background_color");
const QString kSky = QStringLiteral("visualization/sky");
const QString kAntiAliasingSamples = QStringLiteral("visualization/anti_aliasing_samples");
const QString kShadows = QStringLiteral("visualization/shadows");
const QString kStationaryEnvironment = QStringLiteral("visualizing_elements/stationary_environment");
const QString kLanes = QStringLiteral("visualizing_elements/lanes");
const QString kLaneBoundaries = QStringLiteral("visualizing_elements/lane_boundaries");
const QString kStationaryObjects = QStringLiteral("visualizing_elements/stationary_objects");
const QString kMovingObjects = QStringLiteral("visualizing_elements/moving_objects");
const QString kCoordinateSystems = QStringLiteral("visualizing_elements/coordinate_systems");
const QString kShortInformation = QStringLiteral("visualizing_elements/short_information");
const QString kEnvironmentalEffects = QStringLiteral("visualizing_elements/environmental_effects");
const QString kBoundingBoxes = QStringLiteral("lighting/show_bounding_boxes");
const QString kShowOccludedDetections = QStringLiteral("lighting/show_occluded_detections");
const QString kInvalidAssetFiles = QStringLiteral("warnings/invalid_asset_files");
const QString kInvalidMaterialMappingFiles = QStringLiteral("warnings/invalid_material_mapping_files");
const QString kInvalidMaterialFiles = QStringLiteral("warnings/invalid_material_files");
const QString kMissingOpenMaterial = QStringLiteral("warnings/missing_open_material");
const QString kTcpHost = QStringLiteral("tcp_connection/host");
const QString kTcpPort = QStringLiteral("tcp_connection/port");
const QString kTcpMessageType = QStringLiteral("tcp_connection/message_type");
const QString kTcpPattern = QStringLiteral("tcp_connection/pattern");
const QString kLivePacing = QStringLiteral("live_run/pacing");
const QString kRecentFmus = QStringLiteral("orchestration/recent_fmus");
const QString kRecentSystems = QStringLiteral("orchestration/recent_systems");
// The pacing is stored by name, as on the engine's command line.
const QString kRealTimePacing = QStringLiteral("realtime");
const QString kUnlimitedPacing = QStringLiteral("unlimited");

constexpr float kMaximumAngleDegrees = 180.0F;
constexpr int kMaximumSamples = 64;

// Reads an enumeration stored as its index; values outside [0, last] give the fallback.
template <typename Enum>
Enum ReadEnum(const QSettings& settings, const QString& key, const Enum fallback, const Enum last) {
    bool ok = false;
    const int value = settings.value(key).toInt(&ok);
    return ok && value >= 0 && value <= static_cast<int>(last) ? static_cast<Enum>(value) : fallback;
}

float ReadFloat(const QSettings& settings, const QString& key, const float fallback, const float minimum, const float maximum) {
    bool ok = false;
    const float value = settings.value(key).toFloat(&ok);
    return ok && std::isfinite(value) ? std::clamp(value, minimum, maximum) : fallback;
}

glm::vec3 ReadColor(const QSettings& settings, const QString& key, const glm::vec3& fallback) {
    const QColor color(settings.value(key).toString());
    return color.isValid() ? FromQColor(color) : fallback;
}

// Booleans are stored as true/false; anything else gives the fallback.
bool ReadBool(const QSettings& settings, const QString& key, const bool fallback) {
    const QVariant value = settings.value(key);
    if (!value.isValid()) {
        return fallback;
    }
    const QString text = value.toString().toLower();
    if (text == QStringLiteral("true") || text == QStringLiteral("1")) {
        return true;
    }
    if (text == QStringLiteral("false") || text == QStringLiteral("0")) {
        return false;
    }
    return fallback;
}

// 0 (off) or a power of two from 2 to kMaximumSamples; the renderer lowers it to what the GPU supports.
int ReadSamples(const QSettings& settings, const QString& key, const int fallback) {
    bool ok = false;
    const int value = settings.value(key).toInt(&ok);
    const bool power_of_two = value >= 2 && value <= kMaximumSamples && (value & (value - 1)) == 0;
    return ok && (value == 0 || power_of_two) ? value : fallback;
}

using visualization::PointChannel;
using visualization::PointCloudKind;
using visualization::PointShape;

QString KindKey(const PointCloudKind kind) {
    switch (kind) {
        case PointCloudKind::kRadarDetection:
            return QStringLiteral("radar_detection");
        case PointCloudKind::kLidarReflection:
            return QStringLiteral("lidar_reflection");
        case PointCloudKind::kRadarReflection:
            return QStringLiteral("radar_reflection");
        case PointCloudKind::kLidarDetection:
        default:
            return QStringLiteral("lidar_detection");
    }
}

// Channels and shapes are stored by name, so that the stored values survive reordered or added entries.
QString ChannelKey(const PointChannel channel) {
    switch (channel) {
        case PointChannel::kSensorId:
            return QStringLiteral("sensor_id");
        case PointChannel::kIntensity:
            return QStringLiteral("intensity");
        case PointChannel::kReflectivity:
            return QStringLiteral("reflectivity");
        case PointChannel::kObjectId:
            return QStringLiteral("object_id");
        case PointChannel::kRadialVelocity:
            return QStringLiteral("radial_velocity");
        case PointChannel::kRcs:
            return QStringLiteral("rcs");
        case PointChannel::kSignalStrength:
            return QStringLiteral("signal_strength");
        case PointChannel::kTimeOfFlight:
            return QStringLiteral("time_of_flight");
        case PointChannel::kDopplerShift:
        default:
            return QStringLiteral("doppler_shift");
    }
}

QString ShapeKey(const PointShape shape) { return QString::fromStdString(visualization::ShapeName(shape)).toLower(); }

// The group of a point cloud's settings, e.g. "sensors/lidar_detection_3/" for traces and TCP connections, and
// "sensors/<producer>/lidar_detection_3/" for a live stream; the producer is percent-encoded, so that a '/' in it does
// not open another group.
QString PointCloudGroup(const visualization::PointCloudId& id) {
    const QString sensor = QStringLiteral("%1_%2/").arg(KindKey(id.kind)).arg(id.sensor_id);
    if (id.stream.empty()) {
        return QStringLiteral("sensors/") + sensor;
    }
    return QStringLiteral("sensors/%1/").arg(QString::fromLatin1(QUrl::toPercentEncoding(QString::fromStdString(id.stream)))) + sensor;
}

QString DetectedObjectGroup(const visualization::DetectedObjectKind kind) {
    return kind == visualization::DetectedObjectKind::kMoving ? QStringLiteral("detected_objects/moving/") : QStringLiteral("detected_objects/stationary/");
}

std::optional<double> ReadOptionalDouble(const QSettings& settings, const QString& key) {
    if (!settings.contains(key)) {
        return std::nullopt;
    }
    bool ok = false;
    const double value = settings.value(key).toDouble(&ok);
    return ok && std::isfinite(value) ? std::optional<double>(value) : std::nullopt;
}

void WriteOptionalDouble(QSettings& settings, const QString& key, const std::optional<double>& value) {
    if (value) {
        settings.setValue(key, *value);
    } else {
        settings.remove(key);
    }
}

}  // namespace

scene::CameraSettings LoadCameraSettings(const QSettings& settings) {
    const scene::CameraSettings defaults;
    scene::CameraSettings camera;
    camera.mode = ReadEnum(settings, kCameraMode, defaults.mode, scene::kLastCameraMode);
    camera.speed = ReadFloat(settings, kCameraSpeed, defaults.speed, scene::kMinimumCameraSpeed, scene::kMaximumCameraSpeed);
    return camera;
}

void SaveCameraSettings(QSettings& settings, const scene::CameraSettings& camera) {
    settings.setValue(kCameraMode, static_cast<int>(camera.mode));
    settings.setValue(kCameraSpeed, camera.speed);
}

visualization::LightingOptions LoadLightingOptions(const QSettings& settings) {
    const visualization::LightingOptions defaults;
    visualization::LightingOptions options;
    options.mode = ReadEnum(settings, kLightingMode, defaults.mode, visualization::LightingMode::kDirectionalLight);
    options.sun_elevation_degrees = ReadFloat(settings, kSunElevation, defaults.sun_elevation_degrees, 0.0F, kMaximumAngleDegrees);
    options.sun_azimuth_degrees = ReadFloat(settings, kSunAzimuth, defaults.sun_azimuth_degrees, 0.0F, kMaximumAngleDegrees);
    options.scene_coloring = ReadEnum(settings, kSceneColoring, defaults.scene_coloring, visualization::SceneColoring::kOpenMaterialId);
    return options;
}

void SaveLightingOptions(QSettings& settings, const visualization::LightingOptions& options) {
    settings.setValue(kLightingMode, static_cast<int>(options.mode));
    settings.setValue(kSunElevation, options.sun_elevation_degrees);
    settings.setValue(kSunAzimuth, options.sun_azimuth_degrees);
    settings.setValue(kSceneColoring, static_cast<int>(options.scene_coloring));
}

visualization::RenderOptions LoadRenderOptions(const QSettings& settings) {
    using visualization::RenderOptions;
    const RenderOptions defaults;
    RenderOptions options;
    options.light_color = ReadColor(settings, kLightColor, defaults.light_color);
    options.light_intensity = ReadFloat(settings, kLightIntensity, defaults.light_intensity, RenderOptions::kMinimumLightIntensity, RenderOptions::kMaximumLightIntensity);
    options.background_color = ReadColor(settings, kBackgroundColor, defaults.background_color);
    options.sky = ReadEnum(settings, kSky, defaults.sky, visualization::Sky::kFullyClouded);
    options.anti_aliasing_samples = ReadSamples(settings, kAntiAliasingSamples, defaults.anti_aliasing_samples);
    options.shadows = ReadEnum(settings, kShadows, defaults.shadows, visualization::ShadowQuality::kUltra);
    return options;
}

void SaveRenderOptions(QSettings& settings, const visualization::RenderOptions& options) {
    settings.setValue(kLightColor, ToQColor(options.light_color).name());
    settings.setValue(kLightIntensity, options.light_intensity);
    settings.setValue(kBackgroundColor, ToQColor(options.background_color).name());
    settings.setValue(kSky, static_cast<int>(options.sky));
    settings.setValue(kAntiAliasingSamples, options.anti_aliasing_samples);
    settings.setValue(kShadows, static_cast<int>(options.shadows));
}

visualization::SceneVisibility LoadSceneVisibility(const QSettings& settings) {
    const visualization::SceneVisibility defaults;
    visualization::SceneVisibility visibility;
    visibility.stationary_environment = ReadBool(settings, kStationaryEnvironment, defaults.stationary_environment);
    visibility.lanes = ReadBool(settings, kLanes, defaults.lanes);
    visibility.lane_boundaries = ReadBool(settings, kLaneBoundaries, defaults.lane_boundaries);
    visibility.stationary_objects = ReadBool(settings, kStationaryObjects, defaults.stationary_objects);
    visibility.moving_objects = ReadBool(settings, kMovingObjects, defaults.moving_objects);
    visibility.coordinate_systems = ReadBool(settings, kCoordinateSystems, defaults.coordinate_systems);
    visibility.short_information = ReadBool(settings, kShortInformation, defaults.short_information);
    visibility.environmental_effects = ReadBool(settings, kEnvironmentalEffects, defaults.environmental_effects);
    visibility.bounding_boxes = ReadBool(settings, kBoundingBoxes, defaults.bounding_boxes);
    return visibility;
}

void SaveSceneVisibility(QSettings& settings, const visualization::SceneVisibility& visibility) {
    settings.setValue(kStationaryEnvironment, visibility.stationary_environment);
    settings.setValue(kLanes, visibility.lanes);
    settings.setValue(kLaneBoundaries, visibility.lane_boundaries);
    settings.setValue(kStationaryObjects, visibility.stationary_objects);
    settings.setValue(kMovingObjects, visibility.moving_objects);
    settings.setValue(kCoordinateSystems, visibility.coordinate_systems);
    settings.setValue(kShortInformation, visibility.short_information);
    settings.setValue(kEnvironmentalEffects, visibility.environmental_effects);
    settings.setValue(kBoundingBoxes, visibility.bounding_boxes);
}

visualization::WarningOptions LoadWarningOptions(const QSettings& settings) {
    const visualization::WarningOptions defaults;
    visualization::WarningOptions options;
    options.invalid_asset_files = ReadBool(settings, kInvalidAssetFiles, defaults.invalid_asset_files);
    options.invalid_material_mapping_files = ReadBool(settings, kInvalidMaterialMappingFiles, defaults.invalid_material_mapping_files);
    options.invalid_material_files = ReadBool(settings, kInvalidMaterialFiles, defaults.invalid_material_files);
    options.missing_open_material = ReadBool(settings, kMissingOpenMaterial, defaults.missing_open_material);
    return options;
}

void SaveWarningOptions(QSettings& settings, const visualization::WarningOptions& options) {
    settings.setValue(kInvalidAssetFiles, options.invalid_asset_files);
    settings.setValue(kInvalidMaterialMappingFiles, options.invalid_material_mapping_files);
    settings.setValue(kInvalidMaterialFiles, options.invalid_material_files);
    settings.setValue(kMissingOpenMaterial, options.missing_open_material);
}

net::TcpConnectionSettings LoadTcpConnectionSettings(const QSettings& settings) {
    net::TcpConnectionSettings tcp;
    const std::string host = settings.value(kTcpHost).toString().toStdString();
    if (net::IsValidHost(host)) {
        tcp.host = host;
    }
    if (const auto port = net::ParsePort(settings.value(kTcpPort).toString().toStdString())) {
        tcp.port = *port;
    }
    tcp.type = ReadEnum(settings, kTcpMessageType, tcp.type, osi::OsiMessageType::kSensorData);
    tcp.pattern = ReadEnum(settings, kTcpPattern, tcp.pattern, net::MessagePattern::kClientServer);
    return tcp;
}

void SaveTcpConnectionSettings(QSettings& settings, const net::TcpConnectionSettings& tcp) {
    settings.setValue(kTcpHost, QString::fromStdString(tcp.host));
    settings.setValue(kTcpPort, tcp.port);
    settings.setValue(kTcpMessageType, static_cast<int>(tcp.type));
    settings.setValue(kTcpPattern, static_cast<int>(tcp.pattern));
}

bool LoadShowOccludedDetections(const QSettings& settings) { return ReadBool(settings, kShowOccludedDetections, false); }

void SaveShowOccludedDetections(QSettings& settings, const bool show) { settings.setValue(kShowOccludedDetections, show); }

std::optional<cosim::PacingMode> LoadPacingChoice(const QSettings& settings) {
    const QString pacing = settings.value(kLivePacing).toString();
    if (pacing == kRealTimePacing) {
        return cosim::PacingMode::kRealTimeLimited;
    }
    if (pacing == kUnlimitedPacing) {
        return cosim::PacingMode::kUnlimited;
    }
    return std::nullopt;
}

void SavePacingChoice(QSettings& settings, const cosim::PacingMode pacing) {
    settings.setValue(kLivePacing, pacing == cosim::PacingMode::kUnlimited ? kUnlimitedPacing : kRealTimePacing);
}

QStringList LoadRecentFmus(const QSettings& settings) { return settings.value(kRecentFmus).toStringList().mid(0, kMaxRecentFmus); }

void SaveRecentFmus(QSettings& settings, const QStringList& fmus) { settings.setValue(kRecentFmus, fmus.mid(0, kMaxRecentFmus)); }

QStringList WithRecentFmu(const QStringList& fmus, const QString& fmu) {
    QStringList recent = fmus;
    recent.removeAll(fmu);
    recent.prepend(fmu);
    return recent.mid(0, kMaxRecentFmus);
}

QStringList LoadRecentSystems(const QSettings& settings) { return settings.value(kRecentSystems).toStringList().mid(0, kMaxRecentSystems); }

void SaveRecentSystems(QSettings& settings, const QStringList& systems) { settings.setValue(kRecentSystems, systems.mid(0, kMaxRecentSystems)); }

QStringList WithRecentSystem(const QStringList& systems, const QString& system) {
    QStringList recent = systems;
    recent.removeAll(system);
    recent.prepend(system);
    return recent.mid(0, kMaxRecentSystems);
}

visualization::PointCloudStyle LoadPointCloudStyle(const QSettings& settings, const visualization::PointCloudId& id) {
    const QString group = PointCloudGroup(id);
    visualization::PointCloudStyle style = visualization::DefaultStyle(id.kind);
    style.visible = ReadBool(settings, group + QStringLiteral("visible"), style.visible);
    const QString channel = settings.value(group + QStringLiteral("channel")).toString();
    for (const PointChannel candidate : visualization::ChannelsOf(id.kind)) {
        if (ChannelKey(candidate) == channel) {
            style.channel = candidate;
        }
        const visualization::RangeSetting range {ReadOptionalDouble(settings, group + ChannelKey(candidate) + QStringLiteral("/minimum")),
                                                 ReadOptionalDouble(settings, group + ChannelKey(candidate) + QStringLiteral("/maximum"))};
        if (range != visualization::RangeSetting {}) {
            style.ranges[candidate] = range;
        }
    }
    style.color = ReadColor(settings, group + QStringLiteral("color"), style.color);
    style.size_pixels = ReadFloat(settings, group + QStringLiteral("size"), style.size_pixels, visualization::kMinimumPointSize, visualization::kMaximumPointSize);
    const QString shape = settings.value(group + QStringLiteral("shape")).toString();
    for (int candidate = 0; candidate <= static_cast<int>(visualization::kLastPointShape); ++candidate) {
        if (ShapeKey(static_cast<PointShape>(candidate)) == shape) {
            style.shape = static_cast<PointShape>(candidate);
        }
    }
    return style;
}

void SavePointCloudStyle(QSettings& settings, const visualization::PointCloudId& id, const visualization::PointCloudStyle& style) {
    const QString group = PointCloudGroup(id);
    settings.setValue(group + QStringLiteral("visible"), style.visible);
    settings.setValue(group + QStringLiteral("channel"), ChannelKey(style.channel));
    for (const PointChannel channel : visualization::ChannelsOf(id.kind)) {
        const visualization::RangeSetting range = style.RangeOf(channel);
        WriteOptionalDouble(settings, group + ChannelKey(channel) + QStringLiteral("/minimum"), range.minimum);
        WriteOptionalDouble(settings, group + ChannelKey(channel) + QStringLiteral("/maximum"), range.maximum);
    }
    settings.setValue(group + QStringLiteral("color"), ToQColor(style.color).name());
    settings.setValue(group + QStringLiteral("size"), style.size_pixels);
    settings.setValue(group + QStringLiteral("shape"), ShapeKey(style.shape));
}

visualization::DetectedObjectOptions LoadDetectedObjectOptions(const QSettings& settings) {
    visualization::DetectedObjectOptions options;
    for (const auto kind : {visualization::DetectedObjectKind::kMoving, visualization::DetectedObjectKind::kStationary}) {
        const QString group = DetectedObjectGroup(kind);
        visualization::DetectedObjectStyle& style = options.Of(kind);
        style.visible = ReadBool(settings, group + QStringLiteral("show"), style.visible);
        style.color = ReadColor(settings, group + QStringLiteral("color"), style.color);
    }
    return options;
}

void SaveDetectedObjectOptions(QSettings& settings, const visualization::DetectedObjectOptions& options) {
    for (const auto kind : {visualization::DetectedObjectKind::kMoving, visualization::DetectedObjectKind::kStationary}) {
        const QString group = DetectedObjectGroup(kind);
        settings.setValue(group + QStringLiteral("show"), options.Of(kind).visible);
        settings.setValue(group + QStringLiteral("color"), ToQColor(options.Of(kind).color).name());
    }
}

QColor ToQColor(const glm::vec3& color) {
    const glm::vec3 clamped = glm::clamp(color, glm::vec3(0.0F), glm::vec3(1.0F));
    return QColor::fromRgbF(clamped.r, clamped.g, clamped.b);
}

glm::vec3 FromQColor(const QColor& color) { return {color.redF(), color.greenF(), color.blueF()}; }

}  // namespace vecosim::gui
