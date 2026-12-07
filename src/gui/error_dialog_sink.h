// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_ERROR_DIALOG_SINK_H_
#define VECOSIM_GUI_ERROR_DIALOG_SINK_H_

#include <cstddef>

#include <QPointer>
#include <QWidget>

#include "report/report.h"

namespace vecosim::gui {

/**
 * @brief Shows errors in a pop-up dialog with message, source and hint.
 *
 * Only the first occurrence of an error opens a dialog; warnings and information go to the log only. Safe
 * to call from any thread: the dialog is opened in the GUI thread.
 */
class ErrorDialogSink final : public report::ReportSink {
   public:
    /**
     * @brief Creates the sink.
     * @param parent Parent window of the dialogs; dialogs are skipped once it is destroyed.
     */
    explicit ErrorDialogSink(QWidget* parent);

    /**
     * @brief Opens a dialog for the first occurrence of an error.
     * @param report The report.
     * @param occurrences Number of occurrences.
     */
    void OnReport(const report::Report& report, std::size_t occurrences) override;

   private:
    QPointer<QWidget> parent_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_ERROR_DIALOG_SINK_H_
