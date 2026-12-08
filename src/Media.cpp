#include "Media.h"

#include "Util.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSet>
#include <QVector>

#include <windows.h>
#include <dxgi.h>

#include <QElapsedTimer>

#include <algorithm>
#include <cmath>
#include <vector>

namespace er {
namespace {

void hideConsole(QProcess& process) {
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
        args->startupInfo->dwFlags |= STARTF_USESHOWWINDOW;
        args->startupInfo->wShowWindow = SW_HIDE;
    });
}

bool cancelled(const std::atomic<bool>* flag) { return flag && flag->load(); }

struct Planned {
    std::vector<int> indices;
    double fps = 15.0;
    int outW = 0;
    int outH = 0;
};

Planned planFrames(const Clip& clip, int begin, int end, double playRate, const Quality& q, bool capFps) {
    Planned plan;
    begin = std::clamp(begin, 0, std::max(0, clip.frameCount() - 1));
    end = std::clamp(end, begin + 1, clip.frameCount());
    const int n = end - begin;
    double fps = playbackFps(clip.fps, playRate);
    plan.outW = clip.width;
    plan.outH = clip.height;
    if (q.maxW > 0 && q.maxH > 0 && (clip.width > q.maxW || clip.height > q.maxH)) {
        const double scale = std::min(static_cast<double>(q.maxW) / clip.width,
                                       static_cast<double>(q.maxH) / clip.height);
        plan.outW = std::max(2, static_cast<int>(clip.width * scale) / 2 * 2);
        plan.outH = std::max(2, static_cast<int>(clip.height * scale) / 2 * 2);
    } else {
        plan.outW = std::max(2, clip.width / 2 * 2);
        plan.outH = std::max(2, clip.height / 2 * 2);
    }

    if (capFps && fps > 60.0 && n > 1) {
        int n2 = std::max(1, static_cast<int>(std::lround(n * 60.0 / fps)));
        if (n2 < n) {
            plan.indices.reserve(static_cast<size_t>(n2));
            if (n2 == 1) {
                plan.indices.push_back(begin);
            } else {
                for (int i = 0; i < n2; ++i)
                    plan.indices.push_back(begin + static_cast<int>(i * (n - 1) / (n2 - 1)));
            }
            plan.fps = 60.0;
            return plan;
        }
    }
    plan.indices.reserve(static_cast<size_t>(n));
    for (int i = begin; i < end; ++i) plan.indices.push_back(i);
    plan.fps = fps;
    return plan;
}

struct AudioIn {
    QString path;
    double start = 0;
    double duration = 0;
    QString tempo;
};

QString tempoChain(double rate) {
    rate = std::clamp(rate, 0.01, 1000.0);
    if (std::abs(rate - 1.0) < 0.001) return {};
    QStringList parts;
    while (rate > 100.0) {
        parts << QStringLiteral("atempo=100");
        rate /= 100.0;
    }
    while (rate < 0.5) {
        parts << QStringLiteral("atempo=0.5");
        rate /= 0.5;
    }
    parts << QStringLiteral("atempo=%1").arg(rate, 0, 'f', 6);
    return parts.join(QLatin1Char(','));
}

