#include "PlayWindow.h"

#include "Media.h"
#include "ProgressDialog.h"
#include "TimelineWidget.h"
#include "Util.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <thread>

namespace er {

class PreviewCanvas final : public QWidget {
public:
    explicit PreviewCanvas(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumHeight(180);
        setCursor(Qt::PointingHandCursor);
        setAutoFillBackground(false);
    }
    std::function<void()> onClick;
    void setImage(const QImage& image) {
        image_ = image;
        message_.clear();
        update();
    }
    void setMessage(const QString& message) {
        image_ = QImage();
        message_ = message;
        update();
    }
    void setPlayHint(bool show) {
        if (playHint_ == show) return;
        playHint_ = show;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(QStringLiteral("#0e0f11")));
        if (!image_.isNull()) {
            const QRect imageRect((width() - image_.width()) / 2, (height() - image_.height()) / 2, image_.width(), image_.height());
            p.drawImage(imageRect.topLeft(), image_);
            if (playHint_) drawPlayHint(p, imageRect);
        } else {
            p.setPen(QColor(QStringLiteral("#9a948a")));
            p.drawText(rect().adjusted(24, 12, -24, -12), Qt::AlignCenter | Qt::TextWordWrap, message_);
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && onClick) onClick();
    }

private:
    static void drawPlayHint(QPainter& p, const QRect& imageRect) {
        const int diameter = std::clamp(static_cast<int>(std::min(imageRect.width(), imageRect.height()) * 0.30), 56, 128);
        const QPointF center = imageRect.center();
        const qreal radius = diameter / 2.0;
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);

        QRadialGradient halo(center, radius + 14);
        halo.setColorAt(0.0, QColor(0, 0, 0, 0));
        halo.setColorAt(0.72, QColor(0, 0, 0, 0));
        halo.setColorAt(0.88, QColor(0, 0, 0, 110));
        halo.setColorAt(1.0, QColor(0, 0, 0, 0));
        p.setBrush(halo);
        p.drawEllipse(center, radius + 14, radius + 14);

        QPen edge(QColor(26, 28, 30));
        edge.setWidthF(std::max(2.5, diameter * 0.07));
        edge.setJoinStyle(Qt::MiterJoin);
        p.setPen(edge);
        p.setBrush(QColor(255, 255, 255, 210));
        p.drawEllipse(center, radius, radius);

        const qreal arm = diameter * 0.18;
        const qreal tx = center.x() + diameter * 0.04;
        const qreal ty = center.y();
        QPolygonF triangle;
        triangle << QPointF(tx - arm * 0.72, ty - arm * 1.08)
                 << QPointF(tx - arm * 0.72, ty + arm * 1.08)
                 << QPointF(tx + arm * 1.08, ty);
        p.setBrush(QColor(255, 255, 255, 250));
        p.drawPolygon(triangle);
    }

    QImage image_;
    QString message_;
    bool playHint_ = false;
};

PlayWindow::PlayWindow(Config config, QWidget* parent) : QMainWindow(parent), config_(std::move(config)) {
    rate_ = std::max(0.01, config_.defaultPlayRate);
    setWindowTitle(QStringLiteral("Play"));
    resize(960, 820);
    setMinimumSize(780, 640);
    setAcceptDrops(true);
    if (QIcon::hasThemeIcon(QStringLiteral("easyrecord")) || true) {
        const QIcon icon(QStringLiteral(":/easyrecord-icon.png"));
        if (!icon.isNull()) setWindowIcon(icon);
    }
    buildUi();
    playTimer_ = new QTimer(this);
    connect(playTimer_, &QTimer::timeout, this, &PlayWindow::onPlayTick);
    QTimer::singleShot(0, this, [this] {
        if (!clip_ || clip_->empty()) view_->setMessage(QStringLiteral("Drop a video here\nor click Import Video"));
        bringToFront();
    });
}

