#include "SettingsDialog.h"

#include "Shortcut.h"

#include <QCheckBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

namespace er {

SettingsDialog::SettingsDialog(Config config, QWidget* parent) : QDialog(parent), config_(std::move(config)) {
    setWindowTitle(QStringLiteral("Settings"));
    resize(620, 520);
    auto* root = new QVBoxLayout(this);
    auto* title = new QLabel(QStringLiteral("System configuration"));
    title->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 600;"));
    auto* file = new QLabel(QStringLiteral("Config file: %1").arg(configFilePath()));
    file->setObjectName(QStringLiteral("muted"));
    file->setWordWrap(true);
    root->addWidget(title);
    root->addWidget(file);

    auto pathRow = [&](const QString& label, QLineEdit*& edit, const QString& value, bool dir) {
        auto* row = new QHBoxLayout;
        auto* name = new QLabel(label);
        name->setFixedWidth(150);
        edit = new QLineEdit(value);
        auto* browse = new QPushButton(QStringLiteral("Browse"));
        browse->setFixedWidth(80);
        row->addWidget(name);
        row->addWidget(edit, 1);
        row->addWidget(browse);
        root->addLayout(row);
        if (dir) connect(browse, &QPushButton::clicked, this, [this, edit] { browseDir(edit); });
        else connect(browse, &QPushButton::clicked, this, [this, edit] { browseFile(edit, QStringLiteral("FFmpeg")); });
    };
    pathRow(QStringLiteral("FFmpeg path"), ffmpeg_, config_.ffmpegPath, false);
    pathRow(QStringLiteral("Default output folder"), output_, config_.outputDir, true);
    auto* resolved = new QLabel(QStringLiteral("Using: %1").arg(resolveFfmpeg(config_)));
    resolved->setObjectName(QStringLiteral("muted"));
    resolved->setWordWrap(true);
    root->addWidget(resolved);

    auto* form = new QFormLayout;
    fps_ = new QLineEdit(QString::number(config_.captureFps));
    rate_ = new QLineEdit(QString::number(config_.defaultPlayRate));
    fps_->setFixedWidth(100);
    rate_->setFixedWidth(100);
    form->addRow(QStringLiteral("Capture FPS"), fps_);
    form->addRow(QStringLiteral("Default play rate"), rate_);
    root->addLayout(form);
    autoPreview_ = new QCheckBox(QStringLiteral("Open preview automatically after capture"));
    autoPreview_->setChecked(config_.autoPreviewAfterCapture);
    root->addWidget(autoPreview_);
    systemAudio_ = new QCheckBox(QStringLiteral("Record system audio (what you hear, not the microphone)"));
    systemAudio_->setChecked(config_.recordSystemAudio);
    root->addWidget(systemAudio_);
    auto* last = new QLabel(QStringLiteral("Last save folder: %1")
                                .arg(config_.lastSaveDir.isEmpty() ? QStringLiteral("(none yet)") : config_.lastSaveDir));
    last->setObjectName(QStringLiteral("muted"));
    last->setWordWrap(true);
    root->addWidget(last);
    root->addStretch();

    auto* actions = new QHBoxLayout;
    auto* shortcut = new QPushButton(QStringLiteral("Create Desktop Shortcut"));
    auto* openCfg = new QPushButton(QStringLiteral("Open config file"));
    auto* cancel = new QPushButton(QStringLiteral("Cancel"));
    auto* save = new QPushButton(QStringLiteral("Save"));
    save->setObjectName(QStringLiteral("save"));
    save->setFixedWidth(90);
    actions->addWidget(shortcut);
    actions->addWidget(openCfg);
    actions->addStretch();
    actions->addWidget(cancel);
    actions->addWidget(save);
    root->addLayout(actions);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(save, &QPushButton::clicked, this, [this] {
        bool okF = false, okR = false;
        const double fps = fps_->text().toDouble(&okF);
        const double rate = rate_->text().toDouble(&okR);
        if (!okF || fps < 1 || fps > 120) {
            QMessageBox::warning(this, QStringLiteral("Settings"), QStringLiteral("Capture FPS must be between 1 and 120."));
            return;
        }
        if (!okR || rate <= 0 || rate > 1000) {
            QMessageBox::warning(this, QStringLiteral("Settings"), QStringLiteral("Play rate must be between 0 and 1000."));
            return;
        }
        config_.ffmpegPath = ffmpeg_->text().trimmed();
        config_.outputDir = output_->text().trimmed();
        config_.captureFps = fps;
        config_.defaultPlayRate = rate;
        config_.autoPreviewAfterCapture = autoPreview_->isChecked();
        config_.recordSystemAudio = systemAudio_->isChecked();
        accept();
    });
    connect(shortcut, &QPushButton::clicked, this, [this] {
        const QString path = createDesktopShortcut();
        if (path.startsWith(QLatin1String("Could")) || path.startsWith(QLatin1String("Failed")))
            QMessageBox::critical(this, QStringLiteral("Shortcut"), path);
        else
            QMessageBox::information(this, QStringLiteral("Shortcut"), QStringLiteral("Created on desktop:\n%1").arg(path));
    });
    connect(openCfg, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(configFilePath()));
    });
}

void SettingsDialog::browseFile(QLineEdit* edit, const QString& title) {
    const QString path = QFileDialog::getOpenFileName(this, title, edit->text(), QStringLiteral("Executable (*.exe);;All files (*.*)"));
    if (!path.isEmpty()) edit->setText(path);
}

void SettingsDialog::browseDir(QLineEdit* edit) {
    const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Output folder"), edit->text());
    if (!path.isEmpty()) edit->setText(path);
}

}  // namespace er