QString runFfmpeg(const QString& ffmpeg, const Clip& clip, const Planned& plan, const QStringList& tail,
                  const ProgressFn& progress, const std::atomic<bool>* cancel, const QString& stage,
                  const AudioIn* audio = nullptr) {
    if (ffmpeg.isEmpty() || !QFileInfo::exists(ffmpeg)) return QStringLiteral("FFmpeg was not found. Set the path in Settings.");
    QProcess proc;
    hideConsole(proc);
    proc.setProcessChannelMode(QProcess::SeparateChannels);
    QStringList args;
    args << QStringLiteral("-y") << QStringLiteral("-hide_banner") << QStringLiteral("-loglevel") << QStringLiteral("error")
         << QStringLiteral("-f") << QStringLiteral("rawvideo") << QStringLiteral("-pix_fmt") << QStringLiteral("bgra")
         << QStringLiteral("-video_size") << QStringLiteral("%1x%2").arg(clip.width).arg(clip.height)
         << QStringLiteral("-framerate") << QString::number(plan.fps, 'f', 4)
         << QStringLiteral("-i") << QStringLiteral("pipe:0");
    if (audio && !audio->path.isEmpty()) {
        args << QStringLiteral("-ss") << QString::number(audio->start, 'f', 3)
             << QStringLiteral("-t") << QString::number(std::max(0.01, audio->duration), 'f', 3)
             << QStringLiteral("-i") << audio->path;
    }
    args << tail;
    proc.start(ffmpeg, args);
    if (!proc.waitForStarted(8000)) return QStringLiteral("Failed to start FFmpeg.");

    QByteArray err;
    const int frameBytes = clip.frameBytes();
    const int total = static_cast<int>(plan.indices.size());
    for (int n = 0; n < total; ++n) {
        if (cancelled(cancel)) {
            proc.kill();
            proc.waitForFinished(2000);
            return QStringLiteral("Cancelled");
        }
        const char* src = reinterpret_cast<const char*>(clip.frame(plan.indices[static_cast<size_t>(n)]));
        qint64 left = frameBytes;
        while (left > 0) {
            const qint64 wrote = proc.write(src, left);
            if (wrote < 0) {
                err += proc.readAllStandardError();
                proc.kill();
                return QStringLiteral("FFmpeg stopped reading frames.\n") + QString::fromUtf8(err.right(800));
            }
            if (wrote == 0) {
                err += proc.readAllStandardError();
                proc.readAllStandardOutput();
                if (!proc.waitForBytesWritten(200) && proc.state() != QProcess::Running) {
                    err += proc.readAllStandardError();
                    return QStringLiteral("FFmpeg stopped reading frames.\n") + QString::fromUtf8(err.right(800));
                }
                continue;
            }
            src += wrote;
            left -= wrote;
            if (proc.bytesToWrite() > 8 * 1024 * 1024) {
                err += proc.readAllStandardError();
                proc.readAllStandardOutput();
                proc.waitForBytesWritten(200);
            }
        }
        err += proc.readAllStandardError();
        proc.readAllStandardOutput();
        if (progress && (n % 4 == 0 || n + 1 == total)) progress(n + 1, total, stage);
    }
    // Drain while the last frames leave the pipe. closeWriteChannel blocks if
    // ffmpeg is stalled on a full stderr buffer, which looks like a freeze at 100%.
    while (proc.bytesToWrite() > 0 && proc.state() == QProcess::Running) {
        err += proc.readAllStandardError();
        proc.readAllStandardOutput();
        if (!proc.waitForBytesWritten(200)) break;
        if (cancelled(cancel)) {
            proc.kill();
            proc.waitForFinished(2000);
            return QStringLiteral("Cancelled");
        }
    }
    proc.closeWriteChannel();
    QElapsedTimer finishing;
    finishing.start();
    qint64 lastUi = -1000;
    while (proc.state() == QProcess::Running) {
        proc.waitForFinished(200);
        err += proc.readAllStandardError();
        proc.readAllStandardOutput();
        if (cancelled(cancel)) {
            proc.kill();
            proc.waitForFinished(2000);
            return QStringLiteral("Cancelled");
        }
        if (progress && finishing.elapsed() - lastUi >= 500) {
            lastUi = finishing.elapsed();
            progress(total, total, QStringLiteral("Finishing encode %1s").arg(finishing.elapsed() / 1000));
        }
    }
    err += proc.readAllStandardError();
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
        return QString::fromUtf8(err.right(800)).trimmed().isEmpty()
                   ? QStringLiteral("FFmpeg encoding failed")
                   : QString::fromUtf8(err.right(800)).trimmed();
    return {};
}

double parseRate(const QString& raw) {
    const QStringList parts = raw.split(QLatin1Char('/'));
    if (parts.size() == 2) {
        bool okA = false, okB = false;
        const double a = parts[0].toDouble(&okA);
        const double b = parts[1].toDouble(&okB);
        if (okA && okB && b > 0) return a / b;
    }
    bool ok = false;
    const double v = raw.toDouble(&ok);
    return ok ? v : 0.0;
}