void PlayWindow::buildUi() {
    auto* central = new QWidget(this);
    central->setObjectName(QStringLiteral("playRoot"));
    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(6);

    auto* titleRow = new QHBoxLayout;
    auto* title = new QLabel(QStringLiteral("Play"));
    title->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 600;"));
    importBtn_ = new QPushButton(QStringLiteral("Import Video"));
    importBtn_->setFixedSize(120, 32);
    titleRow->addWidget(title);
    titleRow->addStretch();
    titleRow->addWidget(importBtn_);
    meta_ = new QLabel(QStringLiteral("Drop a video, or click Import Video"));
    meta_->setObjectName(QStringLiteral("muted"));
    meta_->setWordWrap(true);

    auto* panel = new QFrame;
    panel->setObjectName(QStringLiteral("panel"));
    auto* panelLay = new QVBoxLayout(panel);
    view_ = new PreviewCanvas;
    view_->onClick = [this] { togglePlay(); };
    hint_ = new QLabel(QStringLiteral("Drop a video, or click Import Video"));
    hint_->setObjectName(QStringLiteral("muted"));
    hint_->setAlignment(Qt::AlignCenter);
    panelLay->addWidget(view_, 1);
    panelLay->addWidget(hint_);

    auto* transport = new QHBoxLayout;
    playBtn_ = new QPushButton(QStringLiteral("Play"));
    playBtn_->setFixedSize(72, 32);
    posLabel_ = new QLabel(QStringLiteral("0.0s / 0.0s"));
    posLabel_->setObjectName(QStringLiteral("muted"));
    transport->addWidget(playBtn_);
    transport->addWidget(posLabel_);
    transport->addStretch();

    auto* clipFrame = new QFrame;
    clipFrame->setObjectName(QStringLiteral("panel"));
    auto* clipLay = new QVBoxLayout(clipFrame);
    auto* clipHead = new QHBoxLayout;
    auto* clipTitle = new QLabel(QStringLiteral("Timeline trim"));
    clipTitle->setStyleSheet(QStringLiteral("font-weight: 600;"));
    clipInfo_ = new QLabel(QStringLiteral("No frames"));
    clipInfo_->setObjectName(QStringLiteral("muted"));
    clipHead->addWidget(clipTitle);
    clipHead->addStretch();
    clipHead->addWidget(clipInfo_);
    timeline_ = new TimelineWidget;
    auto* presets = new QHBoxLayout;
    auto addClipBtn = [&](const QString& text, auto slot) {
        auto* b = new QPushButton(text);
        b->setObjectName(QStringLiteral("tiny"));
        b->setFixedHeight(26);
        connect(b, &QPushButton::clicked, this, slot);
        presets->addWidget(b);
        clipButtons_.push_back(b);
    };
    addClipBtn(QStringLiteral("Full"), [this] {
        clipStart_ = 0;
        clipEnd_ = clip_ ? clip_->frameCount() : 0;
        timeline_->setRange(clipStart_, clipEnd_, 0);
        showFrame(0, true);
        refreshMeta();
    });
    addClipBtn(QStringLiteral("In=here"), [this] {
        if (!clip_) return;
        clipStart_ = std::clamp(index_, 0, std::max(0, clipEnd_ - 1));
        timeline_->setRange(clipStart_, clipEnd_, index_);
        refreshMeta();
    });
    addClipBtn(QStringLiteral("Out=here"), [this] {
        if (!clip_) return;
        clipEnd_ = std::clamp(index_ + 1, clipStart_ + 1, clip_->frameCount());
        timeline_->setRange(clipStart_, clipEnd_, index_);
        refreshMeta();
    });
    addClipBtn(QStringLiteral("Preview clip"), [this] {
        playing_ = false;
        playBtn_->setText(QStringLiteral("Play"));
        index_ = clipStart_;
        showFrame(clipStart_, true);
        togglePlay();
    });
    presets->addStretch();
    clipLay->addLayout(clipHead);
    clipLay->addWidget(timeline_);
    clipLay->addLayout(presets);

    auto* rateFrame = new QFrame;
    rateFrame->setObjectName(QStringLiteral("panel"));
    auto* rateLay = new QHBoxLayout(rateFrame);
    auto* rateLabel = new QLabel(QStringLiteral("Play rate"));
    rateLabel->setObjectName(QStringLiteral("muted"));
    rateEdit_ = new QLineEdit(rateTag(rate_).chopped(1));
    rateEdit_->setFixedWidth(64);
    rateEdit_->setAlignment(Qt::AlignCenter);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFixedHeight(40);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* rateHost = new QWidget;
    auto* rateRow = new QHBoxLayout(rateHost);
    rateRow->setContentsMargins(0, 0, 0, 0);
    const double presetsRate[] = {0.125, 0.25, 0.5, 1, 2, 4, 8, 16, 32, 64, 128};
    for (double value : presetsRate) {
        auto* b = new QPushButton(rateTag(value));
        b->setObjectName(QStringLiteral("tiny"));
        b->setFixedHeight(28);
        connect(b, &QPushButton::clicked, this, [this, value] { applyRate(value); });
        rateRow->addWidget(b);
    }
    scroll->setWidget(rateHost);
    fpsLabel_ = new QLabel;
    fpsLabel_->setObjectName(QStringLiteral("muted"));
    rateLay->addWidget(rateLabel);
    rateLay->addWidget(rateEdit_);
    rateLay->addWidget(scroll, 1);
    rateLay->addWidget(fpsLabel_);

    auto* pathFrame = new QFrame;
    pathFrame->setObjectName(QStringLiteral("panel"));
    auto* pathLay = new QVBoxLayout(pathFrame);
    auto* pathRow = new QHBoxLayout;
    auto* saveTo = new QLabel(QStringLiteral("Save to"));
    saveTo->setObjectName(QStringLiteral("muted"));
    saveTo->setFixedWidth(56);
    pathEdit_ = new QLineEdit;
    auto* browse = new QPushButton(QStringLiteral("Browse"));
    browse->setFixedSize(72, 30);
    pathRow->addWidget(saveTo);
    pathRow->addWidget(pathEdit_, 1);
    pathRow->addWidget(browse);
    auto* fmtRow = new QHBoxLayout;
    auto* fmtLabel = new QLabel(QStringLiteral("Format"));
    fmtLabel->setObjectName(QStringLiteral("muted"));
    fmtLabel->setFixedWidth(56);
    formatBox_ = new QComboBox;
    formatBox_->addItems({QStringLiteral("mp4"), QStringLiteral("gif")});
    formatBox_->setFixedWidth(100);
    auto* qLabel = new QLabel(QStringLiteral("Quality"));
    qLabel->setObjectName(QStringLiteral("muted"));
    qualityBox_ = new QComboBox;
    qualityBox_->addItems({QStringLiteral("Low"), QStringLiteral("Medium"), QStringLiteral("High")});
    qualityBox_->setCurrentText(qualityLabel(config_.videoQuality));
    qualityBox_->setFixedWidth(100);
    fmtRow->addWidget(fmtLabel);
    fmtRow->addWidget(formatBox_);
    fmtRow->addSpacing(12);
    fmtRow->addWidget(qLabel);
    fmtRow->addWidget(qualityBox_);
    fmtRow->addStretch();
    pathLay->addLayout(pathRow);
    pathLay->addLayout(fmtRow);

    auto* bottom = new QHBoxLayout;
    status_ = new QLabel(QStringLiteral("Ready"));
    status_->setObjectName(QStringLiteral("status"));
    saveBtn_ = new QPushButton(QStringLiteral("Save"));
    saveBtn_->setObjectName(QStringLiteral("save"));
    saveBtn_->setFixedSize(120, 40);
    bottom->addWidget(status_, 1);
    bottom->addWidget(saveBtn_);

    root->addLayout(titleRow);
    root->addWidget(meta_);
    root->addWidget(panel, 1);
    root->addLayout(transport);
    root->addWidget(clipFrame);
    root->addWidget(rateFrame);
    root->addWidget(pathFrame);
    root->addLayout(bottom);
    setCentralWidget(central);

    connect(importBtn_, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("Import Video"), config_.lastSaveDir,
            QStringLiteral("Video (*.mp4 *.mov *.mkv *.avi *.webm *.m4v *.wmv *.flv *.mpeg *.mpg *.ts *.gif);;All files (*.*)"));
        if (!path.isEmpty()) importFile(path);
    });
    connect(playBtn_, &QPushButton::clicked, this, &PlayWindow::togglePlay);
    connect(saveBtn_, &QPushButton::clicked, this, &PlayWindow::saveClip);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString ext = formatBox_->currentText();
        const QString picked = QFileDialog::getSaveFileName(this, QStringLiteral("Choose save path"), pathEdit_->text(),
                                                            QStringLiteral("MP4 (*.mp4);;GIF (*.gif)"));
        if (picked.isEmpty()) return;
        pathEdit_->setText(picked);
        const QString suf = QFileInfo(picked).suffix().toLower();
        if (suf == QLatin1String("mp4") || suf == QLatin1String("gif")) formatBox_->setCurrentText(suf);
        config_.lastSaveDir = QFileInfo(pathEdit_->text()).absolutePath();
        emit preferencesChanged(rate_, config_.videoQuality, config_.lastSaveDir);
        saveClip();
    });
    connect(rateEdit_, &QLineEdit::editingFinished, this, [this] {
        bool ok = false;
        const double value = rateEdit_->text().trimmed().remove(QLatin1Char('x')).remove(QChar(0x00d7)).toDouble(&ok);
        if (!ok || value <= 0 || value > 1000) {
            rateEdit_->setText(rateTag(rate_).chopped(1));
            return;
        }
        applyRate(value);
    });
    connect(formatBox_, &QComboBox::currentTextChanged, this, [this](const QString& fmt) {
        QString path = pathEdit_->text().trimmed();
        if (!path.isEmpty()) {
            QFileInfo fi(path);
            pathEdit_->setText(fi.dir().filePath(fi.completeBaseName() + QLatin1Char('.') + fmt));
        }
        qualityBox_->setEnabled(fmt == QLatin1String("mp4"));
    });
    connect(qualityBox_, &QComboBox::currentTextChanged, this, [this](const QString& label) {
        config_.videoQuality = label.toLower();
        emit preferencesChanged(rate_, config_.videoQuality, config_.lastSaveDir);
    });
    connect(timeline_, &TimelineWidget::rangeChanged, this, [this](int start, int end) {
        if (playing_) {
            playing_ = false;
            playBtn_->setText(QStringLiteral("Play"));
        }
        clipStart_ = start;
        clipEnd_ = end;
        refreshMeta();
        syncPlayHint();
    });
    connect(timeline_, &TimelineWidget::seeked, this, [this](int index) {
        if (playing_) {
            playing_ = false;
            playBtn_->setText(QStringLiteral("Play"));
        }
        showFrame(index, true);
    });
    playBtn_->setEnabled(false);
    saveBtn_->setEnabled(false);
    for (auto* b : clipButtons_) b->setEnabled(false);
    timeline_->setInteractive(false);
}

