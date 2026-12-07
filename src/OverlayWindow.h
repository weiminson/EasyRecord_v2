#pragma once

#include <QWidget>

class QLabel;
class QPushButton;
class QTimer;

namespace er {

class OverlayWindow final : public QWidget {
    Q_OBJECT
public:
    explicit OverlayWindow(const QRect& physicalHole = QRect());
    QRect physicalHole() const;
    void setRecording(bool recording);
    void setFrameCount(int count);

signals:
    void recordRequested();
    void stopRequested();
    void closed();
    void regionChanged(QRect physicalHole);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    enum class Drag { None, Move, N, S, E, W, NE, NW, SE, SW };
    QRect holeLocal() const;
    Drag hitTest(const QPoint& local) const;
    QRect snapAndClamp(QRect window, Drag drag) const;
    void applyDrag(const QPoint& global);
    void updateCursor(const QPoint& local);
    void showLoupe(const QPoint& global);
    void hideLoupe();
    void calibrate();
    void refreshClock();

    static constexpr int kBorder = 5;
    static constexpr int kLine = 2;
    // Invisible grab band around the thin frame. Does not change the drawn line.
    static constexpr int kGrab = 20;
    static constexpr int kCornerGrab = 32;
    static constexpr int kToolbar = 44;
    static constexpr int kMinW = 120;
    static constexpr int kMinH = 80;

    QWidget* toolbar_ = nullptr;
    QPushButton* recordBtn_ = nullptr;
    QPushButton* stopBtn_ = nullptr;
    QPushButton* closeBtn_ = nullptr;
    QLabel* hint_ = nullptr;
    QLabel* live_ = nullptr;
    QLabel* timeLabel_ = nullptr;
    QLabel* framesLabel_ = nullptr;
    QTimer* clock_ = nullptr;
    qint64 recStartedMs_ = 0;
    bool recording_ = false;
    bool closedEmitted_ = false;
    Drag drag_ = Drag::None;
    QRect startGeom_;
    QPoint startGlobal_;
    QRect targetPhysical_;
    bool calibrated_ = false;
    QWidget* loupe_ = nullptr;
    QLabel* loupeLabel_ = nullptr;
    qint64 loupeTick_ = 0;
};

}  // namespace er