struct Probe {
    int width = 0;
    int height = 0;
    double fps = 15.0;
    int frames = -1;
    double duration = 0.0;
};

Probe probeVideo(const Config& cfg, const QString& path) {
    Probe probe;
    const QString ffprobe = resolveFfprobe(cfg);
    if (!ffprobe.isEmpty()) {
        QProcess proc;
        hideConsole(proc);
        proc.start(ffprobe, {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-select_streams"),
                             QStringLiteral("v:0"), QStringLiteral("-show_entries"),
                             QStringLiteral("stream=width,height,r_frame_rate,avg_frame_rate,nb_frames"),
                             QStringLiteral("-show_entries"), QStringLiteral("format=duration"),
                             QStringLiteral("-of"), QStringLiteral("json"), path});
        if (proc.waitForFinished(15000) && proc.exitCode() == 0) {
            const QJsonObject root = QJsonDocument::fromJson(proc.readAllStandardOutput()).object();
            const QJsonArray streams = root.value(QStringLiteral("streams")).toArray();
            if (!streams.isEmpty()) {
                const QJsonObject s = streams.at(0).toObject();
                probe.width = s.value(QStringLiteral("width")).toInt();
                probe.height = s.value(QStringLiteral("height")).toInt();
                double fps = parseRate(s.value(QStringLiteral("avg_frame_rate")).toString());
                if (fps <= 0.1) fps = parseRate(s.value(QStringLiteral("r_frame_rate")).toString());
                if (fps > 0.1) probe.fps = std::clamp(fps, 0.1, 240.0);
                const QString nb = s.value(QStringLiteral("nb_frames")).toString();
                if (!nb.isEmpty() && nb != QLatin1String("N/A")) probe.frames = nb.toInt();
            }
            probe.duration = root.value(QStringLiteral("format")).toObject().value(QStringLiteral("duration")).toString().toDouble();
            if (probe.frames <= 0 && probe.duration > 0 && probe.fps > 0)
                probe.frames = std::max(1, static_cast<int>(std::lround(probe.duration * probe.fps)));
        }
    }
    return probe;
}

struct GpuEncoder {
    QString codec = QStringLiteral("libx264");
    QString name;
    quint64 vram = 0;
};

bool virtualAdapter(const DXGI_ADAPTER_DESC& desc) {
    const QString name = QString::fromWCharArray(desc.Description).toLower();
    if (desc.VendorId == 0x1414) return true;
    static const char* kSkip[] = {"oray", "idd", "virtual", "indirect", "basic display",
                                  "mirror", "remote", "parsec", "spacedesk"};
    for (const char* word : kSkip) {
        if (name.contains(QLatin1String(word))) return true;
    }
    return false;
}

quint64 usableVram(const DXGI_ADAPTER_DESC& desc) {
    constexpr quint64 kMinDedicated = 256ull * 1024 * 1024;
    if (desc.DedicatedVideoMemory >= kMinDedicated) return desc.DedicatedVideoMemory;
    return desc.SharedSystemMemory / 4;
}

QString codecForVendor(UINT vendor) {
    if (vendor == 0x10DE) return QStringLiteral("h264_nvenc");
    if (vendor == 0x1002) return QStringLiteral("h264_amf");
    if (vendor == 0x8086) return QStringLiteral("h264_qsv");
    return {};
}

bool encoderWorks(const QString& ffmpeg, const QString& codec) {
    static QHash<QString, bool> cache;
    if (cache.contains(codec)) return cache.value(codec);
    if (ffmpeg.isEmpty()) {
        cache.insert(codec, false);
        return false;
    }
    QProcess proc;
    hideConsole(proc);
    proc.start(ffmpeg, {QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                        QStringLiteral("-f"), QStringLiteral("lavfi"),
                        QStringLiteral("-i"), QStringLiteral("color=c=black:s=256x256:r=30:d=0.1"),
                        QStringLiteral("-c:v"), codec, QStringLiteral("-f"), QStringLiteral("null"),
                        QStringLiteral("-")});
    const bool ok = proc.waitForFinished(8000) && proc.exitCode() == 0;
    cache.insert(codec, ok);
    return ok;
}

