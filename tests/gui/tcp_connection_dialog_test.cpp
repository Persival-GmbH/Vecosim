// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/tcp_connection_dialog.h"

#include <QComboBox>
#include <QLineEdit>
#include <QTest>
#include <QValidator>

namespace vecosim::gui {

namespace {

QLineEdit* HostField(const TcpConnectionDialog& dialog) { return dialog.findChildren<QLineEdit*>().at(0); }

QLineEdit* PortField(const TcpConnectionDialog& dialog) { return dialog.findChildren<QLineEdit*>().at(1); }

QStringList Items(const QComboBox* box) {
    QStringList items;
    for (int index = 0; index < box->count(); ++index) {
        items << box->itemText(index);
    }
    return items;
}

}  // namespace

class TcpConnectionDialogTest : public QObject {
    Q_OBJECT

   private slots:

    static void ShowsTheDefaultConnection() {
        const TcpConnectionDialog dialog;

        QCOMPARE(dialog.windowTitle(), QStringLiteral("Set TCP Connection"));
        QCOMPARE(HostField(dialog)->placeholderText(), QStringLiteral("127.0.0.1"));
        QCOMPARE(PortField(dialog)->placeholderText(), QStringLiteral("3456"));
        QVERIFY(dialog.Settings() == net::TcpConnectionSettings {});
        QVERIFY(dialog.InputError().isEmpty());
    }

    static void OffersMessageTypesAndPatterns() {
        const TcpConnectionDialog dialog;
        const auto boxes = dialog.findChildren<QComboBox*>();

        QCOMPARE(boxes.size(), 2);
        QCOMPARE(Items(boxes.at(0)), (QStringList {QStringLiteral("Sensor Data"), QStringLiteral("Sensor View"), QStringLiteral("Ground Truth")}));
        QCOMPARE(Items(boxes.at(1)), (QStringList {QStringLiteral("Push/Pull"), QStringLiteral("Client/Server")}));
        QVERIFY(boxes.at(1)->toolTip().contains(QStringLiteral("Sender will wait")));
    }

    static void ShowsAndReturnsGivenSettings() {
        TcpConnectionDialog dialog;
        const net::TcpConnectionSettings settings {"localhost", 5555, osi::OsiMessageType::kGroundTruth, net::MessagePattern::kClientServer};

        dialog.SetSettings(settings);

        QCOMPARE(HostField(dialog)->text(), QStringLiteral("localhost"));
        QVERIFY(dialog.Settings() == settings);
    }

    static void EmptyFieldsGiveTheDefaults() {
        TcpConnectionDialog dialog;
        dialog.SetSettings({"10.0.0.1", 1234, osi::OsiMessageType::kSensorView, net::MessagePattern::kPushPull});

        HostField(dialog)->clear();
        PortField(dialog)->clear();

        QVERIFY(dialog.InputError().isEmpty());
        QCOMPARE(dialog.Settings().host, std::string("127.0.0.1"));
        QCOMPARE(dialog.Settings().port, std::uint16_t {3456});
        QCOMPARE(dialog.Settings().type, osi::OsiMessageType::kSensorView);
    }

    static void RejectsInvalidAddressAndPort() {
        const TcpConnectionDialog dialog;

        HostField(dialog)->setText(QStringLiteral("1000.0.0.1"));
        QVERIFY(dialog.InputError().contains(QStringLiteral("IP address")));

        HostField(dialog)->setText(QStringLiteral("127.0.0.1"));
        PortField(dialog)->setText(QStringLiteral("70000"));
        QVERIFY(dialog.InputError().contains(QStringLiteral("port")));
    }

    static void FieldsTakeOnlyAddressAndPortCharacters() {
        const TcpConnectionDialog dialog;
        const auto accepts = [](const QLineEdit* field, QString text) {
            int position = 0;
            return field->validator()->validate(text, position) != QValidator::Invalid;
        };

        QVERIFY(accepts(PortField(dialog), QStringLiteral("123")));
        QVERIFY(!accepts(PortField(dialog), QStringLiteral("12a3")));
        QVERIFY(!accepts(PortField(dialog), QStringLiteral("123456")));
        QVERIFY(accepts(HostField(dialog), QStringLiteral("sim-pc.local")));
        QVERIFY(!accepts(HostField(dialog), QStringLiteral("host name")));
    }

    static void AcceptsValidInput() {
        TcpConnectionDialog dialog;
        HostField(dialog)->setText(QStringLiteral("localhost"));

        dialog.accept();

        QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
    }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::TcpConnectionDialogTest)
#include "tcp_connection_dialog_test.moc"
