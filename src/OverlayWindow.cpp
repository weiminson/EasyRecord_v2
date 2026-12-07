#include "OverlayWindow.h"

#include "Capture.h"
#include "Util.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QShowEvent>
#include <QTimer>

#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace er {
namespace {

QVector<int> edgeList(bool horizontal) {
    QVector<int> edges;
    for (QScreen* screen : QGuiApplication::screens()) {
        const QRect g = screen->geometry();
        if (horizontal) {
            edges << g.left() << g.left() + g.width();
        } else {
            edges << g.top() << g.top() + g.height();
        }
    }
    return edges;
}

int snapValue(int value, const QVector<int>& lines, int dist) {
    int best = value;
    int bestD = dist + 1;
    for (int line : lines) {
        const int d = std::abs(value - line);
        if (d <= dist && d < bestD) {
            bestD = d;
            best = line;
        }
    }
    return best;
}

}  // namespace

OverlayWindow::OverlayWindow(const QRect& physicalHole) : QWidget(nullptr), targetPhysical_(physicalHole) {
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAutoFillBackground(false);
    setMouseTracking(true);
    setMinimumSize(kMinW + 2 * kBorder, kMinH + kToolbar + 2 * kBorder);

    toolbar_ = new QWidget(this);
    toolbar_->setFixedHeight(kToolbar);
    toolbar_->setStyleSheet(QStringLiteral("background: #1a1c1e;"));
    toolbar_->installEventFilter(this);
    auto* bar = new QHBoxLayout(toolbar_);
    bar->setContentsMargins(8, 6, 8, 6);
    bar->setSpacing(4);

    recordBtn_ = new QPushButton(QStringLiteral("● Record F7"), toolbar_);
    stopBtn_ = new QPushButton(QStringLiteral("■ Stop F8"), toolbar_);
    closeBtn_ = new QPushButton(QStringLiteral("✕"), toolbar_);
    hint_ = new QLabel(QStringLiteral("Drag corners · snap near edges"), toolbar_);
    live_ = new QLabel(QStringLiteral("● REC"), toolbar_);
    timeLabel_ = new QLabel(QStringLiteral("00:00"), toolbar_);
    framesLabel_ = new QLabel(QStringLiteral("0 frames"), toolbar_);
    recordBtn_->setStyleSheet(QStringLiteral("background:#e8a04a; color:#1a1c1e; font-weight:600; border-radius:4px; padding:4px 8px;"));
    stopBtn_->setStyleSheet(QStringLiteral("background:#2c3036; color:#f0ebe3; font-weight:600; border-radius:4px; padding:4px 8px;"));
    closeBtn_->setFixedWidth(28);
    closeBtn_->setStyleSheet(QStringLiteral("background:transparent; color:#9a948a; font-weight:700;"));
    hint_->setStyleSheet(QStringLiteral("color:#9a948a; background:transparent;"));
    live_->setStyleSheet(QStringLiteral("color:#c45c4a; font-weight:700; background:transparent;"));
    timeLabel_->setStyleSheet(QStringLiteral("color:#f0ebe3; font-family: Consolas; font-weight:700; background:transparent;"));
    framesLabel_->setStyleSheet(QStringLiteral("color:#9a948a; background:transparent;"));
    live_->hide();
    timeLabel_->hide();
    framesLabel_->hide();
    stopBtn_->setEnabled(false);
    bar->addWidget(recordBtn_);
    bar->addWidget(stopBtn_);
    bar->addWidget(live_);
    bar->addWidget(timeLabel_);
    bar->addWidget(framesLabel_);
    bar->addWidget(hint_, 1);
    bar->addWidget(closeBtn_);

    connect(recordBtn_, &QPushButton::clicked, this, &OverlayWindow::recordRequested);
    connect(stopBtn_, &QPushButton::clicked, this, &OverlayWindow::stopRequested);
    connect(closeBtn_, &QPushButton::clicked, this, &QWidget::close);

    clock_ = new QTimer(this);
    connect(clock_, &QTimer::timeout, this, &OverlayWindow::refreshClock);

    const QRect desk = virtualDesktop();
    int holeW = std::clamp(desk.width() * 45 / 100, 320, 960);
    int holeH = std::clamp(desk.height() * 45 / 100, 200, 540);
    resize(holeW + 2 * kBorder, holeH + kToolbar + 2 * kBorder);
    move(desk.center() - QPoint(width() / 2, height() / 2));
}

