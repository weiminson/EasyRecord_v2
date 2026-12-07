#pragma once

#include <QString>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace er {

// Records the default playback device (what you hear), not the microphone.
class SystemAudioRecorder {
public:
    SystemAudioRecorder() = default;
    ~SystemAudioRecorder();

    SystemAudioRecorder(const SystemAudioRecorder&) = delete;
    SystemAudioRecorder& operator=(const SystemAudioRecorder&) = delete;

    bool start(const QString& wavPath);
    void stop();
    bool hasAudio() const { return hasAudio_; }
    QString error() const { return error_; }

private:
    void run();

    QString path_;
    QString error_;
    bool hasAudio_ = false;
    std::atomic<bool> stop_{false};
    std::mutex mu_;
    std::condition_variable cv_;
    bool initDone_ = false;
    bool initOk_ = false;
    std::thread thread_;
};

}  // namespace er