void PlayWindow::setClip(const ClipPtr& clip, double playRate) {
    playing_ = false;
    playTimer_->stop();
    playBtn_->setText(QStringLiteral("Play"));
    clip_ = clip;
    if (playRate > 0) rate_ = playRate;
    rateEdit_->setText(rateTag(rate_).chopped(1));
    index_ = 0;
    clipStart_ = 0;
    clipEnd_ = clip_ ? clip_->frameCount() : 0;
    const bool video = clip_ && clip_->frameCount() > 0;
    playBtn_->setEnabled(video && clip_->frameCount() > 1);
    saveBtn_->setEnabled(video);
    for (auto* b : clipButtons_) b->setEnabled(video && clip_->frameCount() > 1);
    timeline_->setClip(clip_);
    timeline_->setInteractive(video && clip_->frameCount() > 1);
    if (pathEdit_->text().trimmed().isEmpty() || pathEdit_->text().contains(QStringLiteral("rec_")))
        pathEdit_->setText(defaultSavePath(config_, rate_, formatBox_->currentText()));
    updatePathSuffix();
    hint_->setText(video ? QStringLiteral("Click to play / pause · drag timeline handles to trim")
                         : QStringLiteral("Drop a video, or click Import Video"));
    status_->setText(QStringLiteral("Preview updated"));
    status_->setStyleSheet(QStringLiteral("color:#6aab7a;"));
    refreshMeta();
    if (video) showFrame(0, true);
    else view_->setMessage(QStringLiteral("Drop a video here\nor click Import Video"));
}