QRect OverlayWindow::holeLocal() const {
    return QRect(kBorder, kToolbar + kBorder, std::max(1, width() - 2 * kBorder),
                 std::max(1, height() - kToolbar - 2 * kBorder));
}

QRect OverlayWindow::physicalHole() const {
    HWND hwnd = reinterpret_cast<HWND>(winId());
    RECT wr{};
    GetWindowRect(hwnd, &wr);
    const qreal dpr = std::max(1.0, devicePixelRatioF());
    const int b = qRound(kBorder * dpr);
    const int t = qRound(kToolbar * dpr);
    const int left = static_cast<int>(wr.left) + b;
    const int top = static_cast<int>(wr.top) + t + b;
    const int width = std::max(1, static_cast<int>(wr.right - wr.left) - 2 * b);
    const int height = std::max(1, static_cast<int>(wr.bottom - wr.top) - t - 2 * b);
    return QRect(left, top, width, height);
}

void OverlayWindow::setRecording(bool recording) {
    recording_ = recording;
    recordBtn_->setVisible(!recording);
    hint_->setVisible(!recording);
    closeBtn_->setVisible(!recording);
    live_->setVisible(recording);
    timeLabel_->setVisible(recording);
    framesLabel_->setVisible(recording);
    stopBtn_->setEnabled(recording);
    stopBtn_->setStyleSheet(recording
                                ? QStringLiteral("background:#c45c4a; color:#f0ebe3; font-weight:600; border-radius:4px; padding:4px 8px;")
                                : QStringLiteral("background:#2c3036; color:#f0ebe3; font-weight:600; border-radius:4px; padding:4px 8px;"));
    if (recording) {
        recStartedMs_ = QDateTime::currentMSecsSinceEpoch();
        framesLabel_->setText(QStringLiteral("0 frames"));
        clock_->start(200);
        raise();
    } else {
        clock_->stop();
        hideLoupe();
    }
    update();
}

void OverlayWindow::setFrameCount(int count) {
    if (!recording_) return;
    framesLabel_->setText(QStringLiteral("%1 frames").arg(count));
}

void OverlayWindow::refreshClock() {
    if (!recording_) return;
    const double sec = (QDateTime::currentMSecsSinceEpoch() - recStartedMs_) / 1000.0;
    timeLabel_->setText(formatElapsed(sec));
    live_->setStyleSheet((static_cast<int>(sec * 2) % 2 == 0)
                             ? QStringLiteral("color:#c45c4a; font-weight:700; background:transparent;")
                             : QStringLiteral("color:#9a948a; font-weight:700; background:transparent;"));
}

void OverlayWindow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const QRect hole = holeLocal();
    const QRect frame = hole.adjusted(-kBorder, -kBorder, kBorder, kBorder);
    const QColor color = recording_ ? QColor(QStringLiteral("#c45c4a")) : QColor(QStringLiteral("#e8a04a"));
    p.fillRect(QRect(frame.left(), frame.top(), frame.width(), kLine), color);
    p.fillRect(QRect(frame.left(), frame.bottom() - kLine + 1, frame.width(), kLine), color);
    p.fillRect(QRect(frame.left(), frame.top(), kLine, frame.height()), color);
    p.fillRect(QRect(frame.right() - kLine + 1, frame.top(), kLine, frame.height()), color);
    if (recording_) return;
    const int hs = 3;
    const QList<QPoint> pts = {
        frame.topLeft() + QPoint(kBorder / 2, kBorder / 2),
        QPoint(frame.right() - kBorder / 2, frame.top() + kBorder / 2),
        QPoint(frame.left() + kBorder / 2, frame.bottom() - kBorder / 2),
        frame.bottomRight() - QPoint(kBorder / 2, kBorder / 2),
        QPoint(frame.center().x(), frame.top() + kBorder / 2),
        QPoint(frame.center().x(), frame.bottom() - kBorder / 2),
        QPoint(frame.left() + kBorder / 2, frame.center().y()),
        QPoint(frame.right() - kBorder / 2, frame.center().y())};
    for (int i = 0; i < pts.size(); ++i) {
        const QPoint c = pts.at(i);
        if (i < 4) p.fillRect(QRect(c.x() - hs, c.y() - hs, hs * 2, hs * 2), color);
        else if (i < 6) p.fillRect(QRect(c.x() - 8, c.y() - 1, 16, 2), color);
        else p.fillRect(QRect(c.x() - 1, c.y() - 8, 2, 16), color);
    }
}

