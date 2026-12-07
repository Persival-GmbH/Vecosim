// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/trace_session.h"

#include <algorithm>
#include <vector>

#include <QSignalSpy>
#include <QTest>

#include "osi/osi_normalization.h"
#include "support/temp_directory.h"
#include "support/trace_file_writer.h"

namespace vecosim::gui {

namespace {

constexpr int kWaitMilliseconds = 5000;

class RecordingSink : public report::ReportSink {
   public:
    void OnReport(const report::Report& report, std::size_t /*occurrences*/) override { reports_.push_back(report); }

    [[nodiscard]] int ErrorCount() const {
        return static_cast<int>(std::count_if(reports_.cbegin(), reports_.cend(), [](const report::Report& report) { return report.severity == report::Severity::kError; }));
    }

    [[nodiscard]] bool HasError() const { return ErrorCount() > 0; }

   private:
    std::vector<report::Report> reports_;
};

std::uint64_t ObjectIdOf(const data::Frame& frame) { return osi::GroundTruthOf(*frame.data)->moving_object(0).id().value(); }

}  // namespace

class TraceSessionTest : public QObject {
    Q_OBJECT

   private slots:

    void init() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        directory_ = std::make_unique<test::TempDirectory>();
        trace_path_ = QString::fromStdString((directory_->Path() / "20260101T000000Z_sd_380_2112_3_test.osi").string());
        test::WriteTraceFile(trace_path_.toStdString(), {test::SerializedSensorData(10, 1), test::SerializedSensorData(11, 2), test::SerializedSensorData(12, 3)});
        reporter_ = std::make_shared<report::Reporter>();
        sink_ = std::make_shared<RecordingSink>();
        reporter_->AddSink(sink_);
    }

    void cleanup() { directory_.reset(); }  // NOLINT(readability-identifier-naming): name required by Qt Test

    void OpensTraceAndDeliversFirstFrame() {
        TraceSession session(reporter_);
        const QSignalSpy opened(&session, &TraceSession::TraceOpened);
        QSignalSpy frames(&session, &TraceSession::FrameChanged);

        session.Open(trace_path_, osi::OsiMessageType::kSensorData);

        QVERIFY(frames.wait(kWaitMilliseconds));
        QCOMPARE(opened.count(), 1);
        QCOMPARE(opened.at(0).at(1).toInt(), 3);
        const auto frame = frames.at(0).at(0).value<data::Frame>();
        QCOMPARE(frame.index, std::size_t {0});
        QCOMPARE(ObjectIdOf(frame), std::uint64_t {1});
        QVERIFY(session.Model().GroundTruthSource().has_value());
    }

