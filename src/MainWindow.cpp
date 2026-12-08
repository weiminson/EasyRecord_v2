#include "MainWindow.h"

#include "Hotkeys.h"
#include "OverlayWindow.h"
#include "PlayWindow.h"
#include "SettingsDialog.h"
#include "Shortcut.h"
#include "Util.h"

#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace er {

MainWindow::MainWindow() {
    cfg_ = loadConfig();
    setWindowTitle(QStringLiteral("EasyRecord"));
    setMinimumSize(420, 320);
    const QIcon icon(QStringLiteral(":/easyrecord-icon.png"));
    if (!icon.isNull()) setWindowIcon(icon);
    buildUi();
    restoreGeometryFromConfig();

    hotkeys_ = new GlobalHotkeys(this);
    connect(hotkeys_, &GlobalHotkeys::f7Pressed, this, &MainWindow::onF7);
    connect(hotkeys_, &GlobalHotkeys::f8Pressed, this, &MainWindow::onF8);
    hotkeys_->start();

    poll_ = new QTimer(this);
    connect(poll_, &QTimer::timeout, this, [this] {
        if (!session_.running()) return;
        if (overlay_) overlay_->setFrameCount(session_.frameCount());
        setStatus(QStringLiteral("Recording… %1 frames").arg(session_.frameCount()), QStringLiteral("#c45c4a"));
    });
}

MainWindow::~MainWindow() = default;