OverlayWindow::Drag OverlayWindow::hitTest(const QPoint& local) const {
    if (recording_) return Drag::None;
    const QRect hole = holeLocal();
    const int x = local.x();
    const int y = local.y();
    // Toolbar sits above the frame and moves the window; don't treat it as an edge.
    if (y < hole.top() - kBorder) return Drag::None;

    const bool onL = x <= hole.left() + kGrab;
    const bool onR = x >= hole.right() - kGrab;
    const bool onT = y <= hole.top() + kGrab;
    const bool onB = y >= hole.bottom() - kGrab;
    if (!onL && !onR && !onT && !onB) return Drag::None;

    const bool cL = x <= hole.left() + kCornerGrab;
    const bool cR = x >= hole.right() - kCornerGrab;
    const bool cT = y <= hole.top() + kCornerGrab;
    const bool cB = y >= hole.bottom() - kCornerGrab;
    if (onT && cL) return Drag::NW;
    if (onT && cR) return Drag::NE;
    if (onB && cL) return Drag::SW;
    if (onB && cR) return Drag::SE;
    if (onL && cT) return Drag::NW;
    if (onL && cB) return Drag::SW;
    if (onR && cT) return Drag::NE;
    if (onR && cB) return Drag::SE;
    if (onT) return Drag::N;
    if (onB) return Drag::S;
    if (onL) return Drag::W;
    if (onR) return Drag::E;
    return Drag::None;
}

void OverlayWindow::updateCursor(const QPoint& local) {
    switch (hitTest(local)) {
    case Drag::N:
    case Drag::S: setCursor(Qt::SizeVerCursor); break;
    case Drag::E:
    case Drag::W: setCursor(Qt::SizeHorCursor); break;
    case Drag::NE:
    case Drag::SW: setCursor(Qt::SizeBDiagCursor); break;
    case Drag::NW:
    case Drag::SE: setCursor(Qt::SizeFDiagCursor); break;
    case Drag::Move: setCursor(Qt::SizeAllCursor); break;
    default: unsetCursor(); break;
    }
}

QRect OverlayWindow::snapAndClamp(QRect window, Drag drag) const {
    const QPoint off(kBorder, kToolbar + kBorder);
    QRect hole(window.topLeft() + off, QSize(window.width() - 2 * kBorder, window.height() - kToolbar - 2 * kBorder));
    const QVector<int> xs = edgeList(true);
    const QVector<int> ys = edgeList(false);
    auto snapX = [&](int v) { return snapValue(v, xs, 10); };
    auto snapY = [&](int v) { return snapValue(v, ys, 10); };
    if (drag == Drag::Move) {
        const int w = hole.width();
        const int h = hole.height();
        int left = hole.left();
        int top = hole.top();
        const int sl = snapX(left);
        const int sr = snapX(left + w);
        left = std::abs(sr - (hole.left() + w)) < std::abs(sl - hole.left()) ? sr - w : sl;
        const int st = snapY(top);
        const int sb = snapY(top + h);
        top = std::abs(sb - (hole.top() + h)) < std::abs(st - hole.top()) ? sb - h : st;
        hole.moveTo(left, top);
    } else {
        int l = hole.left(), t = hole.top(), r = hole.right() + 1, b = hole.bottom() + 1;
        if (drag == Drag::E || drag == Drag::NE || drag == Drag::SE) r = snapX(r);
        if (drag == Drag::W || drag == Drag::NW || drag == Drag::SW) l = snapX(l);
        if (drag == Drag::S || drag == Drag::SE || drag == Drag::SW) b = snapY(b);
        if (drag == Drag::N || drag == Drag::NE || drag == Drag::NW) t = snapY(t);
        if (r - l < kMinW) {
            if (drag == Drag::W || drag == Drag::NW || drag == Drag::SW) l = r - kMinW;
            else r = l + kMinW;
        }
        if (b - t < kMinH) {
            if (drag == Drag::N || drag == Drag::NE || drag == Drag::NW) t = b - kMinH;
            else b = t + kMinH;
        }
        hole = QRect(l, t, r - l, b - t);
    }
    window = QRect(hole.topLeft() - off, QSize(hole.width() + 2 * kBorder, hole.height() + kToolbar + 2 * kBorder));
    const QRect desk = virtualDesktop();
    if (window.width() > desk.width()) window.setWidth(desk.width());
    if (window.height() > desk.height()) window.setHeight(desk.height());
    if (window.left() < desk.left()) window.moveLeft(desk.left());
    if (window.top() < desk.top()) window.moveTop(desk.top());
    if (window.right() > desk.right()) window.moveRight(desk.right());
    if (window.bottom() > desk.bottom()) window.moveBottom(desk.bottom());
    return window;
}

