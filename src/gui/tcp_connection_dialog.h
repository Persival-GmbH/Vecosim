// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_TCP_CONNECTION_DIALOG_H_
#define VECOSIM_GUI_TCP_CONNECTION_DIALOG_H_

#include <QDialog>
#include <QString>

#include "net/tcp_connection_settings.h"

class QComboBox;
class QLineEdit;

namespace vecosim::gui {

/**
 * @brief The "Set TCP Connection" dialog (File menu): IP address or host name, port, OSI message type and message
 * pattern of the TCP input.
 *
 * Empty address and port fields stand for the defaults 127.0.0.1 and 3456. OK is accepted only with a valid address and
 * port; otherwise an error message is shown.
 */
class TcpConnectionDialog : public QDialog {
    Q_OBJECT

   public:
    /**
     * @brief Creates the dialog with the default settings.
     * @param parent Optional Qt parent.
     */
    explicit TcpConnectionDialog(QWidget* parent = nullptr);

    /**
     * @brief Fills in the fields.
     * @param settings The settings to show.
     */
    void SetSettings(const net::TcpConnectionSettings& settings);

    /**
     * @return The entered settings; empty fields give the defaults. Only meaningful if InputError() is empty.
     */
    [[nodiscard]] net::TcpConnectionSettings Settings() const;

    /// @return What is wrong with the entered address or port, or an empty text if they are valid.
    [[nodiscard]] QString InputError() const;

    /// Accepts the dialog if the input is valid, otherwise shows the error.
    void accept() override;

   private:
    QLineEdit* host_;
    QLineEdit* port_;
    QComboBox* message_type_;
    QComboBox* pattern_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_TCP_CONNECTION_DIALOG_H_
