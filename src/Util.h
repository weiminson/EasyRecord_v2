#pragma once

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRect>
#include <QRegularExpression>
#include <QScreen>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace er {

inline QString rateTag(double rate) {
    rate = std::max(0.01, rate);
    QString s = QString::number(rate, 'f', 4);
    if (s.contains(QLatin1Char('.'))) {
        while (s.endsWith(QLatin1Char('0'))) s.chop(1);
        if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    }
    return s + QLatin1Char('x');
}

inline QString withRateSuffix(const QString& path, double rate) {
    QFileInfo fi(path);
    QString stem = fi.completeBaseName();
    static const QRegularExpression re(QStringLiteral("_(\\d+(?:\\.\\d+)?)x$"),
                                        QRegularExpression::CaseInsensitiveOption);
    stem.replace(re, QString());
    const QString file = stem + QLatin1Char('_') + rateTag(rate) + QLatin1Char('.') + fi.suffix();
    return fi.dir().filePath(file);
}

inline double playbackFps(double captureFps, double playRate) {
    const double rate = std::clamp(playRate, 0.01, 1000.0);
    return std::min(std::max(0.1, captureFps) * rate, 2000.0);
}

inline QRect virtualDesktop() {
    QRect u;
    const auto screens = QGuiApplication::screens();
    for (QScreen* s : screens) u = u.united(s->geometry());
    if (u.isEmpty()) u = QRect(0, 0, 1280, 720);
    return u;
}

constexpr int kMaxFrameW = 1920;
constexpr int kMaxFrameH = 1080;

// Fit inside 1920x1080. Smaller frames stay at their own size.
inline void clampFrameSize(int srcW, int srcH, int& dstW, int& dstH) {
    dstW = std::max(1, srcW);
    dstH = std::max(1, srcH);
    if (dstW <= kMaxFrameW && dstH <= kMaxFrameH) return;
    const double scale = std::min(static_cast<double>(kMaxFrameW) / dstW, static_cast<double>(kMaxFrameH) / dstH);
    dstW = std::max(2, static_cast<int>(dstW * scale) / 2 * 2);
    dstH = std::max(2, static_cast<int>(dstH * scale) / 2 * 2);
}

inline QString timestampStamp() {
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
}

inline bool isVideoFile(const QString& path) {
    static const QStringList kExts = {
        QStringLiteral("mp4"), QStringLiteral("gif"), QStringLiteral("mov"),
        QStringLiteral("mkv"), QStringLiteral("avi"), QStringLiteral("webm"),
        QStringLiteral("m4v"), QStringLiteral("wmv"), QStringLiteral("flv"),
        QStringLiteral("mpeg"), QStringLiteral("mpg"), QStringLiteral("ts")};
    return kExts.contains(QFileInfo(path).suffix().toLower());
}

inline QString formatPlayTime(double seconds) {
    seconds = std::max(0.0, seconds);
    const int whole = static_cast<int>(seconds);
    const int h = whole / 3600;
    const int m = (whole % 3600) / 60;
    const double s = seconds - (h * 3600 + m * 60);
    if (h > 0)
        return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s, 5, 'f', 2, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(m, 2, 10, QLatin1Char('0')).arg(s, 5, 'f', 2, QLatin1Char('0'));
}

inline QString formatElapsed(double seconds) {
    const int total = std::max(0, static_cast<int>(seconds));
    const int h = total / 3600;
    const int m = (total % 3600) / 60;
    const int s = total % 60;
    if (h > 0) return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
}

}  // namespace er