void OverlayWindow::applyDrag(const QPoint& global) {
    const QPoint delta = global - startGlobal_;
    QRect next = startGeom_;
    if (drag_ == Drag::Move) {
        next.translate(delta);
    } else {
        int l = startGeom_.left(), t = startGeom_.top(), r = startGeom_.right() + 1, b = startGeom_.bottom() + 1;
        if (drag_ == Drag::E || drag_ == Drag::NE || drag_ == Drag::SE) r += delta.x();
        if (drag_ == Drag::W || drag_ == Drag::NW || drag_ == Drag::SW) l += delta.x();
        if (drag_ == Drag::S || drag_ == Drag::SE || drag_ == Drag::SW) b += delta.y();
        if (drag_ == Drag::N || drag_ == Drag::NE || drag_ == Drag::NW) t += delta.y();
        if (r - l < kMinW + 2 * kBorder) {
            if (drag_ == Drag::W || drag_ == Drag::NW || drag_ == Drag::SW) l = r - (kMinW + 2 * kBorder);
            else r = l + kMinW + 2 * kBorder;
        }
        if (b - t < kMinH + kToolbar + 2 * kBorder) {
            if (drag_ == Drag::N || drag_ == Drag::NE || drag_ == Drag::NW) t = b - (kMinH + kToolbar + 2 * kBorder);
            else b = t + kMinH + kToolbar + 2 * kBorder;
        }
        next = QRect(l, t, r - l, b - t);
    }
    setGeometry(snapAndClamp(next, drag_));
}

void OverlayWindow::showLoupe(const QPoint& global) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - loupeTick_ < 45) return;
    loupeTick_ = now;
    const QPoint local = mapFromGlobal(global);
    const QRect hole = holeLocal();
    QPoint sample = local;
    if (drag_ == Drag::W || drag_ == Drag::NW || drag_ == Drag::SW) sample.setX(hole.left() + 12);
    if (drag_ == Drag::E || drag_ == Drag::NE || drag_ == Drag::SE) sample.setX(hole.right() - 12);
    if (drag_ == Drag::N || drag_ == Drag::NE || drag_ == Drag::NW) sample.setY(hole.top() + 12);
    if (drag_ == Drag::S || drag_ == Drag::SE || drag_ == Drag::SW) sample.setY(hole.bottom() - 12);
    HWND hwnd = reinterpret_cast<HWND>(winId());
    POINT origin{0, 0};
    ClientToScreen(hwnd, &origin);
    const qreal dpr = std::max(1.0, devicePixelRatioF());
    const int src = 44;
    const QRect phys(origin.x + qRound(sample.x() * dpr) - src / 2, origin.y + qRound(sample.y() * dpr) - src / 2, src, src);
    QImage img = grabScreenBgra(phys).scaled(132, 132, Qt::IgnoreAspectRatio, Qt::FastTransformation);
    QPainter painter(&img);
    painter.setPen(QColor(QStringLiteral("#e8a04a")));
    painter.drawLine(img.width() / 2, 0, img.width() / 2, img.height());
    painter.drawLine(0, img.height() / 2, img.width(), img.height() / 2);
    painter.drawRect(1, 1, img.width() - 3, img.height() - 3);
    if (!loupe_) {
        loupe_ = new QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        loupe_->setAttribute(Qt::WA_ShowWithoutActivating);
        loupeLabel_ = new QLabel(loupe_);
    }
    loupeLabel_->setPixmap(QPixmap::fromImage(img));
    loupe_->resize(img.size() + QSize(2, 2));
    QPoint pos = global + QPoint(18, 18);
    const QRect desk = virtualDesktop();
    if (pos.x() + loupe_->width() > desk.right()) pos.setX(global.x() - loupe_->width() - 18);
    if (pos.y() + loupe_->height() > desk.bottom()) pos.setY(global.y() - loupe_->height() - 18);
    loupe_->move(pos);
    loupe_->show();
}