void PlayWindow::showFrame(int index, bool smooth) {
    if (!clip_ || clip_->empty()) return;
    index = std::clamp(index, 0, clip_->frameCount() - 1);
    index_ = index;
    QImage src(clip_->frame(index), clip_->width, clip_->height, clip_->stride, QImage::Format_RGB32);
    const QSize fitted = src.size().scaled(view_->size() - QSize(12, 12), Qt::KeepAspectRatio);
    const QImage shown = fitted.isEmpty() ? src.copy()
                                           : src.scaled(fitted, Qt::KeepAspectRatio,
                                                        smooth ? Qt::SmoothTransformation : Qt::FastTransformation);
    view_->setImage(shown);
    const double fps = playbackFps(clip_->fps, rate_);
    const int a = clipStart_;
    const int b = std::max(clipStart_ + 1, clipEnd_);
    const double t = fps > 0 ? (index - a) / fps : 0;
    const double total = fps > 0 ? (b - a) / fps : 0;
    timeline_->setIndex(index);
    updateTimelineClock(t, total, index);
    syncPlayHint();
}

void PlayWindow::updateTimelineClock(double seconds, double total, int frame) {
    seconds = std::clamp(seconds, 0.0, std::max(0.0, total));
    timeline_->setClock(seconds, total);
    posLabel_->setText(QStringLiteral("%1 / %2  ·  frame %3  ·  %4")
                           .arg(formatPlayTime(seconds), formatPlayTime(total))
                           .arg(frame)
                           .arg(rateTag(rate_)));
}