    void StepsToNextFrameWithTimeFromTimeline() {
        TraceSession session(reporter_);
        QSignalSpy frames(&session, &TraceSession::FrameChanged);
        session.Open(trace_path_, osi::OsiMessageType::kSensorData);
        QVERIFY(frames.wait(kWaitMilliseconds));

        session.Next();

        QVERIFY(frames.wait(kWaitMilliseconds));
        const auto frame = frames.last().at(0).value<data::Frame>();
        QCOMPARE(frame.index, std::size_t {1});
        QCOMPARE(frame.time, std::int64_t {1'000'000'000});
        QCOMPARE(ObjectIdOf(frame), std::uint64_t {2});
    }

    void PlaysToTheEndAndStops() {
        TraceSession session(reporter_);
        QSignalSpy frames(&session, &TraceSession::FrameChanged);
        QSignalSpy playing(&session, &TraceSession::PlayingChanged);
        session.Open(trace_path_, osi::OsiMessageType::kSensorData);
        QVERIFY(frames.wait(kWaitMilliseconds));

        session.PlayPause();

        // The trace spans two seconds of recording time.
        QTRY_COMPARE_WITH_TIMEOUT(playing.count(), 2, kWaitMilliseconds);
        QCOMPARE(playing.last().at(0).toBool(), false);
        QCOMPARE(session.Controller()->CurrentFrame(), std::size_t {2});
    }

    void ShowsOnlyFramesOfTheLatestTrace() {
        const QString other_path = trace_path_ + QStringLiteral(".other.osi");
        test::WriteTraceFile(other_path.toStdString(), {test::SerializedSensorData(20, 99)});
        TraceSession session(reporter_);
        QSignalSpy frames(&session, &TraceSession::FrameChanged);
        const QSignalSpy opened(&session, &TraceSession::TraceOpened);

        session.Open(trace_path_, osi::OsiMessageType::kSensorData);
        session.Open(other_path, osi::OsiMessageType::kSensorData);

        QVERIFY(frames.wait(kWaitMilliseconds));
        QCOMPARE(opened.count(), 1);
        QCOMPARE(opened.at(0).at(1).toInt(), 1);
        QCOMPARE(ObjectIdOf(frames.last().at(0).value<data::Frame>()), std::uint64_t {99});
    }

    void ReportsDamagedTraceOnce() {
        const std::string garbage("\xff\xff\xff\xff\x0f", 5);
        test::WriteTraceFile(trace_path_.toStdString(), {garbage, garbage, garbage, garbage, garbage});
        TraceSession session(reporter_);
        const QSignalSpy opened(&session, &TraceSession::TraceOpened);

        session.Open(trace_path_, osi::OsiMessageType::kSensorData);

        QTRY_COMPARE_WITH_TIMEOUT(opened.count(), 1, kWaitMilliseconds);
        // One report for the scan, one for loading the displayed frame; never one per frame.
        QTRY_COMPARE_WITH_TIMEOUT(sink_->ErrorCount(), 2, kWaitMilliseconds);
        session.Next();
        QTest::qWait(100);
        QCOMPARE(sink_->ErrorCount(), 2);
    }

    void ReportsMissingFile() {
        TraceSession session(reporter_);
        QSignalSpy failed(&session, &TraceSession::OpenFailed);

        session.Open(trace_path_ + QStringLiteral(".missing"), osi::OsiMessageType::kSensorData);

        QVERIFY(failed.wait(kWaitMilliseconds));
        QVERIFY(sink_->HasError());
        QVERIFY(session.Controller() == nullptr);
    }

    void IsLoadingFromOpeningUntilTheFirstFrameArrives() {
        TraceSession session(reporter_);
        const QSignalSpy loading(&session, &TraceSession::LoadingChanged);
        QSignalSpy frames(&session, &TraceSession::FrameChanged);
        std::vector<bool> loading_at_frames;
        connect(&session, &TraceSession::FrameChanged, &session, [&] { loading_at_frames.push_back(session.IsLoading()); });

        session.Open(trace_path_, osi::OsiMessageType::kSensorData);

        QVERIFY(session.IsLoading());
        QCOMPARE(loading.count(), 1);
        QCOMPARE(loading.at(0).at(0).toBool(), true);
        QVERIFY(frames.wait(kWaitMilliseconds));
        QVERIFY(!session.IsLoading());
        QCOMPARE(loading.count(), 2);
        QCOMPARE(loading.at(1).at(0).toBool(), false);
        // Loading ends before the frame is announced, so the view never shows the frame as still loading.
        QCOMPARE(loading_at_frames, std::vector<bool> {false});
    }

    void PlaybackAfterTheFirstFrameIsNotLoading() {
        TraceSession session(reporter_);
        QSignalSpy frames(&session, &TraceSession::FrameChanged);
        session.Open(trace_path_, osi::OsiMessageType::kSensorData);
        QVERIFY(frames.wait(kWaitMilliseconds));
        const QSignalSpy loading(&session, &TraceSession::LoadingChanged);

        session.Next();
        QVERIFY(!session.IsLoading());
        QVERIFY(frames.wait(kWaitMilliseconds));
        session.Seek(0);
        session.PlayPause();
        QVERIFY(!session.IsLoading());
        QTRY_COMPARE_WITH_TIMEOUT(frames.last().at(0).value<data::Frame>().index, std::size_t {2}, kWaitMilliseconds);

        QCOMPARE(loading.count(), 0);
    }

    void OpeningAnotherTraceKeepsLoading() {
        TraceSession session(reporter_);
        const QSignalSpy loading(&session, &TraceSession::LoadingChanged);
        QSignalSpy frames(&session, &TraceSession::FrameChanged);

        session.Open(trace_path_, osi::OsiMessageType::kSensorData);
        session.Open(trace_path_, osi::OsiMessageType::kSensorData);

        QVERIFY(frames.wait(kWaitMilliseconds));
        QTRY_VERIFY_WITH_TIMEOUT(!session.IsLoading(), kWaitMilliseconds);
        QCOMPARE(loading.count(), 2);
    }

    void FailedOpeningEndsLoading() {
        TraceSession session(reporter_);
        QSignalSpy failed(&session, &TraceSession::OpenFailed);

        session.Open(trace_path_ + QStringLiteral(".missing"), osi::OsiMessageType::kSensorData);

        QVERIFY(session.IsLoading());
        QVERIFY(failed.wait(kWaitMilliseconds));
        QVERIFY(!session.IsLoading());
    }

    void UnreadableFrameEndsLoading() {
        const std::string garbage("\xff\xff\xff\xff\x0f", 5);
        test::WriteTraceFile(trace_path_.toStdString(), {garbage, garbage});
        TraceSession session(reporter_);
        const QSignalSpy opened(&session, &TraceSession::TraceOpened);

        session.Open(trace_path_, osi::OsiMessageType::kSensorData);

        QTRY_COMPARE_WITH_TIMEOUT(opened.count(), 1, kWaitMilliseconds);
        QTRY_VERIFY_WITH_TIMEOUT(!session.IsLoading(), kWaitMilliseconds);
    }

    void ClosingEndsLoading() {
        TraceSession session(reporter_);
        const QSignalSpy loading(&session, &TraceSession::LoadingChanged);
        session.Open(trace_path_, osi::OsiMessageType::kSensorData);

        session.Close();

        QVERIFY(!session.IsLoading());
        QCOMPARE(loading.count(), 2);
        // Results of the closed trace do not start loading again.
        QTest::qWait(100);
        QVERIFY(!session.IsLoading());
        QCOMPARE(loading.count(), 2);
    }

   private:  // NOLINT(readability-redundant-access-specifiers): ends the moc slot section
    std::unique_ptr<test::TempDirectory> directory_;
    QString trace_path_;
    std::shared_ptr<report::Reporter> reporter_;
    std::shared_ptr<RecordingSink> sink_;
};

}  // namespace vecosim::gui

QTEST_GUILESS_MAIN(vecosim::gui::TraceSessionTest)
#include "trace_session_test.moc"