GpuEncoder pickEncoder(const QString& ffmpeg, int width, int height) {
    GpuEncoder cpu;
    const quint64 need = std::max<quint64>(
        384ull * 1024 * 1024,
        static_cast<quint64>(std::max(1, width)) * static_cast<quint64>(std::max(1, height)) * 16ull);

    IDXGIFactory* factory = nullptr;
    if (FAILED(CreateDXGIFactory(__uuidof(IDXGIFactory), reinterpret_cast<void**>(&factory))) || !factory)
        return cpu;

    QVector<GpuEncoder> found;
    QSet<QString> seen;
    for (UINT i = 0;; ++i) {
        IDXGIAdapter* adapter = nullptr;
        const HRESULT hr = factory->EnumAdapters(i, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND || FAILED(hr) || !adapter) break;
        DXGI_ADAPTER_DESC desc{};
        if (SUCCEEDED(adapter->GetDesc(&desc)) && !virtualAdapter(desc)) {
            const quint64 vram = usableVram(desc);
            const QString codec = codecForVendor(desc.VendorId);
            if (!codec.isEmpty() && vram >= need && !seen.contains(codec)) {
                GpuEncoder gpu;
                gpu.codec = codec;
                gpu.name = QString::fromWCharArray(desc.Description).trimmed();
                gpu.vram = vram;
                found.push_back(gpu);
                seen.insert(codec);
            }
        }
        adapter->Release();
    }
    factory->Release();

    std::sort(found.begin(), found.end(), [](const GpuEncoder& a, const GpuEncoder& b) { return a.vram > b.vram; });
    for (const GpuEncoder& gpu : found) {
        if (encoderWorks(ffmpeg, gpu.codec)) return gpu;
    }
    return cpu;
}

QStringList videoCodecArgs(const GpuEncoder& enc, const Quality& q, int outW, int outH) {
    const QString level = (outW > 1920 || outH > 1080) ? QStringLiteral("5.1") : QStringLiteral("4.0");
    QStringList args;
    if (enc.codec == QLatin1String("h264_nvenc")) {
        const QString preset = q.id == QLatin1String("low") ? QStringLiteral("p1")
                              : q.id == QLatin1String("high") ? QStringLiteral("p6")
                                                              : QStringLiteral("p4");
        args << QStringLiteral("-c:v") << QStringLiteral("h264_nvenc")
             << QStringLiteral("-preset") << preset
             << QStringLiteral("-tune") << QStringLiteral("hq")
             << QStringLiteral("-rc") << QStringLiteral("vbr")
             << QStringLiteral("-cq") << QString::number(q.crf)
             << QStringLiteral("-b:v") << QStringLiteral("0")
             << QStringLiteral("-profile:v") << QStringLiteral("high")
             << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
             << QStringLiteral("-tag:v") << QStringLiteral("avc1");
    } else if (enc.codec == QLatin1String("h264_amf")) {
        const QString quality = q.id == QLatin1String("low") ? QStringLiteral("speed")
                                : q.id == QLatin1String("high") ? QStringLiteral("quality")
                                                                : QStringLiteral("balanced");
        args << QStringLiteral("-c:v") << QStringLiteral("h264_amf")
             << QStringLiteral("-quality") << quality
             << QStringLiteral("-rc") << QStringLiteral("cqp")
             << QStringLiteral("-qp_i") << QString::number(q.crf)
             << QStringLiteral("-qp_p") << QString::number(q.crf)
             << QStringLiteral("-profile:v") << QStringLiteral("high")
             << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
             << QStringLiteral("-tag:v") << QStringLiteral("avc1");
    } else if (enc.codec == QLatin1String("h264_qsv")) {
        const QString preset = q.id == QLatin1String("low") ? QStringLiteral("veryfast")
                              : q.id == QLatin1String("high") ? QStringLiteral("slow")
                                                              : QStringLiteral("medium");
        args << QStringLiteral("-c:v") << QStringLiteral("h264_qsv")
             << QStringLiteral("-preset") << preset
             << QStringLiteral("-global_quality") << QString::number(q.crf)
             << QStringLiteral("-profile:v") << QStringLiteral("high")
             << QStringLiteral("-pix_fmt") << QStringLiteral("nv12")
             << QStringLiteral("-tag:v") << QStringLiteral("avc1");
    } else {
        args << QStringLiteral("-c:v") << QStringLiteral("libx264")
             << QStringLiteral("-profile:v") << QStringLiteral("baseline")
             << QStringLiteral("-level") << level
             << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
             << QStringLiteral("-tag:v") << QStringLiteral("avc1")
             << QStringLiteral("-preset") << q.preset
             << QStringLiteral("-crf") << QString::number(q.crf)
             << QStringLiteral("-threads") << QStringLiteral("0");
    }
    args << QStringLiteral("-movflags") << QStringLiteral("+faststart")
         << QStringLiteral("-brand") << QStringLiteral("mp42")
         << QStringLiteral("-f") << QStringLiteral("mp4");
    return args;
}

}  // namespace