void MainWindow::buildUi() {
    auto* tools = menuBar()->addMenu(QStringLiteral("Tools"));
    tools->addAction(QStringLiteral("Settings"), this, &MainWindow::openSettings);
    tools->addAction(QStringLiteral("Create Desktop Shortcut"), this, &MainWindow::createShortcut);

    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(28, 22, 28, 22);
    root->setSpacing(0);

    auto* header = new QHBoxLayout;
    auto* logo = new QLabel;
    const QPixmap mark(QStringLiteral(":/easyrecord-icon.png"));
    if (!mark.isNull()) logo->setPixmap(mark.scaled(48, 48, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    auto* titles = new QVBoxLayout;
    auto* title = new QLabel(QStringLiteral("EasyRecord"));
    title->setObjectName(QStringLiteral("title"));
    auto* sub = new QLabel(QStringLiteral("Record screen · preview and save"));
    sub->setObjectName(QStringLiteral("subtitle"));
    titles->addWidget(title);
    titles->addWidget(sub);
    header->addWidget(logo);
    header->addSpacing(12);
    header->addLayout(titles);
    header->addStretch();

    auto* row = new QHBoxLayout;
    recordBtn_ = new QPushButton(QStringLiteral("Record"));
    playBtn_ = new QPushButton(QStringLiteral("Play"));
    recordBtn_->setObjectName(QStringLiteral("accent"));
    recordBtn_->setFixedHeight(52);
    playBtn_->setFixedHeight(52);
    row->addWidget(recordBtn_);
    row->addSpacing(8);
    row->addWidget(playBtn_);

    auto* hint = new QLabel(QStringLiteral("F7 open region / start · F8 stop · drag corners to snap"));
    hint->setObjectName(QStringLiteral("muted"));
    hint->setWordWrap(true);
    status_ = new QLabel(QStringLiteral("Ready"));
    status_->setObjectName(QStringLiteral("status"));
    status_->setWordWrap(true);

    root->addLayout(header);
    root->addSpacing(22);
    root->addLayout(row);
    root->addSpacing(16);
    root->addWidget(hint);
    root->addSpacing(10);
    root->addWidget(status_);
    root->addStretch();
    setCentralWidget(central);
    setAcceptDrops(true);

    connect(recordBtn_, &QPushButton::clicked, this, &MainWindow::openOverlay);
    connect(playBtn_, &QPushButton::clicked, this, [this] { openPlay(); });
}

void MainWindow::restoreGeometryFromConfig() {
    static const QRegularExpression full(QStringLiteral(R"(^(\d+)x(\d+)([+-]\d+)([+-]\d+)$)"));
    const auto match = full.match(cfg_.windowGeometry);
    int w = 480;
    int h = 380;
    if (match.hasMatch()) {
        w = std::clamp(match.captured(1).toInt(), 420, 1600);
        h = std::clamp(match.captured(2).toInt(), 320, 1200);
        const QRect desk = virtualDesktop();
        int x = std::clamp(match.captured(3).toInt(), desk.left(), std::max(desk.left(), desk.right() - 80));
        int y = std::clamp(match.captured(4).toInt(), desk.top(), std::max(desk.top(), desk.bottom() - 80));
        setGeometry(x, y, w, h);
    } else {
        resize(w, h);
    }
}

void MainWindow::setStatus(const QString& text, const QString& color) {
    status_->setText(text);
    status_->setStyleSheet(QStringLiteral("color:%1;").arg(color));
}

void MainWindow::rememberRegion() {
    if (!overlay_ || !overlay_->isVisible()) return;
    const QRect hole = overlay_->physicalHole();
    if (hole.width() >= 16 && hole.height() >= 16) {
        cfg_.recordRegion = hole;
        saveConfig(cfg_);
    }
}

void MainWindow::openOverlay() {
    if (session_.running()) {
        setStatus(QStringLiteral("Stop recording or wait for finish first"), QStringLiteral("#d4654a"));
        return;
    }
    if (play_ && play_->isBusy()) {
        setStatus(QStringLiteral("Wait for save/import to finish before recording"), QStringLiteral("#d4654a"));
        return;
    }
    if (play_) {
        play_->close();
        play_ = nullptr;
    }
    if (overlay_ && overlay_->isVisible()) {
        overlay_->raise();
        hide();
        return;
    }
    overlay_ = new OverlayWindow(cfg_.recordRegion);
    connect(overlay_, &OverlayWindow::recordRequested, this, &MainWindow::startRecording);
    connect(overlay_, &OverlayWindow::stopRequested, this, &MainWindow::stopRecording);
    connect(overlay_, &OverlayWindow::regionChanged, this, [this](const QRect& hole) {
        cfg_.recordRegion = hole;
        saveConfig(cfg_);
    });
    connect(overlay_, &OverlayWindow::closed, this, [this] {
        overlay_->deleteLater();
        overlay_ = nullptr;
        if (!session_.running() && !closing_) {
            show();
            raise();
            setStatus(QStringLiteral("Back to main menu"), QStringLiteral("#9a948a"));
        }
    });
    // Show after this click returns. Opening the frame under the cursor
    // during the click itself crashes (the click is delivered again).
    QTimer::singleShot(0, this, [this] {
        if (!overlay_) return;
        overlay_->show();
        hide();
        setStatus(QStringLiteral("Recording region open · drag corners · F7 start · F8 stop · Esc back"), QStringLiteral("#9a948a"));
    });
}

void MainWindow::openPlay(const QString& importPath) {
    if (session_.running()) {
        setStatus(QStringLiteral("Stop recording first (F8)"), QStringLiteral("#d4654a"));
        return;
    }
    if (overlay_) {
        rememberRegion();
        overlay_->close();
    }
    show();
    if (!play_) {
        play_ = new PlayWindow(cfg_);
        connect(play_, &PlayWindow::closed, this, [this] {
            if (play_) play_->deleteLater();
            play_ = nullptr;
            show();
            setStatus(QStringLiteral("Back to main menu"), QStringLiteral("#9a948a"));
        });
        connect(play_, &PlayWindow::clipSaved, this, [this](const QString& path) {
            setStatus(QStringLiteral("Saved: %1").arg(QFileInfo(path).fileName()), QStringLiteral("#6aab7a"));
        });
        connect(play_, &PlayWindow::preferencesChanged, this, [this](double rate, const QString& quality, const QString& dir) {
            cfg_.defaultPlayRate = rate;
            cfg_.videoQuality = quality;
            if (!dir.isEmpty()) cfg_.lastSaveDir = dir;
            saveConfig(cfg_);
        });
    }
    if (!importPath.isEmpty()) play_->importFile(importPath);
    else if (lastClip_) play_->setClip(lastClip_, cfg_.defaultPlayRate);
    play_->bringToFront();
    setStatus(importPath.isEmpty() ? (lastClip_ ? QStringLiteral("Play window open")
                                                : QStringLiteral("Play window open · drop a video or click Import Video"))
                                   : QStringLiteral("Importing video…"),
              QStringLiteral("#9a948a"));
}

void MainWindow::startRecording() {
    if (closing_ || stopping_ || session_.running()) return;
    if (!overlay_ || !overlay_->isVisible()) {
        openOverlay();
        return;
    }
    cfg_ = loadConfig();
    const QRect hole = overlay_->physicalHole();
    if (hole.width() < 16 || hole.height() < 16) {
        setStatus(QStringLiteral("Capture region is too small"), QStringLiteral("#d4654a"));
        return;
    }
    cfg_.recordRegion = hole;
    saveConfig(cfg_);
    overlay_->setRecording(true);
    hide();
    stopping_ = false;
    session_.start(hole, cfg_.captureFps, cfg_.recordSystemAudio, this, [this] { onCaptureFinished(); });
    poll_->start(100);
    recordBtn_->setEnabled(false);
    playBtn_->setEnabled(false);
    setStatus(QStringLiteral("Recording… stop from menu or F8"), QStringLiteral("#c45c4a"));
}

void MainWindow::stopRecording() {
    if (stopping_) return;
    if (!session_.running()) {
        if (overlay_) overlay_->setRecording(false);
        return;
    }
    stopping_ = true;
    session_.requestStop();
    if (overlay_) overlay_->setRecording(false);
    setStatus(QStringLiteral("Stopping…"), QStringLiteral("#e8a04a"));
}

void MainWindow::onCaptureFinished() {
    poll_->stop();
    stopping_ = false;
    recordBtn_->setEnabled(true);
    playBtn_->setEnabled(true);
    if (closing_) return;
    const bool limit = session_.limitReached();
    const QString error = session_.error();
    lastClip_ = session_.clip();
    if (overlay_) {
        rememberRegion();
        overlay_->close();
    }
    show();
    raise();
    if (!lastClip_ || lastClip_->empty()) {
        setStatus(error.isEmpty() ? QStringLiteral("No frames captured") : error, QStringLiteral("#d4654a"));
        return;
    }
    QString audioNote;
    if (cfg_.recordSystemAudio) {
        if (lastClip_->audio) audioNote = QStringLiteral(" · system audio");
        else {
            const QString why = session_.audioNote();
            audioNote = QStringLiteral(" · %1").arg(why.isEmpty() ? QStringLiteral("no system audio") : why);
        }
    }
    if (limit)
        setStatus(QStringLiteral("%1 · %2 frames%3")
                      .arg(error.isEmpty() ? QStringLiteral("Not enough disk space") : error)
                      .arg(lastClip_->frameCount())
                      .arg(audioNote),
                  QStringLiteral("#e8a04a"));
    else
        setStatus(QStringLiteral("Recording done · %1 frames%2").arg(lastClip_->frameCount()).arg(audioNote),
                  lastClip_->audio || !cfg_.recordSystemAudio ? QStringLiteral("#6aab7a") : QStringLiteral("#e8a04a"));
    if (cfg_.autoPreviewAfterCapture) openPlay();
}

void MainWindow::onF7() {
    if (closing_ || stopping_ || session_.running()) return;
    if (play_ && play_->isBusy()) {
        setStatus(QStringLiteral("Wait for save/import to finish before recording"), QStringLiteral("#d4654a"));
        return;
    }
    if (!overlay_ || !overlay_->isVisible()) {
        openOverlay();
        return;
    }
    startRecording();
}

void MainWindow::onF8() {
    if (session_.running() || (overlay_ && overlay_->isVisible())) stopRecording();
}

void MainWindow::openSettings() {
    SettingsDialog dialog(cfg_, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const QRect region = cfg_.recordRegion;
    const QString geometry = cfg_.windowGeometry;
    const QString last = cfg_.lastSaveDir;
    cfg_ = dialog.config();
    cfg_.recordRegion = region;
    cfg_.windowGeometry = geometry;
    cfg_.lastSaveDir = last;
    cfg_.videoFormat = cfg_.videoFormat.isEmpty() ? QStringLiteral("mp4") : cfg_.videoFormat;
    saveConfig(cfg_);
    setStatus(QStringLiteral("Settings saved"), QStringLiteral("#6aab7a"));
}

void MainWindow::createShortcut() {
    const QString path = createDesktopShortcut();
    if (path.startsWith(QLatin1String("Could")) || path.startsWith(QLatin1String("Failed"))) {
        setStatus(path, QStringLiteral("#d4654a"));
        QMessageBox::critical(this, QStringLiteral("Shortcut"), path);
        return;
    }
    setStatus(QStringLiteral("Desktop shortcut created"), QStringLiteral("#6aab7a"));
    QMessageBox::information(this, QStringLiteral("Shortcut"), QStringLiteral("Created on desktop:\n%1").arg(path));
}

void MainWindow::closeEvent(QCloseEvent* event) {
    closing_ = true;
    if (hotkeys_) hotkeys_->stop();
    poll_->stop();
    session_.requestStop();
    const QRect g = geometry();
    const auto coord = [](int v) {
        return v < 0 ? QString::number(v) : QLatin1Char('+') + QString::number(v);
    };
    cfg_.windowGeometry = QString::number(g.width()) + QLatin1Char('x') + QString::number(g.height()) + coord(g.x()) + coord(g.y());
    rememberRegion();
    if (overlay_) overlay_->close();
    saveConfig(cfg_);
    QMainWindow::closeEvent(event);
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event) {
    for (const QUrl& url : event->mimeData()->urls()) {
        const QString path = url.toLocalFile();
        if (isVideoFile(path)) {
            if (session_.running()) {
                setStatus(QStringLiteral("Stop recording first (F8)"), QStringLiteral("#d4654a"));
                return;
            }
            openPlay(path);
            return;
        }
    }
    QMessageBox::warning(this, QStringLiteral("Notice"), QStringLiteral("No video file detected.\nDrop mp4 / mov / mkv etc."));
}

}  // namespace er
