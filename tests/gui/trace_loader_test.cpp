// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/trace_loader.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <QSignalSpy>
#include <QTest>

#include "support/temp_directory.h"
#include "support/trace_file_writer.h"

namespace vecosim::gui {

namespace {
constexpr int kWaitMilliseconds = 5000;
constexpr quint64 kGeneration = 4;
constexpr int kLargePointCount = 20000;

class RecordingSink : public report::ReportSink {
   public:
    void OnReport(const report::Report& report, std::size_t /*occurrences*/) override { reports_.push_back(report); }

    [[nodiscard]] const std::vector<report::Report>& Reports() const { return reports_; }

   private:
    std::vector<report::Report> reports_;
};

// Opens the trace and returns its info; the loader runs in the test thread, so Opened() is emitted synchronously.
std::optional<TraceInfo> OpenTrace(TraceLoader& loader, const QString& path) {
    const QSignalSpy opened(&loader, &TraceLoader::Opened);
    loader.Open(path, osi::OsiMessageType::kSensorData, QString(), kGeneration);
    if (opened.count() != 1) {
        return std::nullopt;
    }
    return opened.at(0).at(0).value<TraceInfo>();
}

QString Fixture(const char* name) { return QStringLiteral(VECOSIM_SOURCE_DIR "/tests/data/mcap/") + QString::fromLatin1(name); }
}  // namespace

/// The loader lives in the test thread here; its queued loads run when the test waits for a signal.
class TraceLoaderTest : public QObject {
    Q_OBJECT

   private slots:

    void init() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        directory_ = std::make_unique<test::TempDirectory>();
        trace_path_ = QString::fromStdString((directory_->Path() / "trace_sd_.osi").string());
    }

    void cleanup() { directory_.reset(); }  // NOLINT(readability-identifier-naming): name required by Qt Test

    void ScansTheTimestampsOfAllFrames() {
        osi3::SensorData large = test::SensorDataWithPointCloud(kLargePointCount);
        large.mutable_timestamp()->set_seconds(2);
        const osi3::SensorData without_timestamp = test::SensorDataWithPointCloud(1);
        test::WriteTraceFile(trace_path_.toStdString(), {test::SerializedSensorData(1, 1), large.SerializeAsString(), without_timestamp.SerializeAsString()});
        TraceLoader loader(std::make_shared<report::Reporter>());

        const auto info = OpenTrace(loader, trace_path_);

        QVERIFY(info.has_value());
        const std::vector<std::optional<std::int64_t>> expected {1'000'000'000, 2'000'000'000, std::nullopt};
        QCOMPARE(info->timestamps, expected);
    }

    void ReportsDamagedFramesOnceAndKeepsTheirPlace() {
        const std::string garbage("\xff\xff\xff\xff\x0f", 5);
        test::WriteTraceFile(trace_path_.toStdString(), {test::SerializedSensorData(1, 1), garbage, garbage});
        auto reporter = std::make_shared<report::Reporter>();
        const auto sink = std::make_shared<RecordingSink>();
        reporter->AddSink(sink);
        TraceLoader loader(reporter);

        const auto info = OpenTrace(loader, trace_path_);

        QVERIFY(info.has_value());
        const std::vector<std::optional<std::int64_t>> expected {1'000'000'000, std::nullopt, std::nullopt};
        QCOMPARE(info->timestamps, expected);
        QCOMPARE(sink->Reports().size(), std::size_t {2});  // the missing version of frame 0 and the damaged frames
        QCOMPARE(sink->Reports().back().severity, report::Severity::kError);
        QVERIFY(sink->Reports().back().message.find("2 of 3 frames cannot be read, starting at frame 1") != std::string::npos);
    }

    void ChecksTheVersionOfTheFirstFrame() {
        osi3::SensorData sensor_data;
        sensor_data.mutable_version()->set_version_major(3);
        sensor_data.mutable_version()->set_version_minor(1);
        test::WriteTraceFile(trace_path_.toStdString(), {sensor_data.SerializeAsString()});
        auto reporter = std::make_shared<report::Reporter>();
        const auto sink = std::make_shared<RecordingSink>();
        reporter->AddSink(sink);
        TraceLoader loader(reporter);

        QVERIFY(OpenTrace(loader, trace_path_).has_value());

        QCOMPARE(sink->Reports().size(), std::size_t {1});
        QVERIFY(sink->Reports().front().message.find("3.1.0") != std::string::npos);
    }

    static void OpensAChannelOfACompressedMcapTrace() {
        // zstd, decompressed with the copy of zstd inside KTX-Software that the GUI uses.
        TraceLoader loader(std::make_shared<report::Reporter>());
        const QSignalSpy opened(&loader, &TraceLoader::Opened);
        QSignalSpy loaded(&loader, &TraceLoader::FrameLoaded);
        loader.Open(Fixture("sv_gt_zstd.mcap"), osi::OsiMessageType::kSensorData, QStringLiteral("Esmini.OSMPGroundTruth"), kGeneration);

        QCOMPARE(opened.count(), 1);
        const auto info = opened.at(0).at(0).value<TraceInfo>();
        QCOMPARE(info.type, osi::OsiMessageType::kGroundTruth);
        QCOMPARE(info.timestamps, (std::vector<std::optional<std::int64_t>> {10'000'000'000, 10'200'000'000}));

        static_cast<void>(loader.RequestFrame(1));
        QVERIFY(loaded.wait(kWaitMilliseconds));
        const auto frame = loaded.at(0).at(0).value<data::Frame>();
        QCOMPARE(frame.data->sensor_view(0).global_ground_truth().host_vehicle_id().value(), std::uint64_t {102});
    }

    static void OpensAnLz4CompressedMcapTrace() {
        TraceLoader loader(std::make_shared<report::Reporter>());
        const QSignalSpy opened(&loader, &TraceLoader::Opened);
        loader.Open(Fixture("sv_lz4.mcap"), osi::OsiMessageType::kSensorData, QString(), kGeneration);
        QCOMPARE(opened.count(), 1);
        QCOMPARE(opened.at(0).at(0).value<TraceInfo>().type, osi::OsiMessageType::kSensorView);
        QCOMPARE(opened.at(0).at(0).value<TraceInfo>().timestamps.size(), std::size_t {5});
    }

    static void AnMcapTraceWithSeveralChannelsNeedsAChannel() {
        auto sink = std::make_shared<RecordingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink);
        TraceLoader loader(reporter);
        const QSignalSpy failed(&loader, &TraceLoader::OpenFailed);
        loader.Open(Fixture("sv_gt_zstd.mcap"), osi::OsiMessageType::kSensorData, QString(), kGeneration);
        QCOMPARE(failed.count(), 1);
        QCOMPARE(sink->Reports().size(), std::size_t {1});
        QVERIFY(sink->Reports().front().message.find("2 OSI channels") != std::string::npos);
    }

