// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/tcp_session.h"

#include <atomic>
#include <chrono>
#include <memory>

#include <QSignalSpy>
#include <QTest>

#include "net/fake_message_socket.h"
#include "net/zmq_test_sender.h"
#include "osi/osi_normalization.h"
#include "support/trace_file_writer.h"

namespace vecosim::gui {

namespace {

constexpr int kWaitMilliseconds = 5000;

class CountingSink : public report::ReportSink {
   public:
    void OnReport(const report::Report& report, std::size_t /*occurrences*/) override {
        if (report.severity == report::Severity::kWarning) {
            ++warnings;
        }
    }

    std::atomic<int> warnings {0};
};

std::uint64_t ObjectIdOf(const data::Frame& frame) { return osi::GroundTruthOf(*frame.data)->moving_object(0).id().value(); }

QStringList Texts(const QSignalSpy& spy) {
    QStringList texts;
    for (const auto& arguments : spy) {
        texts << arguments.at(0).toString();
    }
    return texts;
}

}  // namespace

class TcpSessionTest : public QObject {
    Q_OBJECT

   private slots:

    void init() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        network_ = std::make_shared<test::FakeNetwork>();
    }

    void ConnectsAndDeliversFrames() {
        TcpSession session(std::make_shared<report::Reporter>(), nullptr, FakeSockets());
        const QSignalSpy connected(&session, &TcpSession::Connected);
        const QSignalSpy status(&session, &TcpSession::StatusChanged);
        QSignalSpy frames(&session, &TcpSession::FrameChanged);

        session.Connect({});
        network_->Deliver(test::SerializedSensorData(1, 5));

        QVERIFY(frames.wait(kWaitMilliseconds));
        QVERIFY(session.IsActive());
        QCOMPARE(connected.count(), 1);
        QCOMPARE(connected.at(0).at(0).toString(), QStringLiteral("tcp://127.0.0.1:3456"));
        const auto frame = frames.at(0).at(0).value<data::Frame>();
        QCOMPARE(frame.index, std::size_t {0});
        QCOMPARE(ObjectIdOf(frame), std::uint64_t {5});
        QVERIFY(session.Model().GroundTruthSource().has_value());
        QTRY_VERIFY_WITH_TIMEOUT(Texts(status).contains(QStringLiteral("TCP connected to socket tcp://127.0.0.1:3456")), kWaitMilliseconds);
        QVERIFY(Texts(status).contains(QStringLiteral("Waiting for first message from TCP socket tcp://127.0.0.1:3456")));
    }

