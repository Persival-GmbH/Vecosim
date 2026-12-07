// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/tcp_connection_dialog.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <utility>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>

namespace vecosim::gui {

namespace {

// Order of the message type and pattern choices.
constexpr std::array kMessageTypes {std::pair {osi::OsiMessageType::kSensorData, "Sensor Data"}, std::pair {osi::OsiMessageType::kSensorView, "Sensor View"},
                                    std::pair {osi::OsiMessageType::kGroundTruth, "Ground Truth"}};
constexpr std::array kPatterns {net::MessagePattern::kPushPull, net::MessagePattern::kClientServer};

}  // namespace

TcpConnectionDialog::TcpConnectionDialog(QWidget* parent)
    : QDialog(parent), host_(new QLineEdit(this)), port_(new QLineEdit(this)), message_type_(new QComboBox(this)), pattern_(new QComboBox(this)) {
    setWindowTitle(tr("Set TCP Connection"));

    // Letters for host names such as "localhost"; the full check happens on OK.
    host_->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[A-Za-z0-9.\\-]*")), host_));
    host_->setPlaceholderText(QString::fromLatin1(net::kDefaultHost.data(), static_cast<qsizetype>(net::kDefaultHost.size())));
    host_->setToolTip(tr("IPv4 address or host name of the sender"));
    port_->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{0,5}")), port_));
    port_->setPlaceholderText(QString::number(net::kDefaultPort));

    for (const auto& [type, name] : kMessageTypes) {
        message_type_->addItem(QString::fromLatin1(name));
    }
    message_type_->setToolTip(tr("Select OSI message type"));
    for (const auto pattern : kPatterns) {
        pattern_->addItem(QString::fromLatin1(net::ToString(pattern).data(), static_cast<qsizetype>(net::ToString(pattern).size())));
    }
    pattern_->setToolTip(
        tr("Select ZeroMQ message pattern, matching to the settings of the sender.\n\n"
           "Push/Pull: Sender will not wait for Vecosim to finish rendering.\n\n"
           "Client/Server: Sender will wait for Vecosim to finish rendering."));

    auto* form = new QFormLayout;
    form->addRow(tr("IP:"), host_);
    form->addRow(tr("Port:"), port_);
    form->addRow(tr("OSI Message Type:"), message_type_);
    form->addRow(tr("Message Pattern:"), pattern_);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &TcpConnectionDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &TcpConnectionDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(tr("Set TCP connection for input"), this));
    layout->addLayout(form);
    layout->addWidget(buttons);

    SetSettings({});
}

void TcpConnectionDialog::SetSettings(const net::TcpConnectionSettings& settings) {
    host_->setText(QString::fromStdString(settings.host));
    port_->setText(QString::number(settings.port));
    for (std::size_t index = 0; index < kMessageTypes.size(); ++index) {
        if (kMessageTypes.at(index).first == settings.type) {
            message_type_->setCurrentIndex(static_cast<int>(index));
        }
    }
    for (std::size_t index = 0; index < kPatterns.size(); ++index) {
        if (kPatterns.at(index) == settings.pattern) {
            pattern_->setCurrentIndex(static_cast<int>(index));
        }
    }
}

net::TcpConnectionSettings TcpConnectionDialog::Settings() const {
    net::TcpConnectionSettings settings;
    const QString host = host_->text().trimmed();
    if (!host.isEmpty()) {
        settings.host = host.toStdString();
    }
    if (const auto port = net::ParsePort(port_->text().trimmed().toStdString())) {
        settings.port = *port;
    }
    settings.type = kMessageTypes.at(static_cast<std::size_t>(std::max(message_type_->currentIndex(), 0))).first;
    settings.pattern = kPatterns.at(static_cast<std::size_t>(std::max(pattern_->currentIndex(), 0)));
    return settings;
}

QString TcpConnectionDialog::InputError() const {
    const QString host = host_->text().trimmed();
    if (!host.isEmpty() && !net::IsValidHost(host.toStdString())) {
        return tr("Invalid IP address, please enter a valid IPv4 address (e.g. 127.0.0.1) or host name (e.g. localhost).");
    }
    const QString port = port_->text().trimmed();
    if (!port.isEmpty() && !net::ParsePort(port.toStdString())) {
        return tr("Invalid port number, please enter a port number from 1 to 65535.");
    }
    return {};
}

void TcpConnectionDialog::accept() {
    const QString error = InputError();
    if (!error.isEmpty()) {
        QMessageBox::critical(this, tr("Error"), error);
        return;
    }
    QDialog::accept();
}

}  // namespace vecosim::gui
