// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/camera_image_window.h"

#include <cstddef>
#include <utility>

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>

#include "gui/camera_image_view.h"

namespace vecosim::gui {

namespace {

constexpr int kDefaultWidth = 960;
constexpr int kDefaultHeight = 720;
constexpr int kThumbnailListWidth = 320;
constexpr int kProblemIconSize = 50;
constexpr int kBrokenImageIconSize = 30;
constexpr int kImagePage = 0;
constexpr int kProblemPage = 1;

QString ThumbnailText(const visualization::CameraView& view) {
    const QString camera =
        view.stream.empty() ? QObject::tr("Camera: %1").arg(view.sensor_id) : QObject::tr("%1: Camera %2").arg(QString::fromStdString(view.stream)).arg(view.sensor_id);
    return QStringLiteral("%1\n%2x%3\n%4").arg(camera).arg(view.width).arg(view.height).arg(QString::fromStdString(view.channel_format));
}

// The warning icon of the platform style, centered in a thumbnail, for a camera whose image cannot be shown.
QIcon BrokenImageIcon(const QStyle& style) {
    QPixmap pixmap(CameraImageWindow::kThumbnailSize);
    pixmap.fill(Qt::transparent);
    {
        QPainter painter(&pixmap);
        const QRect area = QRect(QPoint(0, 0), CameraImageWindow::kThumbnailSize);
        const QRect icon_rect(area.center() - QPoint(kBrokenImageIconSize / 2, kBrokenImageIconSize / 2), QSize(kBrokenImageIconSize, kBrokenImageIconSize));
        style.standardIcon(QStyle::SP_MessageBoxWarning).paint(&painter, icon_rect);
    }
    QIcon icon(pixmap);
    icon.addPixmap(pixmap, QIcon::Selected);
    return icon;
}

// The same pixmap for the selected item, so that the style does not tint the image with the selection color.
QIcon ThumbnailIcon(const QImage& image) {
    const QPixmap pixmap = QPixmap::fromImage(Thumbnail(image, CameraImageWindow::kThumbnailSize));
    QIcon icon(pixmap);
    icon.addPixmap(pixmap, QIcon::Selected);
    return icon;
}

QString ProblemText(const report::Report& problem) { return QString::fromStdString(problem.message + "\n" + problem.hint); }

}  // namespace

CameraImageWindow::CameraImageWindow(std::shared_ptr<report::Reporter> reporter, QWidget* parent)
    : QWidget(parent, Qt::Window),
      reporter_(std::move(reporter)),
      thumbnails_(new QListWidget(this)),
      pages_(new QStackedWidget(this)),
      image_view_(new CameraImageView(pages_)),
      problem_text_(new QLabel(pages_)) {
    setWindowTitle(tr("Camera Sensor View"));
    resize(kDefaultWidth, kDefaultHeight);

    thumbnails_->setIconSize(kThumbnailSize);
    thumbnails_->setAlternatingRowColors(true);
    thumbnails_->setSelectionMode(QAbstractItemView::SingleSelection);
    thumbnails_->setUniformItemSizes(true);
    thumbnails_->setToolTip(tr("Select the camera to show"));

    // The problem page: the critical icon of the platform style above the problem and its hint.
    auto* problem_page = new QWidget(pages_);
    auto* problem_icon = new QLabel(problem_page);
    problem_icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxCritical).pixmap(kProblemIconSize, kProblemIconSize));
    problem_icon->setAlignment(Qt::AlignCenter);
    problem_text_->setParent(problem_page);
    problem_text_->setAlignment(Qt::AlignCenter);
    problem_text_->setWordWrap(true);
    problem_text_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* problem_layout = new QVBoxLayout(problem_page);
    problem_layout->addStretch(1);
    problem_layout->addWidget(problem_icon);
    problem_layout->addWidget(problem_text_);
    problem_layout->addStretch(1);

    pages_->insertWidget(kImagePage, image_view_);
    pages_->insertWidget(kProblemPage, problem_page);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(thumbnails_);
    splitter->addWidget(pages_);
    splitter->setStretchFactor(1, 1);
    splitter->setCollapsible(1, false);
    splitter->setSizes({kThumbnailListWidth, kDefaultWidth - kThumbnailListWidth});
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(splitter);

    connect(thumbnails_, &QListWidget::currentRowChanged, this, [this](const int row) {
        if (row < 0 || static_cast<std::size_t>(row) >= entries_.size()) {
            return;
        }
        selected_ = entries_[static_cast<std::size_t>(row)].id;
        ShowSelected();
    });
}

