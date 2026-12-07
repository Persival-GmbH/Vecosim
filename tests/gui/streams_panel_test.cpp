// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/streams_panel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QSignalSpy>
#include <QTest>

namespace vecosim::gui {

namespace {

data::StreamInfo Stream(const data::StreamId id, const std::string& name, const osi::OsiMessageType type) { return data::StreamInfo {id, name, type, name, true}; }

std::vector<data::StreamInfo> TwoStreams() {
    return {Stream(1, "esmini.OSMPSensorViewOut", osi::OsiMessageType::kSensorView), Stream(2, "lidar.OSMPSensorDataOut", osi::OsiMessageType::kSensorData)};
}

}  // namespace

class StreamsPanelTest : public QObject {
    Q_OBJECT

   private slots:

    static void IsHiddenWithASingleStream() {
        StreamsPanel panel;
        QVERIFY(panel.isHidden());

        panel.SetStreams({Stream(1, "trace.osi", osi::OsiMessageType::kSensorData)}, 1);
        QVERIFY(panel.isHidden());

        panel.SetStreams(TwoStreams(), 1);
        QVERIFY(!panel.isHidden());
        QCOMPARE(panel.StreamCount(), 2);

        panel.Clear();
        QVERIFY(panel.isHidden());
        QCOMPARE(panel.StreamCount(), 0);
    }

    static void ShowsOneRowPerStreamWithTheGroundTruthChecked() {
        StreamsPanel panel;
        std::vector<data::StreamInfo> streams = TwoStreams();
        streams[1].visible = false;

        panel.SetStreams(streams, 2);

        QCOMPARE(panel.ChosenGroundTruth(), std::optional<data::StreamId>(2));
        QCOMPARE(panel.GroundTruthBox()->count(), 2);
        QVERIFY(panel.VisibilityBox(1)->isChecked());
        QVERIFY(!panel.VisibilityBox(2)->isChecked());
        QCOMPARE(panel.AgeLabel(1)->text(), QStringLiteral("no data yet"));
        QVERIFY(panel.VisibilityBox(3) == nullptr);
    }

    static void TheControlsDriveTheModel() {
        StreamsPanel panel;
        panel.SetStreams(TwoStreams(), 1);
        const QSignalSpy chosen(&panel, &StreamsPanel::GroundTruthChosen);
        const QSignalSpy visibility(&panel, &StreamsPanel::VisibilityChanged);

        panel.ChooseGroundTruth(2);
        panel.ChooseGroundTruth(2);  // no change
        panel.VisibilityBox(1)->click();

        QCOMPARE(chosen.count(), 1);
        QCOMPARE(chosen.at(0).at(0).value<data::StreamId>(), data::StreamId {2});
        QCOMPARE(panel.GroundTruthBox()->currentText(), panel.GroundTruthBox()->itemText(1));
        QCOMPARE(visibility.count(), 1);
        QCOMPARE(visibility.at(0).at(0).value<data::StreamId>(), data::StreamId {1});
        QCOMPARE(visibility.at(0).at(1).toBool(), false);
    }

    static void LongStreamNamesAreElidedAndTheToolTipExplainsHiding() {
        // A long name never widens the left menu; the tooltip says what hiding the ground truth does.
        StreamsPanel panel;
        const std::string long_name = std::string(200, 'x') + ".OSMPSensorViewOut";
        panel.SetStreams({Stream(1, long_name, osi::OsiMessageType::kSensorView), Stream(2, "lidar.OSMPSensorDataOut", osi::OsiMessageType::kSensorData)}, 1);
        panel.resize(300, 200);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));

        QCheckBox* box = panel.VisibilityBox(1);
        QVERIFY(panel.minimumSizeHint().width() < 300);
        QVERIFY(box->text() != QString::fromStdString(long_name));
        QVERIFY(box->text().contains(QChar(0x2026)));
        QVERIFY(box->toolTip().contains(QString::fromStdString(long_name)));
        QVERIFY(box->toolTip().contains(QStringLiteral("ground-truth stream hides its 3D scene")));
        // A name that fits is shown in full again when the panel gets wider.
        panel.resize(800, 200);
        QTRY_COMPARE(panel.VisibilityBox(2)->text(), QStringLiteral("lidar.OSMPSensorDataOut"));
    }

    static void ShowsTheAges() {
        StreamsPanel panel;
        panel.SetStreams(TwoStreams(), 1);

        panel.SetAges({{1, std::int64_t {0}}, {2, std::int64_t {40'000'000}}});
        QCOMPARE(panel.AgeLabel(1)->text(), QStringLiteral("+0 ms"));
        QCOMPARE(panel.AgeLabel(2)->text(), QStringLiteral("+40 ms"));

        panel.SetAges({{1, std::int64_t {0}}});
        QCOMPARE(panel.AgeLabel(2)->text(), QStringLiteral("no data yet"));
        QCOMPARE(StreamsPanel::AgeText(std::int64_t {-20'400'000}), QStringLiteral("-20 ms"));
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::StreamsPanelTest)
#include "streams_panel_test.moc"
