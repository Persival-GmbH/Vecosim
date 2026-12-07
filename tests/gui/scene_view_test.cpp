// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/scene_view.h"

#include <cmath>
#include <memory>

#include <QApplication>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QTest>
#include <QWheelEvent>

#include "scene/camera_scene.h"
#include "scene/default_camera.h"

namespace vecosim::gui {

namespace {

/// Long enough for several movement steps of 15 ms.
constexpr int kMovementWaitMilliseconds = 100;
constexpr float kTolerance = 1e-3F;

/// A frame with two moving objects; the host vehicle (id 7) stands at host_x and heads along x.
data::Frame Frame(const std::size_t index, const float host_x) {
    auto sensor_data = std::make_shared<osi3::SensorData>();
    auto* ground_truth = sensor_data->add_sensor_view()->mutable_global_ground_truth();
    ground_truth->mutable_host_vehicle_id()->set_value(7);
    auto* host = ground_truth->add_moving_object();
    host->mutable_id()->set_value(7);
    host->mutable_base()->mutable_position()->set_x(host_x);
    host->mutable_base()->mutable_dimension()->set_length(4.0);
    host->mutable_base()->mutable_dimension()->set_width(2.0);
    host->mutable_base()->mutable_dimension()->set_height(1.5);
    auto* other = ground_truth->add_moving_object();
    other->mutable_id()->set_value(3);
    other->mutable_base()->mutable_position()->set_y(20.0);
    return data::Frame {index, 0, sensor_data};
}

scene::Camera HostDefaultCamera(const float host_x) { return scene::DefaultObjectCamera(scene::TargetPose {{host_x, 0.0F, 0.0F}, glm::mat3(1.0F), {4.0F, 2.0F, 1.5F}}); }

bool IsNear(const glm::vec3& a, const glm::vec3& b) { return glm::length(a - b) < kTolerance; }

void Wheel(SceneView& view, const int angle) {
    const QPointF position(50.0, 50.0);
    QWheelEvent wheel(position, position, QPoint(), QPoint(0, angle), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&view, &wheel);
}

void Drag(SceneView& view, const Qt::MouseButton button, const Qt::KeyboardModifiers modifiers, const QPoint& delta) {
    const QPointF start(50.0, 50.0);
    QMouseEvent press(QEvent::MouseButtonPress, start, start, button, button, modifiers);
    QApplication::sendEvent(&view, &press);
    const QPointF end = start + QPointF(delta);
    QMouseEvent move(QEvent::MouseMove, end, end, Qt::NoButton, button, modifiers);
    QApplication::sendEvent(&view, &move);
}

}  // namespace

class SceneViewTest : public QObject {
    Q_OBJECT

   private slots:

    static void FirstFrameShowsTheDefaultViewBehindTheHost() {
        SceneView view(std::make_shared<report::Reporter>());
        const QSignalSpy targets(&view, &SceneView::TrackingTargetsChanged);

        view.ShowFrame(Frame(0, 10.0F), {}, true);

        QVERIFY(IsNear(view.GetCamera().Eye(), HostDefaultCamera(10.0F).Eye()));
        QVERIFY(IsNear(view.GetCamera().Center(), HostDefaultCamera(10.0F).Center()));
        QCOMPARE(targets.count(), 1);
        QCOMPARE(view.TrackingTargets().size(), std::size_t {2});
        QCOMPARE(view.TrackedObject(), std::optional<std::uint64_t>(7));
    }

    static void TrackObjectFollowsTheHost() {
        SceneView view(std::make_shared<report::Reporter>());
        view.SetCameraMode(scene::CameraMode::kTrackObject);
        view.ShowFrame(Frame(0, 10.0F), {}, true);

        view.ShowFrame(Frame(1, 30.0F), {}, false);

        QVERIFY(IsNear(view.GetCamera().Eye(), HostDefaultCamera(30.0F).Eye()));
    }