void OverlayWindow::hideLoupe() {
    if (loupe_) loupe_->hide();
}

void OverlayWindow::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    const Drag hit = hitTest(event->position().toPoint());
    if (hit == Drag::None) return;
    drag_ = hit;
    startGeom_ = geometry();
    startGlobal_ = event->globalPosition().toPoint();
    grabMouse();
}

void OverlayWindow::mouseMoveEvent(QMouseEvent* event) {
    if (drag_ == Drag::None) {
        updateCursor(event->position().toPoint());
        return;
    }
    applyDrag(event->globalPosition().toPoint());
    if (drag_ != Drag::Move) showLoupe(event->globalPosition().toPoint());
}

void OverlayWindow::mouseReleaseEvent(QMouseEvent*) {
    if (drag_ == Drag::None) return;
    drag_ = Drag::None;
    releaseMouse();
    hideLoupe();
    unsetCursor();
    emit regionChanged(physicalHole());
}

bool OverlayWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == toolbar_ && !recording_ && event->type() == QEvent::MouseButtonPress) {
        auto* me = static_cast<QMouseEvent*>(event);
        if (me->button() == Qt::LeftButton) {
            drag_ = Drag::Move;
            startGeom_ = geometry();
            startGlobal_ = me->globalPosition().toPoint();
            grabMouse();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

bool OverlayWindow::nativeEvent(const QByteArray&, void* message, qintptr* result) {
    auto* msg = static_cast<MSG*>(message);
    if (msg->message != WM_NCHITTEST || !msg->hwnd) return false;
    // Record opens this frame under the cursor. Passing that click through
    // re-enters the same mouse event and crashes. Also avoid winId() here:
    // calling it from WM_NCHITTEST can recurse while the window is being created.
    if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000) ||
        (GetAsyncKeyState(VK_MBUTTON) & 0x8000))
        return false;

    RECT wr{};
    if (!GetWindowRect(msg->hwnd, &wr)) return false;
    const UINT dpi = GetDpiForWindow(msg->hwnd);
    const qreal dpr = dpi > 0 ? static_cast<qreal>(dpi) / 96.0 : 1.0;
    const int b = qRound(kBorder * dpr);
    const int toolbar = qRound(kToolbar * dpr);
    const int grab = qRound(kGrab * dpr);
    const int left = wr.left + b + grab;
    const int top = wr.top + toolbar + b + grab;
    const int right = wr.right - b - grab;
    const int bottom = wr.bottom - b - grab;
    const POINT pt{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
    if (right > left && bottom > top && pt.x >= left && pt.y >= top && pt.x < right && pt.y < bottom) {
        *result = HTTRANSPARENT;
        return true;
    }
    return false;
}

void OverlayWindow::calibrate() {
    if (!targetPhysical_.isValid() || calibrated_) return;
    calibrated_ = true;
    for (int i = 0; i < 8; ++i) {
        const QRect got = physicalHole();
        const int dx = targetPhysical_.x() - got.x();
        const int dy = targetPhysical_.y() - got.y();
        const int dw = targetPhysical_.width() - got.width();
        const int dh = targetPhysical_.height() - got.height();
        if (std::max(std::abs(dx), std::max(std::abs(dy), std::max(std::abs(dw), std::abs(dh)))) <= 1) break;
        const qreal dpr = std::max(1.0, devicePixelRatioF());
        const QRect g = geometry();
        setGeometry(g.adjusted(qRound(dx / dpr), qRound(dy / dpr), qRound((dx + dw) / dpr), qRound((dy + dh) / dpr)));
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }
}

void OverlayWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    toolbar_->setGeometry(0, 0, width(), kToolbar);
    HWND hwnd = reinterpret_cast<HWND>(winId());
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    QTimer::singleShot(0, this, [this] { calibrate(); });
}

void OverlayWindow::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (toolbar_) toolbar_->setGeometry(0, 0, width(), kToolbar);
}

void OverlayWindow::closeEvent(QCloseEvent* event) {
    if (recording_) {
        event->ignore();
        return;
    }
    hideLoupe();
    if (!closedEmitted_) {
        closedEmitted_ = true;
        emit regionChanged(physicalHole());
        emit closed();
    }
    QWidget::closeEvent(event);
}

}  // namespace er
