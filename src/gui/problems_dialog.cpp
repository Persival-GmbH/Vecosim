// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/problems_dialog.h"

#include <string>
#include <string_view>

#include <QDialogButtonBox>
#include <QEvent>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "gui/design_tokens.h"

namespace vecosim::gui {

namespace {

constexpr int kSeverityRole = Qt::UserRole + 1;
constexpr int kDefaultWidth = 800;
constexpr int kDefaultHeight = 360;

QString Where(const editor::SystemProblem& problem) {
    std::string where;
    for (const auto& component : problem.components) {
        where += (where.empty() ? "" : ", ") + component;
    }
    if (!problem.port.empty()) {
        where += "." + problem.port;
    }
    if (!problem.parameter.empty()) {
        where += " (" + problem.parameter + ")";
    }
    if (where.empty()) {
        where = problem.connection ? "Connection " + std::to_string(*problem.connection + 1) : problem.report.source;
    }
    return QString::fromStdString(where);
}

}  // namespace

ProblemsDialog::ProblemsDialog(QWidget* parent) : QDialog(parent), summary_(new QLabel(this)), list_(new QTreeWidget(this)) {
    setWindowTitle(tr("Check Configuration"));
    list_->setColumnCount(4);
    list_->setHeaderLabels({tr("Severity"), tr("Where"), tr("Problem"), tr("How to fix it")});
    list_->setRootIsDecorated(false);
    list_->setWordWrap(true);
    list_->header()->setSectionResizeMode(QHeaderView::Interactive);
    list_->header()->setStretchLastSection(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(summary_);
    layout->addWidget(list_, 1);
    layout->addWidget(buttons);
    resize(kDefaultWidth, kDefaultHeight);
}

void ProblemsDialog::SetProblems(const std::vector<editor::SystemProblem>& problems) {
    list_->clear();
    for (const auto& problem : problems) {
        auto* item = new QTreeWidgetItem(list_);  // owned by the list
        const std::string_view severity = report::ToString(problem.report.severity);
        item->setText(kSeverityColumn, QString::fromUtf8(severity.data(), static_cast<qsizetype>(severity.size())));
        item->setText(kWhereColumn, Where(problem));
        item->setText(kProblemColumn, QString::fromStdString(problem.report.message));
        item->setText(kHintColumn, QString::fromStdString(problem.report.hint));
        item->setToolTip(kWhereColumn, QString::fromStdString(problem.report.source));
        item->setToolTip(kProblemColumn, QString::fromStdString(problem.report.message));
        item->setToolTip(kHintColumn, QString::fromStdString(problem.report.hint));
        item->setData(kSeverityColumn, kSeverityRole, static_cast<int>(problem.report.severity));
    }
    for (int column = 0; column < kHintColumn; ++column) {
        list_->resizeColumnToContents(column);
    }
    summary_->setText(problems.empty() ? tr("No problems found.") : QString::fromStdString(editor::SummaryText(editor::CountProblems(problems))));
    Recolor();
}

void ProblemsDialog::Recolor() {
    for (int index = 0; index < list_->topLevelItemCount(); ++index) {
        QTreeWidgetItem* item = list_->topLevelItem(index);
        const auto severity = static_cast<report::Severity>(item->data(kSeverityColumn, kSeverityRole).toInt());
        item->setForeground(kSeverityColumn, design_tokens::SeverityColor(list_->palette(), severity));
    }
}

void ProblemsDialog::changeEvent(QEvent* event) {
    QDialog::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) {
        Recolor();
    }
}

}  // namespace vecosim::gui
