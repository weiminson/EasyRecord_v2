#include "TimelineWidget.h"

#include "Util.h"

#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace er {
namespace {
constexpr int kPad = 14;
constexpr int kTrack = 52;
constexpr int kHandle = 12;
}  // namespace

TimelineWidget::TimelineWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(kTrack + 44);
    setMouseTracking(true);
    setAutoFillBackground(false);
}

void TimelineWidget::setClip(const ClipPtr& clip) {
    clip_ = clip;
    const int n = clip_ ? clip_->frameCount() : 0;
    start_ = 0;
    end_ = n;
    index_ = 0;
    enabled_ = n > 1;
    rebuildThumbs();
    update();
}

void TimelineWidget::setRange(int start, int end, int index) {
    const int n = clip_ ? clip_->frameCount() : 0;
    if (n <= 0) {
        start_ = end_ = index_ = 0;
        update();
        return;
    }
    start_ = std::clamp(start, 0, n - 1);
    end_ = std::clamp(end, start_ + 1, n);
    index_ = std::clamp(index, 0, n - 1);
    update();
}

void TimelineWidget::setIndex(int index) {
    if (!clip_ || clip_->empty()) return;
    index_ = std::clamp(index, 0, clip_->frameCount() - 1);
    update();
}

void TimelineWidget::setClock(double currentSec, double totalSec) {
    currentSec = std::max(0.0, currentSec);
    totalSec = std::max(currentSec, totalSec);
    if (std::abs(currentSec - clockSec_) < 0.005 && std::abs(totalSec - durationSec_) < 0.005) return;
    clockSec_ = currentSec;
    durationSec_ = totalSec;
    update();
}

void TimelineWidget::setInteractive(bool enabled) {
    enabled_ = enabled && clip_ && clip_->frameCount() > 1;
    update();
}

QRect TimelineWidget::trackBox() const {
    const int x0 = kPad;
    const int x1 = std::max(x0 + 20, width() - kPad);
    const int y0 = std::max(8, (height() - kTrack) / 2);
    return QRect(x0, y0, x1 - x0, kTrack);
}

int TimelineWidget::frameAt(int x) const {
    const int n = clip_ ? clip_->frameCount() : 0;
    if (n <= 1) return 0;
    const QRect box = trackBox();
    const double t = std::clamp((x - box.left()) / static_cast<double>(std::max(1, box.width())), 0.0, 1.0);
    return static_cast<int>(std::lround(t * (n - 1)));
}

int TimelineWidget::xAt(int frame) const {
    const int n = clip_ ? clip_->frameCount() : 0;
    const QRect box = trackBox();
    if (n <= 1) return box.left();
    const double t = frame / static_cast<double>(std::max(1, n - 1));
    return box.left() + static_cast<int>(std::lround(t * box.width()));
}

QString TimelineWidget::hitAt(const QPoint& pos) const {
    if (!enabled_) return {};
    const QRect box = trackBox().adjusted(0, -6, 0, 6);
    if (!box.contains(pos)) return {};
    const int xin = xAt(start_);
    const int xout = xAt(std::max(start_, end_ - 1));
    const int xplay = xAt(index_);
    if (std::abs(pos.x() - xin) <= kHandle / 2 + 4) return QStringLiteral("in");
    if (std::abs(pos.x() - xout) <= kHandle / 2 + 4) return QStringLiteral("out");
    if (std::abs(pos.x() - xplay) <= 8) return QStringLiteral("play");
    if (pos.x() >= xin && pos.x() <= xout) return QStringLiteral("move");
    return QStringLiteral("seek");
}

void TimelineWidget::rebuildThumbs() {
    thumbs_.clear();
    if (!clip_ || clip_->empty()) return;
    const int n = clip_->frameCount();
    const int count = std::min(48, std::max(8, n));
    QVector<int> idxs;
    if (n <= count) {
        for (int i = 0; i < n; ++i) idxs.push_back(i);
    } else {
        for (int i = 0; i < count; ++i) idxs.push_back(static_cast<int>(i * (n - 1) / (count - 1)));
    }
    for (int i : idxs) {
        QImage src(clip_->frame(i), clip_->width, clip_->height, clip_->stride, QImage::Format_RGB32);
        thumbs_.push_back(src.scaled(96, kTrack, Qt::KeepAspectRatio, Qt::FastTransformation));
    }
}

void TimelineWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);
    const QRect box = trackBox();
    p.fillRect(box, QColor(QStringLiteral("#2c3036")));
    const int n = clip_ ? clip_->frameCount() : 0;
    if (n <= 0 || thumbs_.isEmpty()) {
        p.setPen(QColor(QStringLiteral("#9a948a")));
        p.drawText(box, Qt::AlignCenter, QStringLiteral("Import or record to trim here"));
        return;
    }
    const double tw = box.width() / static_cast<double>(thumbs_.size());
    for (int i = 0; i < thumbs_.size(); ++i) {
        const QImage& thumb = thumbs_.at(i);
        const int cx = box.left() + static_cast<int>((i + 0.5) * tw);
        p.drawImage(cx - thumb.width() / 2, box.center().y() - thumb.height() / 2, thumb);
    }
    const int xs = xAt(start_);
    const int xe = xAt(std::max(start_, end_ - 1));
    p.fillRect(QRect(box.left(), box.top(), std::max(0, xs - box.left()), box.height()), QColor(0, 0, 0, 130));
    p.fillRect(QRect(xe, box.top(), std::max(0, box.right() - xe), box.height()), QColor(0, 0, 0, 130));
    p.setPen(QPen(QColor(QStringLiteral("#e8a04a")), 2));
    p.drawRect(QRect(xs, box.top(), std::max(1, xe - xs), box.height() - 1));

    auto handle = [&](int x, const QColor& color) {
        p.fillRect(QRect(x - kHandle / 2, box.top() - 2, kHandle, box.height() + 4), color);
    };
    handle(xs, QColor(QStringLiteral("#6aab7a")));
    handle(xe, QColor(QStringLiteral("#e8a04a")));

    const int xp = xAt(index_);
    p.setPen(QPen(QColor(QStringLiteral("#f0ebe3")), 3));
    p.drawLine(xp, box.top() - 4, xp, box.bottom() + 4);
    QPainterPath head;
    head.moveTo(xp - 6, box.top() - 8);
    head.lineTo(xp + 6, box.top() - 8);
    head.lineTo(xp, box.top() + 2);
    head.closeSubpath();
    p.fillPath(head, QColor(QStringLiteral("#f0ebe3")));

    if (!enabled_) p.fillRect(box, QColor(0, 0, 0, 90));

    p.setRenderHint(QPainter::TextAntialiasing, true);
    QFont font(QStringLiteral("Consolas"));
    font.setPixelSize(12);
    p.setFont(font);
    const QFontMetrics metrics(font);
    const QString now = formatPlayTime(clockSec_);
    const QString total = formatPlayTime(durationSec_);
    const QString clock = now + QStringLiteral(" / ") + total;
    const int textY = std::min(height() - 4, box.bottom() + metrics.ascent() + 6);
    p.setPen(QColor(QStringLiteral("#f0ebe3")));
    p.drawText(box.left(), textY, now);
    p.setPen(QColor(QStringLiteral("#9a948a")));
    const QString endText = QStringLiteral("/ ") + total;
    p.drawText(box.left() + metrics.horizontalAdvance(now + QStringLiteral(" ")), textY, endText);
}

void TimelineWidget::showMini(int frame, const QPoint& global) {
    if (!clip_ || frame < 0 || frame >= clip_->frameCount()) return;
    if (!mini_) {
        mini_ = new QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        mini_->setAttribute(Qt::WA_ShowWithoutActivating);
        mini_->setStyleSheet(QStringLiteral("background: #0e0f11; border: 1px solid #e8a04a;"));
        miniLabel_ = new QLabel(mini_);
        miniLabel_->setContentsMargins(2, 2, 2, 2);
    }
    QImage src(clip_->frame(frame), clip_->width, clip_->height, clip_->stride, QImage::Format_RGB32);
    const QImage scaled = src.scaled(160, 90, Qt::KeepAspectRatio, Qt::FastTransformation);
    miniLabel_->setPixmap(QPixmap::fromImage(scaled));
    miniLabel_->adjustSize();
    mini_->resize(miniLabel_->sizeHint() + QSize(4, 4));
    mini_->move(global.x() - mini_->width() / 2, global.y() - mini_->height() - 16);
    mini_->show();
}

void TimelineWidget::hideMini() {
    if (mini_) mini_->hide();
}

void TimelineWidget::mousePressEvent(QMouseEvent* event) {
    const QString hit = hitAt(event->position().toPoint());
    if (hit.isEmpty()) return;
    drag_ = hit;
    dragOriginX_ = event->position().toPoint().x();
    dragOriginStart_ = start_;
    dragOriginEnd_ = end_;
    if (hit == QLatin1String("seek")) {
        drag_ = QStringLiteral("play");
        index_ = frameAt(event->position().toPoint().x());
        update();
        emit seeked(index_);
    }
}

void TimelineWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!enabled_) return;
    if (drag_.isEmpty()) {
        const QString hit = hitAt(event->position().toPoint());
        setCursor(hit == QLatin1String("in") || hit == QLatin1String("out") || hit == QLatin1String("play")
                      ? Qt::SizeHorCursor
                      : (hit == QLatin1String("move") ? Qt::SizeAllCursor : Qt::ArrowCursor));
        return;
    }
    const int x = event->position().toPoint().x();
    const int idx = frameAt(x);
    const int n = clip_->frameCount();
    if (drag_ == QLatin1String("in")) {
        start_ = std::clamp(idx, 0, end_ - 1);
        index_ = start_;
        emit rangeChanged(start_, end_);
        emit seeked(index_);
        showMini(start_, event->globalPosition().toPoint());
    } else if (drag_ == QLatin1String("out")) {
        end_ = std::clamp(idx + 1, start_ + 1, n);
        index_ = std::max(start_, end_ - 1);
        emit rangeChanged(start_, end_);
        emit seeked(index_);
        showMini(index_, event->globalPosition().toPoint());
    } else if (drag_ == QLatin1String("play")) {
        index_ = std::clamp(idx, 0, n - 1);
        emit seeked(index_);
        hideMini();
    } else if (drag_ == QLatin1String("move")) {
        const int span = dragOriginEnd_ - dragOriginStart_;
        const int delta = frameAt(x) - frameAt(dragOriginX_);
        int ns = std::clamp(dragOriginStart_ + delta, 0, n - span);
        start_ = ns;
        end_ = ns + span;
        index_ = std::clamp(index_, start_, end_ - 1);
        emit rangeChanged(start_, end_);
        hideMini();
    }
    update();
}

void TimelineWidget::mouseReleaseEvent(QMouseEvent*) {
    drag_.clear();
    hideMini();
}

void TimelineWidget::leaveEvent(QEvent*) {
    if (drag_.isEmpty()) setCursor(Qt::ArrowCursor);
}

}  // namespace er
