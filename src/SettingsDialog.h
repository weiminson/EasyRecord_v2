#pragma once

#include "Config.h"

#include <QDialog>

class QCheckBox;
class QLineEdit;

namespace er {

class SettingsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(Config config, QWidget* parent = nullptr);
    Config config() const { return config_; }

private:
    void browseFile(QLineEdit* edit, const QString& title);
    void browseDir(QLineEdit* edit);
    Config config_;
    QLineEdit* ffmpeg_ = nullptr;
    QLineEdit* output_ = nullptr;
    QLineEdit* fps_ = nullptr;
    QLineEdit* rate_ = nullptr;
    QCheckBox* autoPreview_ = nullptr;
    QCheckBox* systemAudio_ = nullptr;
};

}  // namespace er