    static void NumbersRequestsInIncreasingOrder() {
        TraceLoader loader(std::make_shared<report::Reporter>());

        const quint64 first = loader.RequestFrame(0);
        const quint64 second = loader.RequestFrame(0);

        QVERIFY(second > first);
    }

    void AnswersCoalescedRequestsWithTheLatestOne() {
        test::WriteTraceFile(trace_path_.toStdString(), {test::SerializedSensorData(1, 1), test::SerializedSensorData(2, 2), test::SerializedSensorData(3, 3)});
        TraceLoader loader(std::make_shared<report::Reporter>());
        QSignalSpy loaded(&loader, &TraceLoader::FrameLoaded);
        const QSignalSpy failed(&loader, &TraceLoader::FrameFailed);
        loader.Open(trace_path_, osi::OsiMessageType::kSensorData, QString(), kGeneration);

        static_cast<void>(loader.RequestFrame(1));
        const quint64 latest = loader.RequestFrame(2);

        QVERIFY(loaded.wait(kWaitMilliseconds));
        QTest::qWait(50);
        QCOMPARE(loaded.count(), 1);
        QCOMPARE(loaded.at(0).at(0).value<data::Frame>().index, std::size_t {2});
        QCOMPARE(loaded.at(0).at(1).value<quint64>(), latest);
        QCOMPARE(loaded.at(0).at(2).value<quint64>(), kGeneration);
        QCOMPARE(failed.count(), 0);
    }

    void AnswersAnUnreadableFrameWithFrameFailed() {
        const std::string garbage("\xff\xff\xff\xff\x0f", 5);
        test::WriteTraceFile(trace_path_.toStdString(), {garbage});
        TraceLoader loader(std::make_shared<report::Reporter>());
        QSignalSpy failed(&loader, &TraceLoader::FrameFailed);
        const QSignalSpy loaded(&loader, &TraceLoader::FrameLoaded);
        loader.Open(trace_path_, osi::OsiMessageType::kSensorData, QString(), kGeneration);

        const quint64 request = loader.RequestFrame(0);

        QVERIFY(failed.wait(kWaitMilliseconds));
        QCOMPARE(failed.at(0).at(0).value<quint64>(), request);
        QCOMPARE(failed.at(0).at(1).value<quint64>(), kGeneration);
        QCOMPARE(loaded.count(), 0);
    }

    static void AnswersARequestWithoutTraceWithFrameFailed() {
        TraceLoader loader(std::make_shared<report::Reporter>());
        QSignalSpy failed(&loader, &TraceLoader::FrameFailed);

        const quint64 request = loader.RequestFrame(0);

        QVERIFY(failed.wait(kWaitMilliseconds));
        QCOMPARE(failed.at(0).at(0).value<quint64>(), request);
    }

   private:  // NOLINT(readability-redundant-access-specifiers): ends the moc slot section
    std::unique_ptr<test::TempDirectory> directory_;
    QString trace_path_;
};

}  // namespace vecosim::gui

QTEST_GUILESS_MAIN(vecosim::gui::TraceLoaderTest)
#include "trace_loader_test.moc"
