#pragma once

#include <QRect>
#include <QString>

namespace er {

struct Config {
    QString ffmpegPath;
    QString outputDir;
    QString lastSaveDir;
    double captureFps = 15.0;
    double defaultPlayRate = 1.0;
    QString videoFormat = QStringLiteral("mp4");
    QString videoQuality = QStringLiteral("medium");
    bool autoPreviewAfterCapture = true;
    bool recordSystemAudio = true;
    QString windowGeometry;
    QRect recordRegion;  // physical pixels; empty if unset
    int maxMemoryMb = 4096;
};

Config loadConfig();
void saveConfig(const Config& cfg);
QString configFilePath();
QString resolveFfmpeg(const Config& cfg);
QString resolveFfprobe(const Config& cfg);
QString resolveOutputDir(const Config& cfg);
QString defaultSavePath(const Config& cfg, double playRate, const QString& ext);

}  // namespace er