    void DeliversEveryFrameInOrder() {
        TcpSession session(std::make_shared<report::Reporter>(), nullptr, FakeSockets());
        const QSignalSpy frames(&session, &TcpSession::FrameChanged);
        session.Connect({});

        for (std::uint64_t index = 0; index < 3; ++index) {
            network_->Deliver(test::SerializedSensorData(static_cast<std::int64_t>(index), index));
        }

        QTRY_COMPARE_WITH_TIMEOUT(frames.count(), 3, kWaitMilliseconds);
        QCOMPARE(ObjectIdOf(frames.at(2).at(0).value<data::Frame>()), std::uint64_t {2});
        QCOMPARE(frames.at(2).at(0).value<data::Frame>().time, std::int64_t {2'000'000'000});
    }

    void DisconnectStopsTheConnection() {
        TcpSession session(std::make_shared<report::Reporter>(), nullptr, FakeSockets());
        const QSignalSpy status(&session, &TcpSession::StatusChanged);
        const QSignalSpy disconnected(&session, &TcpSession::Disconnected);
        session.Connect({});

        session.Disconnect();
        session.Disconnect();

        QVERIFY(!session.IsActive());
        QVERIFY(!session.Settings());
        QCOMPARE(disconnected.count(), 1);
        QCOMPARE(Texts(status).last(), QStringLiteral("TCP disconnected"));
        // Notifications of the closed connection are dropped.
        QTest::qWait(50);
        QCOMPARE(Texts(status).last(), QStringLiteral("TCP disconnected"));
    }

    void ReportsAFailedConnection() {
        network_->FailConnect();
        TcpSession session(std::make_shared<report::Reporter>(), nullptr, FakeSockets());
        QSignalSpy failed(&session, &TcpSession::ConnectionFailed);
        const QSignalSpy status(&session, &TcpSession::StatusChanged);

        session.Connect({});

        QVERIFY(failed.wait(kWaitMilliseconds));
        QVERIFY(!session.IsActive());
        QCOMPARE(Texts(status).last(), QStringLiteral("TCP connection to tcp://127.0.0.1:3456 failed"));
    }

    void ReplacesTheConnection() {
        TcpSession session(std::make_shared<report::Reporter>(), nullptr, FakeSockets());
        const QSignalSpy status(&session, &TcpSession::StatusChanged);
        const net::TcpConnectionSettings other {"localhost", 4000, osi::OsiMessageType::kGroundTruth, net::MessagePattern::kClientServer};

        session.Connect({});
        session.Connect(other);

        QVERIFY(session.Settings() == other);
        QTRY_VERIFY_WITH_TIMEOUT(Texts(status).contains(QStringLiteral("Waiting for first message from TCP socket tcp://localhost:4000")), kWaitMilliseconds);
        // Notifications of the replaced connection are dropped.
        QVERIFY(!Texts(status).join(QLatin1Char('\n')).contains(QStringLiteral("127.0.0.1")));
    }

    void ClientServerRequestsTheNextFrameOnlyAfterTheAcknowledgement() {
        auto reporter = std::make_shared<report::Reporter>();
        TcpSession session(reporter, nullptr, FakeSockets());
        const QSignalSpy frames(&session, &TcpSession::FrameChanged);
        session.Connect({"127.0.0.1", 3456, osi::OsiMessageType::kSensorData, net::MessagePattern::kClientServer});
        network_->Deliver(test::SerializedSensorData(1, 1));
        network_->Deliver(test::SerializedSensorData(2, 2));
        QTRY_COMPARE_WITH_TIMEOUT(frames.count(), 1, kWaitMilliseconds);

        QTest::qWait(100);
        QCOMPARE(network_->Sent().size(), std::size_t {1});
        QCOMPARE(frames.count(), 1);

        // The completion of another frame does not count.
        session.AcknowledgeFrame(1);
        QTest::qWait(100);
        QCOMPARE(network_->Sent().size(), std::size_t {1});

        session.AcknowledgeFrame(0);
        QTRY_COMPARE_WITH_TIMEOUT(frames.count(), 2, kWaitMilliseconds);
        QCOMPARE(network_->Sent().size(), std::size_t {2});
    }

    void AcknowledgesAfterTheRenderTimeout() {
        auto reporter = std::make_shared<report::Reporter>();
        const auto sink = std::make_shared<CountingSink>();
        reporter->AddSink(sink);
        TcpSession session(reporter, nullptr, FakeSockets());
        session.SetRenderTimeout(std::chrono::milliseconds(50));
        const QSignalSpy frames(&session, &TcpSession::FrameChanged);
        session.Connect({"127.0.0.1", 3456, osi::OsiMessageType::kSensorData, net::MessagePattern::kClientServer});

        network_->Deliver(test::SerializedSensorData(1, 1));
        network_->Deliver(test::SerializedSensorData(2, 2));

        QTRY_COMPARE_WITH_TIMEOUT(frames.count(), 2, kWaitMilliseconds);
        QVERIFY(sink->warnings > 0);
    }

    static void ReceivesFromAPushSender() {
        test::ZmqTestSender sender(zmq::socket_type::push);
        TcpSession session(std::make_shared<report::Reporter>());
        QSignalSpy frames(&session, &TcpSession::FrameChanged);

        session.Connect({"127.0.0.1", sender.Port(), osi::OsiMessageType::kSensorData, net::MessagePattern::kPushPull});
        sender.Send(test::SerializedSensorData(1, 9));

        QVERIFY(frames.wait(kWaitMilliseconds));
        QCOMPARE(ObjectIdOf(frames.at(0).at(0).value<data::Frame>()), std::uint64_t {9});
    }

   private:  // NOLINT(readability-redundant-access-specifiers): ends the moc slot section
    TcpSession::SocketFactoryProvider FakeSockets() {
        return [network = network_] { return std::make_unique<test::FakeSocketFactory>(network); };
    }

    std::shared_ptr<test::FakeNetwork> network_;
};

}  // namespace vecosim::gui

QTEST_GUILESS_MAIN(vecosim::gui::TcpSessionTest)
#include "tcp_session_test.moc"