Quality qualityById(const QString& id) {
    const QString key = id.trimmed().toLower();
    if (key == QLatin1String("low")) return {QStringLiteral("low"), QStringLiteral("Low"), 28, QStringLiteral("veryfast"), 1280, 720};
    if (key == QLatin1String("high"))
        return {QStringLiteral("high"), QStringLiteral("High"), 18, QStringLiteral("medium"), kMaxFrameW, kMaxFrameH};
    return {QStringLiteral("medium"), QStringLiteral("Medium"), 23, QStringLiteral("medium"), kMaxFrameW, kMaxFrameH};
}

QString qualityLabel(const QString& id) { return qualityById(id).label; }

QString encodeClip(const EncodeRequest& req, const ProgressFn& progress, const std::atomic<bool>* cancel) {
    if (!req.clip || req.clip->empty()) return QStringLiteral("No frames to save");
    const Quality q = qualityById(req.quality);
    const bool isGif = req.format.compare(QLatin1String("gif"), Qt::CaseInsensitive) == 0;
    Quality gifCap;
    gifCap.maxW = kMaxFrameW;
    gifCap.maxH = kMaxFrameH;
    const Planned plan = planFrames(*req.clip, req.begin, req.end, req.playRate, isGif ? gifCap : q, !isGif);
    if (plan.indices.empty()) return QStringLiteral("Choose valid in/out points.");

    const bool withAudio = !isGif && req.clip->audio && !req.clip->audio->path.isEmpty() && QFileInfo::exists(req.clip->audio->path);
    AudioIn audioIn;
    if (withAudio) {
        const int begin = std::clamp(req.begin, 0, std::max(0, req.clip->frameCount() - 1));
        const int end = std::clamp(req.end, begin + 1, req.clip->frameCount());
        const double fps = req.clip->fps > 0 ? req.clip->fps : 15.0;
        audioIn.path = req.clip->audio->path;
        audioIn.start = begin / fps;
        audioIn.duration = std::max(0.01, (end - begin) / fps);
        audioIn.tempo = tempoChain(req.playRate);
    }

    QStringList filter;
    if (plan.outW != req.clip->width || plan.outH != req.clip->height) {
        filter << QStringLiteral("scale=%1:%2:flags=lanczos").arg(plan.outW).arg(plan.outH);
    } else if ((req.clip->width % 2) || (req.clip->height % 2)) {
        filter << QStringLiteral("crop=%1:%2:0:0").arg(plan.outW).arg(plan.outH);
    }

    QStringList tail;
    if (!withAudio) tail << QStringLiteral("-an");
    if (isGif) {
        QString vf = filter.join(QLatin1Char(','));
        const QString palette = QStringLiteral("split[s0][s1];[s0]palettegen=stats_mode=diff:max_colors=128[p];[s1][p]paletteuse=dither=bayer");
        vf = vf.isEmpty() ? palette : vf + QLatin1Char(',') + palette;
        // palette split uses ';' so it cannot be appended with a comma only. Rebuild properly.
        if (filter.isEmpty()) {
            vf = palette;
        } else {
            vf = filter.join(QLatin1Char(',')) + QStringLiteral("[src];[src]") + palette;
        }
        tail << QStringLiteral("-vf") << vf << QStringLiteral("-loop") << QStringLiteral("0") << req.path;
    } else {
        if (!filter.isEmpty()) tail << QStringLiteral("-vf") << filter.join(QLatin1Char(','));
        if (withAudio) {
            tail << QStringLiteral("-map") << QStringLiteral("0:v:0") << QStringLiteral("-map") << QStringLiteral("1:a:0");
            if (!audioIn.tempo.isEmpty()) tail << QStringLiteral("-af") << audioIn.tempo;
            tail << QStringLiteral("-c:a") << QStringLiteral("aac") << QStringLiteral("-b:a") << QStringLiteral("160k")
                 << QStringLiteral("-ac") << QStringLiteral("2");
        }
        const QString ffmpeg = resolveFfmpeg(req.config);
        if (progress) progress(0, static_cast<int>(plan.indices.size()), QStringLiteral("Checking GPU"));
        const GpuEncoder gpu = pickEncoder(ffmpeg, plan.outW, plan.outH);
        const QString cpuStage = QStringLiteral("Encoding");
        const QString gpuStage = gpu.name.isEmpty()
                                     ? QStringLiteral("Encoding · %1").arg(gpu.codec)
                                     : QStringLiteral("Encoding · %1").arg(gpu.name);
        QStringList args = tail;
        args << videoCodecArgs(gpu, q, plan.outW, plan.outH) << req.path;
        QString err = runFfmpeg(ffmpeg, *req.clip, plan, args, progress, cancel,
                                gpu.codec == QLatin1String("libx264") ? cpuStage : gpuStage,
                                withAudio ? &audioIn : nullptr);
        const bool canceled = cancel && cancel->load();
        if (!err.isEmpty() && !canceled && gpu.codec != QLatin1String("libx264")) {
            if (progress) progress(0, static_cast<int>(plan.indices.size()), QStringLiteral("GPU unavailable, using CPU"));
            QStringList fallback = tail;
            fallback << videoCodecArgs(GpuEncoder{}, q, plan.outW, plan.outH) << req.path;
            err = runFfmpeg(ffmpeg, *req.clip, plan, fallback, progress, cancel, cpuStage,
                            withAudio ? &audioIn : nullptr);
        }
        if (!err.isEmpty()) return err;
        QFileInfo out(req.path);
        if (!out.exists() || out.size() <= 0) return QStringLiteral("File was not written: %1").arg(req.path);
        if (progress) progress(static_cast<int>(plan.indices.size()), static_cast<int>(plan.indices.size()), QStringLiteral("Done"));
        return {};
    }

    const QString err = runFfmpeg(resolveFfmpeg(req.config), *req.clip, plan, tail, progress, cancel,
                                  QStringLiteral("Writing GIF"), nullptr);
    if (!err.isEmpty()) return err;
    QFileInfo out(req.path);
    if (!out.exists() || out.size() <= 0) return QStringLiteral("File was not written: %1").arg(req.path);
    if (progress) progress(static_cast<int>(plan.indices.size()), static_cast<int>(plan.indices.size()), QStringLiteral("Done"));
    return {};
}