void PlayWindow::syncPlayHint() {
    const bool show = !playing_ && !busy_ && clip_ && clip_->frameCount() > 1;
    view_->setPlayHint(show);
}

void PlayWindow::togglePlay() {
    if (!clip_ || clip_->frameCount() <= 1 || busy_) return;
    if (playing_) {
        playing_ = false;
        playBtn_->setText(QStringLiteral("Play"));
        showFrame(index_, true);
        return;
    }
    const int last = std::max(clipStart_, clipEnd_ - 1);
    if (index_ < clipStart_ || index_ >= last) {
        index_ = clipStart_;
        showFrame(index_, true);
    }
    playOriginMs_ = QDateTime::currentMSecsSinceEpoch();
    playOriginIndex_ = index_;
    playing_ = true;
    playBtn_->setText(QStringLiteral("Pause"));
    syncPlayHint();
    playTimer_->start(16);
}

void PlayWindow::onPlayTick() {
    if (!playing_ || !clip_) return;
    const double fps = playbackFps(clip_->fps, rate_);
    const double elapsed = (QDateTime::currentMSecsSinceEpoch() - playOriginMs_) / 1000.0;
    const double exact = playOriginIndex_ + elapsed * fps;
    const int idx = static_cast<int>(exact);
    if (idx >= clipEnd_) {
        playing_ = false;
        playTimer_->stop();
        playBtn_->setText(QStringLiteral("Play"));
        showFrame(std::max(clipStart_, clipEnd_ - 1), true);
        return;
    }
    if (idx != index_) showFrame(idx, false);
    const int span = std::max(0, clipEnd_ - clipStart_);
    const double total = fps > 0 ? span / fps : 0;
    const double shown = fps > 0 ? (exact - clipStart_) / fps : 0;
    updateTimelineClock(shown, total, index_);
}

void PlayWindow::applyRate(double rate) {
    rate_ = std::clamp(rate, 0.01, 1000.0);
    rateEdit_->setText(rateTag(rate_).chopped(1));
    if (playing_) {
        playOriginMs_ = QDateTime::currentMSecsSinceEpoch();
        playOriginIndex_ = index_;
    }
    updatePathSuffix();
    refreshMeta();
    if (clip_ && !clip_->empty()) showFrame(index_, !playing_);
    emit preferencesChanged(rate_, config_.videoQuality, config_.lastSaveDir);
}

void PlayWindow::updatePathSuffix() {
    const QString path = pathEdit_->text().trimmed();
    if (!path.isEmpty()) pathEdit_->setText(withRateSuffix(path, rate_));
}

void PlayWindow::refreshMeta() {
    if (!clip_ || clip_->empty()) {
        meta_->setText(QStringLiteral("Drop a video, or click Import Video"));
        clipInfo_->setText(QStringLiteral("No frames"));
        fpsLabel_->setText(QString());
        return;
    }
    const int n = std::max(0, clipEnd_ - clipStart_);
    const double fps = playbackFps(clip_->fps, rate_);
    const double dur = fps > 0 ? n / fps : 0;
    const double full = fps > 0 ? clip_->frameCount() / fps : 0;
    meta_->setText(QStringLiteral("Full %1 frames / %2s  ·  clip %3 frames / %4s  ·  source %5 fps  ·  %6 → %7 fps")
                       .arg(clip_->frameCount())
                       .arg(full, 0, 'f', 2)
                       .arg(n)
                       .arg(dur, 0, 'f', 2)
                       .arg(clip_->fps, 0, 'f', 1)
                       .arg(rateTag(rate_))
                       .arg(fps, 0, 'f', 1));
    if (clip_->audio) meta_->setText(meta_->text() + QStringLiteral("  ·  system audio"));
    clipInfo_->setText(QStringLiteral("In %1 · Out %2 · %3 frames / %4s (at current rate)")
                           .arg(clipStart_)
                           .arg(clipEnd_)
                           .arg(n)
                           .arg(dur, 0, 'f', 2));
    fpsLabel_->setText(QStringLiteral("Preview %1 fps").arg(fps, 0, 'f', 1));
}

