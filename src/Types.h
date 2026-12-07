#pragma once

#include <QFile>
#include <QString>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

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

// One recording or imported clip. Frames are separate buffers so growing the
// list never copies earlier frames. Memory layout is tightly packed BGRA.
struct Clip {
    int width = 0;
    int height = 0;
    int stride = 0;
    double fps = 15.0;
    std::shared_ptr<AudioTake> audio;
    std::vector<std::vector<uint8_t>> frames;

    int frameCount() const { return static_cast<int>(frames.size()); }
    int frameBytes() const { return stride * height; }
    bool empty() const { return frames.empty(); }

    const uint8_t* frame(int i) const { return frames[static_cast<size_t>(i)].data(); }

    void reset(int w, int h, double captureFps) {
        width = std::max(1, w);
        height = std::max(1, h);
        stride = width * 4;
        fps = captureFps > 0 ? captureFps : 15.0;
        frames.clear();
    }

    void appendCopy(const uint8_t* src, int srcStride) {
        std::vector<uint8_t> dst(static_cast<size_t>(frameBytes()));
        if (srcStride == stride) {
            std::memcpy(dst.data(), src, dst.size());
        } else {
            const int row = stride;
            for (int y = 0; y < height; ++y) {
                std::memcpy(dst.data() + static_cast<size_t>(y) * row,
                            src + static_cast<size_t>(y) * srcStride,
                            static_cast<size_t>(row));
            }
        }
        frames.push_back(std::move(dst));
    }
};

using ClipPtr = std::shared_ptr<Clip>;

}  // namespace er
