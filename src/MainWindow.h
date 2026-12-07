#pragma once

#include "Capture.h"
#include "Config.h"

#include <QMainWindow>

class QLabel;
class QPushButton;
class QTimer;

namespace er {

class GlobalHotkeys;
class OverlayWindow;
class PlayWindow;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;

private:
    void buildUi();
    void restoreGeometryFromConfig();
    void setStatus(const QString& text, const QString& color);
    void openOverlay();
    void openPlay(const QString& importPath = QString());
    void startRecording();
    void stopRecording();
    void onCaptureFinished();
    void onF7();
    void onF8();
    void rememberRegion();
    void openSettings();
    void createShortcut();

protected:
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

    Config cfg_;
    GlobalHotkeys* hotkeys_ = nullptr;
    OverlayWindow* overlay_ = nullptr;
    PlayWindow* play_ = nullptr;
    CaptureSession session_;
    ClipPtr lastClip_;
    QTimer* poll_ = nullptr;
    QLabel* status_ = nullptr;
    QPushButton* recordBtn_ = nullptr;
    QPushButton* playBtn_ = nullptr;
    bool closing_ = false;
    bool stopping_ = false;
};

}  // namespace er
