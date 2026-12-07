#include "Config.h"

#include "Util.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>

namespace er {
namespace {

QString picturesDir() {
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    return QDir(pictures).filePath(QStringLiteral("EasyRecord"));
}

int jsonInt(const QJsonValue& v, int fallback) {
    return v.isDouble() ? static_cast<int>(v.toDouble()) : fallback;
}

}  // namespace

QString configFilePath() {
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("config.json"));
}

Config loadConfig() {
    Config cfg;
    QFile file(configFilePath());
    if (!file.open(QIODevice::ReadOnly)) return cfg;
    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    cfg.ffmpegPath = o.value(QStringLiteral("ffmpeg_path")).toString();
    cfg.outputDir = o.value(QStringLiteral("output_dir")).toString();
    cfg.lastSaveDir = o.value(QStringLiteral("last_save_dir")).toString();
    if (o.contains(QStringLiteral("capture_fps"))) cfg.captureFps = o.value(QStringLiteral("capture_fps")).toDouble(15.0);
    if (o.contains(QStringLiteral("default_play_rate")))
        cfg.defaultPlayRate = o.value(QStringLiteral("default_play_rate")).toDouble(1.0);
    if (o.contains(QStringLiteral("video_format"))) cfg.videoFormat = o.value(QStringLiteral("video_format")).toString(cfg.videoFormat);
    if (o.contains(QStringLiteral("video_quality")))
        cfg.videoQuality = o.value(QStringLiteral("video_quality")).toString(cfg.videoQuality);
    if (o.contains(QStringLiteral("auto_preview_after_capture")))
        cfg.autoPreviewAfterCapture = o.value(QStringLiteral("auto_preview_after_capture")).toBool(true);
    if (o.contains(QStringLiteral("record_system_audio")))
        cfg.recordSystemAudio = o.value(QStringLiteral("record_system_audio")).toBool(true);
    cfg.windowGeometry = o.value(QStringLiteral("window_geometry")).toString();
    if (o.contains(QStringLiteral("max_memory_mb"))) cfg.maxMemoryMb = std::max(256, jsonInt(o.value(QStringLiteral("max_memory_mb")), 4096));
    const QJsonArray rr = o.value(QStringLiteral("record_region")).toArray();
    if (rr.size() == 4) {
        const int l = jsonInt(rr.at(0), 0);
        const int t = jsonInt(rr.at(1), 0);
        const int w = jsonInt(rr.at(2), 0);
        const int h = jsonInt(rr.at(3), 0);
        if (w >= 120 && h >= 80) cfg.recordRegion = QRect(l, t, w, h);
    }
    if (cfg.captureFps < 1.0) cfg.captureFps = 15.0;
    if (cfg.captureFps > 120.0) cfg.captureFps = 120.0;
    if (cfg.defaultPlayRate <= 0) cfg.defaultPlayRate = 1.0;
    return cfg;
}

void saveConfig(const Config& cfg) {
    QJsonObject o;
    o.insert(QStringLiteral("ffmpeg_path"), cfg.ffmpegPath);
    o.insert(QStringLiteral("output_dir"), cfg.outputDir);
    o.insert(QStringLiteral("last_save_dir"), cfg.lastSaveDir);
    o.insert(QStringLiteral("capture_fps"), cfg.captureFps);
    o.insert(QStringLiteral("default_play_rate"), cfg.defaultPlayRate);
    o.insert(QStringLiteral("video_format"), cfg.videoFormat);
    o.insert(QStringLiteral("video_quality"), cfg.videoQuality);
    o.insert(QStringLiteral("auto_preview_after_capture"), cfg.autoPreviewAfterCapture);
    o.insert(QStringLiteral("record_system_audio"), cfg.recordSystemAudio);
    o.insert(QStringLiteral("window_geometry"), cfg.windowGeometry);
    o.insert(QStringLiteral("max_memory_mb"), cfg.maxMemoryMb);
    if (cfg.recordRegion.isValid() && cfg.recordRegion.width() >= 16 && cfg.recordRegion.height() >= 16) {
        QJsonArray rr;
        rr.append(cfg.recordRegion.x());
        rr.append(cfg.recordRegion.y());
        rr.append(cfg.recordRegion.width());
        rr.append(cfg.recordRegion.height());
        o.insert(QStringLiteral("record_region"), rr);
    } else {
        o.insert(QStringLiteral("record_region"), QJsonValue::Null);
    }
    QFile file(configFilePath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    file.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
}

QString resolveFfmpeg(const Config& cfg) {
    if (!cfg.ffmpegPath.isEmpty() && QFileInfo::exists(cfg.ffmpegPath)) return cfg.ffmpegPath;
    const QString beside = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ffmpeg.exe"));
    if (QFileInfo::exists(beside)) return beside;
    const QString known = QStringLiteral("F:/ffmpeg/bin/ffmpeg.exe");
    if (QFileInfo::exists(known)) return known;
    const QString path = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    return path;
}

QString resolveFfprobe(const Config& cfg) {
    const QString ffmpeg = resolveFfmpeg(cfg);
    if (ffmpeg.isEmpty()) return {};
    QFileInfo fi(ffmpeg);
    const QString probe = fi.dir().filePath(QStringLiteral("ffprobe.exe"));
    if (QFileInfo::exists(probe)) return probe;
    return QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
}

QString resolveOutputDir(const Config& cfg) {
    QString dir = cfg.outputDir.trimmed();
    if (dir.isEmpty()) dir = picturesDir();
    QDir().mkpath(dir);
    return dir;
}

QString defaultSavePath(const Config& cfg, double playRate, const QString& ext) {
    QString dir = cfg.lastSaveDir.trimmed();
    if (dir.isEmpty() || !QFileInfo(dir).isDir()) dir = resolveOutputDir(cfg);
    const QString suffix = ext.startsWith(QLatin1Char('.')) ? ext.mid(1) : ext;
    const QString name = QStringLiteral("rec_%1_%2.%3").arg(timestampStamp(), rateTag(playRate), suffix);
    return QDir(dir).filePath(name);
}

}  // namespace er
