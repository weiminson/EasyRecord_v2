#pragma once

#include "Config.h"
#include "Types.h"

#include <QList>
#include <QMainWindow>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace er {

class PreviewCanvas;
class ProgressDialog;
class TimelineWidget;

class PlayWindow final : public QMainWindow {
    Q_OBJECT
public:
    PlayWindow(Config config, QWidget* parent = nullptr);
    void setClip(const ClipPtr& clip, double playRate);
    void importFile(const QString& path);
    bool isBusy() const { return busy_; }
    void bringToFront();

signals:
    void closed();
    void clipSaved(const QString& path);
    void preferencesChanged(double playRate, const QString& quality, const QString& lastDir);

protected:
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void buildUi();
    void showFrame(int index, bool smooth);
    void updateTimelineClock(double seconds, double total, int frame);
    void syncPlayHint();
    void togglePlay();
    void onPlayTick();
    void applyRate(double rate);
    void refreshMeta();
    void updatePathSuffix();
    void setBusy(bool busy, const QString& waitLabel);
    void saveClip();
    void finishSave(const QString& error, const QString& path);
    void finishImport(const ClipPtr& clip, const QString& error, bool cancelled);
    QString activePath() const;

    Config config_;
    ClipPtr clip_;
    double rate_ = 1.0;
    int index_ = 0;
    int clipStart_ = 0;
    int clipEnd_ = 0;
    bool playing_ = false;
    bool busy_ = false;
    qint64 playOriginMs_ = 0;
    int playOriginIndex_ = 0;

    PreviewCanvas* view_ = nullptr;
    QLabel* meta_ = nullptr;
    QLabel* clipInfo_ = nullptr;
    QLabel* posLabel_ = nullptr;
    QLabel* fpsLabel_ = nullptr;
    QLabel* status_ = nullptr;
    QLabel* hint_ = nullptr;
    QPushButton* playBtn_ = nullptr;
    QPushButton* saveBtn_ = nullptr;
    QPushButton* importBtn_ = nullptr;
    QLineEdit* rateEdit_ = nullptr;
    QLineEdit* pathEdit_ = nullptr;
    QComboBox* formatBox_ = nullptr;
    QComboBox* qualityBox_ = nullptr;
    TimelineWidget* timeline_ = nullptr;
    QTimer* playTimer_ = nullptr;
    ProgressDialog* progress_ = nullptr;
    QList<QPushButton*> clipButtons_;
};

}  // namespace er
