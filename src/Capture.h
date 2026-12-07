#pragma once

#include "Types.h"

#include <QImage>
#include <QRect>
#include <QString>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace er {

QImage grabScreenBgra(const QRect& physical);

struct CaptureState {
    std::atomic<bool> stop{false};
    std::atomic<int> frameCount{0};
    std::atomic<bool> limitReached{false};
    std::atomic<bool> running{false};
    std::mutex clipMu;
    ClipPtr clip = std::make_shared<Clip>();
    QString error;
    std::mutex waitMu;
    std::condition_variable cv;

    void requestStop();
    void run(QRect physical, double fps, std::uint64_t maxBytes, int maxFrames, bool recordSystemAudio);
    QString audioNote;
};

class CaptureSession {
public:
    CaptureSession() = default;
    ~CaptureSession();

    CaptureSession(const CaptureSession&) = delete;
    CaptureSession& operator=(const CaptureSession&) = delete;

    void start(const QRect& physical, double fps, int maxMemoryMb, bool recordSystemAudio, QObject* receiver,
               std::function<void()> onDone);
    void requestStop();
    bool running() const { return state_ && state_->running.load(); }
    int frameCount() const { return state_ ? state_->frameCount.load() : 0; }
    bool limitReached() const { return state_ && state_->limitReached.load(); }
    ClipPtr clip() const;
    QString error() const;
    QString audioNote() const;

private:
    std::shared_ptr<CaptureState> state_;
    std::thread thread_;
};

}  // namespace er
