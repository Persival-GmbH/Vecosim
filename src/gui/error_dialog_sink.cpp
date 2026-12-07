// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/error_dialog_sink.h"

#include <QApplication>
#include <QMessageBox>

namespace vecosim::gui {

ErrorDialogSink::ErrorDialogSink(QWidget* parent) : parent_(parent) {}

void ErrorDialogSink::OnReport(const report::Report& report, const std::size_t occurrences) {
    if (report.severity != report::Severity::kError || occurrences != 1) {
        return;
    }
    QMetaObject::invokeMethod(
        qApp,
        [parent = parent_, report] {
            if (parent.isNull()) {
                return;
            }
            auto* dialog = new QMessageBox(QMessageBox::Critical, QApplication::applicationName(), QString::fromStdString(report.message), QMessageBox::Ok, parent);
            QString details;
            if (!report.source.empty()) {
                details = QApplication::tr("Source: %1").arg(QString::fromStdString(report.source));
            }
            if (!report.hint.empty()) {
                details += (details.isEmpty() ? QString() : QStringLiteral("\n")) + QString::fromStdString(report.hint);
            }
            dialog->setInformativeText(details);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->open();
        },
        Qt::QueuedConnection);
}

}  // namespace vecosim::gui