    static void ANewSceneResetsTheViewAndKeepsTheMode() {
        SceneView view(std::make_shared<report::Reporter>());
        view.SetCameraMode(scene::CameraMode::kPanAndRotate);
        view.ShowFrame(Frame(0, 10.0F), {}, true);
        Drag(view, Qt::LeftButton, Qt::NoModifier, QPoint(80, 20));
        QVERIFY(!IsNear(view.GetCamera().Eye(), HostDefaultCamera(10.0F).Eye()));

        view.ShowFrame(Frame(0, 50.0F), {}, true);

        QVERIFY(IsNear(view.GetCamera().Eye(), HostDefaultCamera(50.0F).Eye()));
    }

    static void ResetReturnsToTheDefaultView() {
        SceneView view(std::make_shared<report::Reporter>());
        view.SetCameraMode(scene::CameraMode::kFirstPerson);
        view.ShowFrame(Frame(0, 10.0F), {}, true);
        Wheel(view, 240);
        QVERIFY(!IsNear(view.GetCamera().Eye(), HostDefaultCamera(10.0F).Eye()));

        view.ResetCamera();

        QVERIFY(IsNear(view.GetCamera().Eye(), HostDefaultCamera(10.0F).Eye()));
    }

    static void PanAndRotatePansWithTheMiddleButtonAndTurnsWithTheLeftButton() {
        SceneView view(std::make_shared<report::Reporter>());
        view.SetCameraMode(scene::CameraMode::kPanAndRotate);
        view.ShowFrame(Frame(0, 10.0F), {}, true);
        const scene::Camera before = view.GetCamera();

        Drag(view, Qt::LeftButton, Qt::NoModifier, QPoint(40, 0));
        QVERIFY(IsNear(view.GetCamera().Center(), before.Center()));
        QVERIFY(!IsNear(view.GetCamera().Eye(), before.Eye()));

        Drag(view, Qt::MiddleButton, Qt::NoModifier, QPoint(40, 0));
        QVERIFY(!IsNear(view.GetCamera().Center(), before.Center()));
    }

    static void WheelZoomsIn() {
        SceneView view(std::make_shared<report::Reporter>());
        view.SetCameraMode(scene::CameraMode::kPanAndRotate);
        view.ShowFrame(Frame(0, 10.0F), {}, true);
        const float distance = view.GetCamera().Distance();

        Wheel(view, 120);

        QVERIFY(std::abs(view.GetCamera().Distance() - (distance * 0.85F)) < kTolerance);
    }

    static void MovesWhileAMovementKeyIsHeldInFirstPerson() {
        SceneView view(std::make_shared<report::Reporter>());
        view.SetCameraMode(scene::CameraMode::kFirstPerson);
        view.SetCameraSpeed(scene::kMinimumCameraSpeed);
        view.ShowFrame(Frame(0, 10.0F), {}, true);
        const glm::vec3 start = view.GetCamera().Eye();

        QTest::keyPress(&view, Qt::Key_W);
        QTRY_VERIFY_WITH_TIMEOUT(!IsNear(view.GetCamera().Eye(), start), kMovementWaitMilliseconds * 10);
        QVERIFY(glm::dot(view.GetCamera().Eye() - start, view.GetCamera().Front()) > 0.0F);
        QTest::keyRelease(&view, Qt::Key_W);
        const glm::vec3 stopped = view.GetCamera().Eye();
        QTest::qWait(kMovementWaitMilliseconds);

        QVERIFY(IsNear(view.GetCamera().Eye(), stopped));
    }

