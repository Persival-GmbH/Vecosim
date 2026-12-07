// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/about_dialog.h"

#include <cstddef>
#include <vector>

#include <QApplication>
#include <QDialogButtonBox>
#include <QFile>
#include <QFont>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "about/bundled_sensor_models.h"
#include "about/third_party_components.h"
#include "version.h"

namespace vecosim::gui {

namespace {

constexpr int kDefaultWidth = 760;
constexpr int kDefaultHeight = 680;
constexpr double kTitleFontScale = 1.5;
/// Item data role holding the index of the row's entry in the dialog's entries.
constexpr int kEntryIndexRole = Qt::UserRole;

QString Description() { return QStringLiteral("Co-simulation and visualization of perception sensor models based on ASAM OSI."); }

QString Copyright() { return QStringLiteral("Copyright \u00A9 2026 Persival GmbH"); }

/// Fallback for Qt versions without a release folder of their own, e.g. pre-releases.
constexpr const char* kQtArchiveUrl = "https://download.qt.io/archive/qt/";

QString FromUtf8(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

// The version of Qt in use, which may be newer than the one Vecosim was built against.
QString QtRuntimeVersion() { return QString::fromLatin1(qVersion()); }

// Vecosim itself, then its third-party components (the Qt entry shows the version in use), then the bundled sensor
// models.
std::vector<about::ThirdPartyComponent> Entries() {
    std::vector<about::ThirdPartyComponent> entries {{"Vecosim", kVersion, "MPL-2.0", Description().toStdString(), "", {about::kVecosimLicenseFile}, ""}};
    for (const auto& component : about::ThirdPartyComponents()) {
        entries.push_back(component);
        if (component.name == "Qt") {
            entries.back().version = QtRuntimeVersion().toStdString();
        }
    }
    const auto& models = about::BundledSensorModels();
    entries.insert(entries.end(), models.begin(), models.end());
    return entries;
}

QString Link(const QString& url) { return QStringLiteral("<a href=\"%1\">%1</a>").arg(url.toHtmlEscaped()); }

// Source code offer for the Qt version in use.
QString QtSourceHtml() {
    QString url = FromUtf8(about::QtSourceArchiveUrl(QtRuntimeVersion().toStdString()));
    if (url.isEmpty()) {
        url = QString::fromLatin1(kQtArchiveUrl);
    }
    const QString text = QObject::tr("Built with Qt %1. The source code of Qt %2 is available at %3.").arg(QString::fromLatin1(kQtBuildVersion), QtRuntimeVersion(), Link(url));
    return QStringLiteral("<p>%1</p>").arg(text);
}

QString DetailsHtml(const about::ThirdPartyComponent& entry) {
    QString html = QStringLiteral("<h3>%1 %2</h3><p>%3</p><p>%4</p>")
                       .arg(FromUtf8(entry.name).toHtmlEscaped(), FromUtf8(entry.version).toHtmlEscaped(), FromUtf8(entry.purpose).toHtmlEscaped(),
                            QObject::tr("License: %1").arg(FromUtf8(entry.license).toHtmlEscaped()));
    if (!entry.url.empty()) {
        html += QStringLiteral("<p>%1</p>").arg(Link(FromUtf8(entry.url)));
    }
    if (entry.name == "Qt") {
        html += QtSourceHtml();
    }
    for (const auto& file : entry.license_files) {
        html += QStringLiteral("<hr><pre>%1</pre>").arg(LoadLicenseText(file).toHtmlEscaped());
    }
    return html;
}

}  // namespace

QString LoadLicenseText(const std::string& license_file) {
    QFile file(QStringLiteral(":/vecosim/") + FromUtf8(license_file));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

AboutDialog::AboutDialog(QWidget* parent) : QDialog(parent), entries_(Entries()), component_list_(new QTreeWidget(this)), license_view_(new QTextBrowser(this)) {
    setWindowTitle(tr("About Vecosim"));

    auto* title = new QLabel(tr("Vecosim %1").arg(QString::fromLatin1(kVersion)), this);
    QFont title_font = title->font();
    if (title_font.pointSizeF() > 0) {
        title_font.setPointSizeF(title_font.pointSizeF() * kTitleFontScale);
    } else {
        title_font.setPixelSize(static_cast<int>(title_font.pixelSize() * kTitleFontScale));
    }
    title_font.setBold(true);
    title->setFont(title_font);
    auto* info = new QLabel(QStringLiteral("<p>%1</p><p>%2<br>%3</p>")
                                    .arg(Description().toHtmlEscaped(), Copyright().toHtmlEscaped(),
                                         tr("Licensed under the Mozilla Public License 2.0 (MPL-2.0). Vecosim uses the third-party components listed below, "
                                            "each under its own license, and ships the bundled sensor models listed after them under their own licenses.")) +
                                QtSourceHtml(),
                            this);
    info->setWordWrap(true);
    info->setOpenExternalLinks(true);
    info->setTextInteractionFlags(Qt::TextBrowserInteraction);

    component_list_->setObjectName(QStringLiteral("component_list"));
    component_list_->setHeaderLabels({tr("Component"), tr("Version"), tr("License")});
    component_list_->setRootIsDecorated(false);
    component_list_->setUniformRowHeights(true);
    license_view_->setObjectName(QStringLiteral("license_view"));
    license_view_->setOpenExternalLinks(true);
    FillComponentList();

    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(component_list_);
    splitter->addWidget(license_view_);
    splitter->setStretchFactor(1, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton* about_qt = buttons->addButton(tr("About Qt"), QDialogButtonBox::ActionRole);
    about_qt->setObjectName(QStringLiteral("about_qt_button"));
    connect(about_qt, &QPushButton::clicked, this, [this] { QMessageBox::aboutQt(this); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(title);
    layout->addWidget(info);
    layout->addWidget(splitter, 1);
    layout->addWidget(buttons);
    resize(kDefaultWidth, kDefaultHeight);
}

QTreeWidget* AboutDialog::ComponentList() const { return component_list_; }

QTextBrowser* AboutDialog::LicenseView() const { return license_view_; }

void AboutDialog::FillComponentList() {
    // Entries() puts the bundled sensor models last.
    const std::size_t first_model = entries_.size() - about::BundledSensorModels().size();
    for (std::size_t index = 0; index < entries_.size(); ++index) {
        if (index == first_model) {
            // The bundled sensor models are no third-party components of Vecosim: a section of their own.
            bundled_models_section_ = new QTreeWidgetItem(component_list_, {tr("Bundled sensor models")});  // owned by the list
            QFont font = bundled_models_section_->font(0);
            font.setBold(true);
            bundled_models_section_->setFont(0, font);
            bundled_models_section_->setFlags(Qt::ItemIsEnabled);
            bundled_models_section_->setFirstColumnSpanned(true);
        }
        const auto& entry = entries_[index];
        auto* item = new QTreeWidgetItem(component_list_, {FromUtf8(entry.name), FromUtf8(entry.version), FromUtf8(entry.license)});
        item->setData(0, kEntryIndexRole, static_cast<qulonglong>(index));
    }
    for (int column = 0; column < component_list_->columnCount(); ++column) {
        component_list_->resizeColumnToContents(column);
    }
    connect(component_list_, &QTreeWidget::currentItemChanged, this, &AboutDialog::ShowSelectedComponent);
    component_list_->setCurrentItem(component_list_->topLevelItem(0));
}

void AboutDialog::ShowSelectedComponent() {
    const QTreeWidgetItem* item = component_list_->currentItem();
    if (item == nullptr || !item->data(0, kEntryIndexRole).isValid()) {
        license_view_->clear();
        return;
    }
    const auto index = static_cast<std::size_t>(item->data(0, kEntryIndexRole).toULongLong());
    if (index < entries_.size()) {
        license_view_->setHtml(DetailsHtml(entries_[index]));
    }
}

}  // namespace vecosim::gui