void PlayWindow::setBusy(bool busy, const QString& waitLabel) {
    busy_ = busy;
    playBtn_->setEnabled(!busy && clip_ && clip_->frameCount() > 1);
    saveBtn_->setEnabled(!busy && clip_ && !clip_->empty());
    saveBtn_->setText(busy ? waitLabel : QStringLiteral("Save"));
    importBtn_->setEnabled(!busy);
    const bool clipOn = !busy && clip_ && clip_->frameCount() > 1;
    for (auto* b : clipButtons_) b->setEnabled(clipOn);
    timeline_->setInteractive(clipOn);
    syncPlayHint();
}

void PlayWindow::bringToFront() {
    show();
    raise();
    activateWindow();
    setWindowFlag(Qt::WindowStaysOnTopHint, true);
    show();
    QTimer::singleShot(250, this, [this] {
        setWindowFlag(Qt::WindowStaysOnTopHint, false);
        show();
    });
}

void PlayWindow::importFile(const QString& path) {
    if (busy_) {
        QMessageBox::information(this, QStringLiteral("Notice"), QStringLiteral("Wait for the current task to finish."));
        return;
    }
    if (!isVideoFile(path)) {
        QMessageBox::warning(this, QStringLiteral("Notice"), QStringLiteral("No video file detected.\nDrop mp4 / mov / mkv etc."));
        return;
    }
    playing_ = false;
    playTimer_->stop();
    setBusy(true, QStringLiteral("Importing…"));
    status_->setText(QStringLiteral("Importing video…"));
    status_->setStyleSheet(QStringLiteral("color:#e8a04a;"));
    auto* dialog = new ProgressDialog(this, QStringLiteral("Import Video"),
                                      QStringLiteral("Decoding video — close or Cancel to abort"),
                                      QFileInfo(path).fileName(), true);
    progress_ = dialog;
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    connect(dialog, &ProgressDialog::cancelRequested, this, [cancel] { cancel->store(true); });
    dialog->show();
    QPointer<PlayWindow> self(this);
    std::thread([self, path, config = config_, cancel, dialog] {
        QString error;
        ImportRequest req;
        req.path = path;
        req.config = config;
        ClipPtr clip = importVideo(req, [self](int done, int total, const QString& stage) {
            QMetaObject::invokeMethod(qApp, [self, done, total, stage] {
                if (self && self->progress_) self->progress_->setProgress(done, total, stage);
            }, Qt::QueuedConnection);
        }, cancel.get(), &error);
        const bool wasCancelled = cancel->load() || error == QLatin1String("Import cancelled");
        QMetaObject::invokeMethod(qApp, [self, clip, error, wasCancelled] {
            if (self) self->finishImport(clip, error, wasCancelled);
        }, Qt::QueuedConnection);
        Q_UNUSED(dialog);
    }).detach();
}

void PlayWindow::finishImport(const ClipPtr& clip, const QString& error, bool cancelled) {
    if (progress_) {
        progress_->finish();
        progress_->deleteLater();
        progress_ = nullptr;
    }
    setBusy(false, QString());
    if (cancelled) {
        status_->setText(QStringLiteral("Import incomplete, please try again"));
        status_->setStyleSheet(QStringLiteral("color:#d4654a;"));
        QMessageBox::warning(this, QStringLiteral("Import incomplete"), QStringLiteral("Import incomplete, please try again"));
        return;
    }
    if (!clip || !error.isEmpty()) {
        status_->setText(QStringLiteral("Import failed"));
        status_->setStyleSheet(QStringLiteral("color:#d4654a;"));
        QMessageBox::critical(this, QStringLiteral("Import failed"), error.isEmpty() ? QStringLiteral("No result") : error);
        return;
    }
    setClip(clip, rate_);
    status_->setText(QStringLiteral("Imported %1 frames").arg(clip->frameCount()));
    status_->setStyleSheet(QStringLiteral("color:#6aab7a;"));
}

