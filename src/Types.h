#pragma once

#include <QFile>
#include <QString>

#include <cstdint>
#include <memory>

namespace er {

// WAV captured during recording. Removed when the last owner is destroyed.
struct AudioTake {
    QString path;
    ~AudioTake() {
        if (!path.isEmpty()) QFile::remove(path);
    }
    AudioTake() = default;
    AudioTake(const AudioTake&) = delete;
    AudioTake& operator=(const AudioTake&) = delete;
};

// Disk-backed BGRA frames. A temp file is mapped as virtual memory; only the
// window being written or read stays mapped, so the recording lives on disk.
class FrameStore {
public:
    FrameStore();
    ~FrameStore();

    FrameStore(const FrameStore&) = delete;
    FrameStore& operator=(const FrameStore&) = delete;

    void reset(int frameBytes);
    bool append(const uint8_t* src, int srcStride, int width, int height, int stride);
    void seal();
    int count() const;
    const uint8_t* frame(int index) const;
    QString error() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// One recording or imported clip. Pixels live in FrameStore, not in a RAM vector.
struct Clip {
    int width = 0;
    int height = 0;
    int stride = 0;
    double fps = 15.0;
    std::shared_ptr<AudioTake> audio;

    Clip() = default;
    ~Clip();
    Clip(const Clip&) = delete;
    Clip& operator=(const Clip&) = delete;

    int frameCount() const;
    int frameBytes() const { return stride * height; }
    bool empty() const { return frameCount() == 0; }
    const uint8_t* frame(int i) const;
    void reset(int w, int h, double captureFps);
    bool appendCopy(const uint8_t* src, int srcStride);
    void seal();
    QString storeError() const;

private:
    FrameStore store_;
};

using ClipPtr = std::shared_ptr<Clip>;

}  // namespace er
