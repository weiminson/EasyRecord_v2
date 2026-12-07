#pragma once

#include "Types.h"

#include <QWidget>

class QLabel;

namespace er {

class TimelineWidget final : public QWidget {
    Q_OBJECT
public:
    explicit TimelineWidget(QWidget* parent = nullptr);
    void setClip(const ClipPtr& clip);
    void setRange(int start, int end, int index);
    void setIndex(int index);
    void setClock(double currentSec, double totalSec);
    void setInteractive(bool enabled);

signals:
    void rangeChanged(int start, int end);
    void seeked(int index);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    QRect trackBox() const;
    int frameAt(int x) const;
    int xAt(int frame) const;
    QString hitAt(const QPoint& pos) const;
    void rebuildThumbs();
    void showMini(int frame, const QPoint& global);
    void hideMini();

    ClipPtr clip_;
    QVector<QImage> thumbs_;
    bool enabled_ = false;
    int start_ = 0;
    int end_ = 0;
    int index_ = 0;
    double clockSec_ = 0;
    double durationSec_ = 0;
    QString drag_;
    int dragOriginX_ = 0;
    int dragOriginStart_ = 0;
    int dragOriginEnd_ = 0;
    QWidget* mini_ = nullptr;
    QLabel* miniLabel_ = nullptr;
};

}  // namespace er