    static void StopsMovingWhenTheFocusIsLost() {
        SceneView view(std::make_shared<report::Reporter>());
        view.SetCameraMode(scene::CameraMode::kFirstPerson);
        view.ShowFrame(Frame(0, 10.0F), {}, true);
        QTest::keyPress(&view, Qt::Key_D);

        QFocusEvent focus_out(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
        QApplication::sendEvent(&view, &focus_out);
        const glm::vec3 stopped = view.GetCamera().Eye();
        QTest::qWait(kMovementWaitMilliseconds);

        QVERIFY(IsNear(view.GetCamera().Eye(), stopped));
    }

    static void IgnoresAutoRepeatedReleases() {
        SceneView view(std::make_shared<report::Reporter>());
        view.SetCameraMode(scene::CameraMode::kFirstPerson);
        view.SetCameraSpeed(scene::kMinimumCameraSpeed);
        view.ShowFrame(Frame(0, 10.0F), {}, true);
        QTest::keyPress(&view, Qt::Key_W);

        // A held key repeats as release and press pairs marked as auto-repeated; it keeps moving.
        QKeyEvent repeated_release(QEvent::KeyRelease, Qt::Key_W, Qt::NoModifier, QString(), true);
        QApplication::sendEvent(&view, &repeated_release);
        const glm::vec3 after_repeat = view.GetCamera().Eye();
        QTRY_VERIFY_WITH_TIMEOUT(!IsNear(view.GetCamera().Eye(), after_repeat), kMovementWaitMilliseconds * 10);
        QTest::keyRelease(&view, Qt::Key_W);
    }

    static void SwitchingModesStopsAndResumesTheMovement() {
        SceneView view(std::make_shared<report::Reporter>());
        view.SetCameraMode(scene::CameraMode::kFirstPerson);
        view.SetCameraSpeed(scene::kMinimumCameraSpeed);
        view.ShowFrame(Frame(0, 10.0F), {}, true);
        QTest::keyPress(&view, Qt::Key_W);

        view.SetCameraMode(scene::CameraMode::kPanAndRotate);
        const glm::vec3 stopped = view.GetCamera().Eye();
        QTest::qWait(kMovementWaitMilliseconds);
        QVERIFY(IsNear(view.GetCamera().Eye(), stopped));

        view.SetCameraMode(scene::CameraMode::kFirstPerson);
        QTRY_VERIFY_WITH_TIMEOUT(!IsNear(view.GetCamera().Eye(), stopped), kMovementWaitMilliseconds * 10);
        QTest::keyRelease(&view, Qt::Key_W);
    }

    static void KeysDoNotMoveOtherModes() {
        SceneView view(std::make_shared<report::Reporter>());
        view.SetCameraMode(scene::CameraMode::kTrackObject);
        view.ShowFrame(Frame(0, 10.0F), {}, true);
        const glm::vec3 start = view.GetCamera().Eye();

        QTest::keyPress(&view, Qt::Key_W);
        QTest::qWait(kMovementWaitMilliseconds);
        QTest::keyRelease(&view, Qt::Key_W);

        QVERIFY(IsNear(view.GetCamera().Eye(), start));
    }

    static void ChoosingAnObjectReportsTheChange() {
        SceneView view(std::make_shared<report::Reporter>());
        view.ShowFrame(Frame(0, 10.0F), {}, true);
        const QSignalSpy targets(&view, &SceneView::TrackingTargetsChanged);

        view.SetTrackedObject(3);

        QCOMPARE(targets.count(), 1);
        QCOMPARE(view.TrackedObject(), std::optional<std::uint64_t>(3));
        QVERIFY(IsNear(view.GetCamera().Center(), {0.0F, 20.0F, 0.0F}));
    }

    static void KeepsTheTraceFileLoadingState() {
        SceneView view(std::make_shared<report::Reporter>());
        QVERIFY(!view.IsTraceFileLoading());
        QVERIFY(!view.IsLoadingIndicatorShown());

        view.SetTraceFileLoading(true);
        QVERIFY(view.IsTraceFileLoading());

        view.SetTraceFileLoading(false);
        QVERIFY(!view.IsTraceFileLoading());
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::SceneViewTest)
#include "scene_view_test.moc"