void CameraImageWindow::ShowFrame(const osi3::SensorData& frame, const std::vector<std::uint64_t>& sensor_ids) {
    const std::vector<visualization::CameraView> views = visualization::DecodeCameraViews(frame, sensor_ids);
    for (const auto& view : views) {
        if (view.problem && reporter_) {
            reporter_->Submit(*view.problem);
        }
    }
    ShowCameras(views);
}

void CameraImageWindow::ShowCameras(const std::vector<visualization::CameraView>& views) {
    bool same_cameras = views.size() == entries_.size();
    std::vector<Entry> entries;
    entries.reserve(views.size());
    for (std::size_t i = 0; i < views.size(); ++i) {
        const auto& view = views[i];
        Entry entry;
        entry.id = visualization::CameraId {view.stream, view.sensor_id};
        if (view.image) {
            entry.image = ToQImage(*view.image);
        }
        if (view.problem) {
            entry.problem = ProblemText(*view.problem);
        }
        same_cameras = same_cameras && entries_[i].id == entry.id;
        entries.push_back(std::move(entry));
    }
    entries_ = std::move(entries);

    // Updated in place while the cameras stay the same, so that the selection and the scroll position stay.
    const QSignalBlocker blocker(thumbnails_);
    if (!same_cameras) {
        thumbnails_->clear();
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            new QListWidgetItem(thumbnails_);  // NOLINT(cppcoreguidelines-owning-memory): the item adds itself to the list, which owns it
        }
    }
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        QListWidgetItem* item = thumbnails_->item(static_cast<int>(i));
        const Entry& entry = entries_[i];
        item->setText(ThumbnailText(views[i]));
        item->setIcon(entry.image.isNull() ? BrokenImageIcon(*style()) : ThumbnailIcon(entry.image));
    }

    int row = -1;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (selected_ && entries_[i].id == *selected_) {
            row = static_cast<int>(i);
            break;
        }
    }
    if (row < 0 && !entries_.empty()) {
        row = 0;
    }
    // A frame without cameras, e.g. a gap in a stream, keeps the choice for the following frames.
    if (row >= 0) {
        selected_ = entries_[static_cast<std::size_t>(row)].id;
    }
    thumbnails_->setCurrentRow(row);
    ShowSelected();
}

void CameraImageWindow::Clear() {
    selected_.reset();
    ShowCameras({});
}

std::optional<std::uint64_t> CameraImageWindow::SelectedCamera() const {
    const std::optional<visualization::CameraId> id = SelectedCameraId();
    return id ? std::optional<std::uint64_t>(id->sensor_id) : std::nullopt;
}

std::optional<visualization::CameraId> CameraImageWindow::SelectedCameraId() const { return entries_.empty() ? std::nullopt : selected_; }

void CameraImageWindow::SelectCamera(const std::uint64_t sensor_id) {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].id.sensor_id == sensor_id) {
            thumbnails_->setCurrentRow(static_cast<int>(i));
            return;
        }
    }
}

void CameraImageWindow::SelectCamera(const visualization::CameraId& id) {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].id == id) {
            thumbnails_->setCurrentRow(static_cast<int>(i));
            return;
        }
    }
}

std::vector<std::uint64_t> CameraImageWindow::ListedCameras() const {
    std::vector<std::uint64_t> ids;
    ids.reserve(entries_.size());
    for (const Entry& entry : entries_) {
        ids.push_back(entry.id.sensor_id);
    }
    return ids;
}

std::vector<visualization::CameraId> CameraImageWindow::ListedCameraIds() const {
    std::vector<visualization::CameraId> ids;
    ids.reserve(entries_.size());
    for (const Entry& entry : entries_) {
        ids.push_back(entry.id);
    }
    return ids;
}

QImage CameraImageWindow::ShownImage() const { return pages_->currentIndex() == kImagePage ? image_view_->Image() : QImage(); }

QString CameraImageWindow::ShownProblem() const { return pages_->currentIndex() == kProblemPage ? problem_text_->text() : QString(); }

void CameraImageWindow::closeEvent(QCloseEvent* event) {
    QWidget::closeEvent(event);
    emit Closed();
}

void CameraImageWindow::ShowSelected() {
    const Entry* selected = nullptr;
    for (const Entry& entry : entries_) {
        if (selected_ && entry.id == *selected_) {
            selected = &entry;
            break;
        }
    }
    if (selected == nullptr || selected->problem.isEmpty()) {
        image_view_->SetImage(selected == nullptr ? QImage() : selected->image);
        problem_text_->clear();
        pages_->setCurrentIndex(kImagePage);
        return;
    }
    image_view_->SetImage(QImage());
    problem_text_->setText(selected->problem);
    pages_->setCurrentIndex(kProblemPage);
}

}  // namespace vecosim::gui