void PlayWindow::saveClip() {
    if (busy_ || !clip_ || clip_->empty()) return;
    bool ok = false;
    const double typed = rateEdit_->text().trimmed().remove(QLatin1Char('x')).toDouble(&ok);
    if (ok && typed > 0 && typed <= 1000) applyRate(typed);
    QString path = pathEdit_->text().trimmed();
    if (path.isEmpty()) {
        QMessageBox::critical(this, QStringLiteral("Invalid path"), QStringLiteral("Enter a save path."));
        return;
    }
    const QString fmt = formatBox_->currentText();
    QFileInfo fi(path);
    if (fi.suffix().toLower() != fmt) path = fi.dir().filePath(fi.completeBaseName() + QLatin1Char('.') + fmt);
    pathEdit_->setText(path);
    QDir().mkpath(QFileInfo(path).absolutePath());
    playing_ = false;
    playTimer_->stop();
    playBtn_->setText(QStringLiteral("Play"));
    setBusy(true, QStringLiteral("Saving…"));
    status_->setText(QStringLiteral("Saving, please wait…"));
    status_->setStyleSheet(QStringLiteral("color:#e8a04a;"));
    auto* dialog = new ProgressDialog(this, QStringLiteral("Saving"),
                                      QStringLiteral("Generating video — do not close this window"),
                                      QFileInfo(path).fileName(), false);
    progress_ = dialog;
    dialog->show();
    dialog->raise();
    dialog->activateWindow();

    EncodeRequest req;
    req.clip = clip_;
    req.begin = clipStart_;
    req.end = std::max(clipStart_ + 1, clipEnd_);
    req.playRate = rate_;
    req.path = path;
    req.format = fmt;
    req.quality = qualityBox_->currentText().toLower();
    req.config = config_;
    QPointer<PlayWindow> self(this);
    std::thread([self, req] {
        const QString error = encodeClip(req, [self](int done, int total, const QString& stage) {
            QMetaObject::invokeMethod(qApp, [self, done, total, stage] {
                if (self && self->progress_) self->progress_->setProgress(done, total, stage);
            }, Qt::QueuedConnection);
        });
        QMetaObject::invokeMethod(qApp, [self, error, path = req.path] {
            if (self) self->finishSave(error, path);
        }, Qt::QueuedConnection);
    }).detach();
}

void PlayWindow::finishSave(const QString& error, const QString& path) {
    if (progress_) {
        progress_->finish();
        progress_->deleteLater();
        progress_ = nullptr;
    }
    setBusy(false, QString());
    if (!error.isEmpty()) {
        status_->setText(QStringLiteral("Save failed"));
        status_->setStyleSheet(QStringLiteral("color:#d4654a;"));
        QMessageBox::critical(this, QStringLiteral("Save failed"), error);
        return;
    }
    const qint64 kb = std::max<qint64>(1, QFileInfo(path).size() / 1024);
    status_->setText(QStringLiteral("Saved: %1  (%2 KB)").arg(QFileInfo(path).fileName()).arg(kb));
    status_->setStyleSheet(QStringLiteral("color:#6aab7a;"));
    config_.lastSaveDir = QFileInfo(path).absolutePath();
    config_.defaultPlayRate = rate_;
    config_.videoQuality = qualityBox_->currentText().toLower();
    emit preferencesChanged(rate_, config_.videoQuality, config_.lastSaveDir);
    emit clipSaved(path);
}

void PlayWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void PlayWindow::dropEvent(QDropEvent* event) {
    for (const QUrl& url : event->mimeData()->urls()) {
        const QString path = url.toLocalFile();
        if (isVideoFile(path)) {
            importFile(path);
            return;
        }
    }
    QMessageBox::warning(this, QStringLiteral("Notice"), QStringLiteral("No video file detected.\nDrop mp4 / mov / mkv etc."));
}

void PlayWindow::closeEvent(QCloseEvent* event) {
    if (busy_) {
        event->ignore();
        return;
    }
    playing_ = false;
    emit closed();
    QMainWindow::closeEvent(event);
}

}  // namespace er