ClipPtr importVideo(const ImportRequest& req, const ProgressFn& progress, const std::atomic<bool>* cancel, QString* error) {
    auto fail = [&](const QString& msg) -> ClipPtr {
        if (error) *error = msg;
        return {};
    };
    if (!QFileInfo::exists(req.path)) return fail(QStringLiteral("File not found:\n%1").arg(req.path));
    if (!isVideoFile(req.path)) return fail(QStringLiteral("Unsupported format: %1").arg(QFileInfo(req.path).suffix()));
    const QString ffmpeg = resolveFfmpeg(req.config);
    if (ffmpeg.isEmpty()) return fail(QStringLiteral("FFmpeg was not found. Set the path in Settings."));

    const Probe probe = probeVideo(req.config, req.path);
    if (progress) progress(0, 1, QStringLiteral("Decoding video"));

    double outFps = probe.fps > 0.1 ? probe.fps : 15.0;
    if (probe.frames > req.maxFrames && probe.frames > 0)
        outFps = outFps * (static_cast<double>(req.maxFrames) / probe.frames);

    QStringList vf;
    vf << QStringLiteral("fps=%1").arg(QString::number(outFps, 'f', 4));
    int w = probe.width;
    int h = probe.height;
    if (w <= 0 || h <= 0) return fail(QStringLiteral("Could not read video size. Install ffprobe next to ffmpeg."));
    const int edge = req.maxEdge > 0 ? req.maxEdge : kMaxFrameW;
    const int maxW = std::min(kMaxFrameW, edge);
    const int maxH = std::min(kMaxFrameH, edge);
    if (w > maxW || h > maxH) {
        const double scale = std::min(static_cast<double>(maxW) / w, static_cast<double>(maxH) / h);
        w = std::max(2, static_cast<int>(w * scale) / 2 * 2);
        h = std::max(2, static_cast<int>(h * scale) / 2 * 2);
    } else {
        w = std::max(2, w / 2 * 2);
        h = std::max(2, h / 2 * 2);
    }
    vf << QStringLiteral("scale=%1:%2:flags=lanczos").arg(w).arg(h);

    QProcess proc;
    hideConsole(proc);
    proc.setProcessChannelMode(QProcess::SeparateChannels);
    QStringList args{QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                     QStringLiteral("-i"), req.path, QStringLiteral("-an"), QStringLiteral("-vf"),
                     vf.join(QLatin1Char(',')), QStringLiteral("-f"), QStringLiteral("rawvideo"),
                     QStringLiteral("-pix_fmt"), QStringLiteral("bgra"), QStringLiteral("pipe:1")};
    proc.start(ffmpeg, args);
    if (!proc.waitForStarted(8000)) return fail(QStringLiteral("Failed to start FFmpeg."));

    const int frameBytes = w * h * 4;
    if (frameBytes <= 0) return fail(QStringLiteral("Invalid video size"));

    auto clip = std::make_shared<Clip>();
    clip->reset(w, h, outFps);
    const int expected = probe.frames > 0 ? std::min(probe.frames, req.maxFrames) : req.maxFrames;

    QByteArray pending;
    pending.reserve(frameBytes * 2);
    int offset = 0;
    QByteArray err;
    bool failed = false;
    while (true) {
        if (cancelled(cancel)) {
            proc.kill();
            proc.waitForFinished(2000);
            return fail(QStringLiteral("Import cancelled"));
        }
        proc.waitForReadyRead(40);
        pending.append(proc.readAllStandardOutput());
        err += proc.readAllStandardError();
        bool cacheFailed = false;
        while (pending.size() - offset >= frameBytes) {
            if (!clip->appendCopy(reinterpret_cast<const uint8_t*>(pending.constData() + offset), w * 4)) {
                cacheFailed = true;
                proc.kill();
                break;
            }
            offset += frameBytes;
            if (offset > (1 << 20)) {
                pending.remove(0, offset);
                offset = 0;
            }
            if (progress && (clip->frameCount() % 4 == 0))
                progress(clip->frameCount(), std::max(expected, clip->frameCount()), QStringLiteral("Loading frames"));
            if (clip->frameCount() >= req.maxFrames) {
                proc.kill();
                break;
            }
        }
        if (cacheFailed) {
            const QString why = clip->storeError();
            return fail(why.isEmpty() ? QStringLiteral("Not enough disk space") : why);
        }
        if (clip->frameCount() >= req.maxFrames) break;
        if (proc.state() == QProcess::NotRunning && proc.bytesAvailable() == 0 && pending.size() - offset < frameBytes)
            break;
    }
    if (proc.state() != QProcess::NotRunning) {
        proc.kill();
        proc.waitForFinished(2000);
    } else if (proc.exitCode() != 0 && clip->empty()) {
        failed = true;
    }
    if (cancelled(cancel)) return fail(QStringLiteral("Import cancelled"));
    if (failed || clip->empty()) {
        const QString detail = QString::fromUtf8(err.right(800)).trimmed();
        return fail(detail.isEmpty() ? QStringLiteral("No frames extracted from video") : detail);
    }
    clip->seal();
    if (progress) progress(clip->frameCount(), clip->frameCount(), QStringLiteral("Done"));
    return clip;
}

}  // namespace er
