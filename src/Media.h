#pragma once

#include "Config.h"
#include "Types.h"

#include <QString>

#include <atomic>
#include <functional>

namespace er {

struct Quality {
    QString id;
    QString label;
    int crf = 23;
    QString preset;
    int maxW = 0;
    int maxH = 0;
};

Quality qualityById(const QString& id);
QString qualityLabel(const QString& id);

struct EncodeRequest {
    ClipPtr clip;
    int begin = 0;
    int end = 0;
    double playRate = 1.0;
    QString path;
    QString format;  // mp4 | gif
    QString quality; // low | medium | high
    Config config;
};

using ProgressFn = std::function<void(int done, int total, const QString& stage)>;

QString encodeClip(const EncodeRequest& req, const ProgressFn& progress, const std::atomic<bool>* cancel = nullptr);

struct ImportRequest {
    QString path;
    Config config;
    int maxFrames = 3600;
    int maxEdge = 1920;
};

ClipPtr importVideo(const ImportRequest& req, const ProgressFn& progress, const std::atomic<bool>* cancel, QString* error);

}  // namespace er
