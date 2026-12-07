#include "AudioCapture.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

namespace er {
namespace {

bool isFloatFormat(const WAVEFORMATEX* fmt) {
    if (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    if (fmt->wFormatTag != WAVE_FORMAT_EXTENSIBLE || fmt->cbSize < 22) return false;
    const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
    return ext->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT && ext->SubFormat.Data2 == 0 && ext->SubFormat.Data3 == 0x0010;
}

bool isPcmFormat(const WAVEFORMATEX* fmt) {
    if (fmt->wFormatTag == WAVE_FORMAT_PCM) return true;
    if (fmt->wFormatTag != WAVE_FORMAT_EXTENSIBLE || fmt->cbSize < 22) return false;
    const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
    return ext->SubFormat.Data1 == WAVE_FORMAT_PCM && ext->SubFormat.Data2 == 0 && ext->SubFormat.Data3 == 0x0010;
}

void writeU16(QFile& file, quint16 v) {
    const char b[2] = {static_cast<char>(v & 0xff), static_cast<char>((v >> 8) & 0xff)};
    file.write(b, 2);
}

void writeU32(QFile& file, quint32 v) {
    const char b[4] = {static_cast<char>(v & 0xff), static_cast<char>((v >> 8) & 0xff),
                       static_cast<char>((v >> 16) & 0xff), static_cast<char>((v >> 24) & 0xff)};
    file.write(b, 4);
}

void writeWavHeader(QFile& file, int sampleRate, quint32 dataBytes) {
    file.write("RIFF", 4);
    writeU32(file, 36 + dataBytes);
    file.write("WAVEfmt ", 8);
    writeU32(file, 16);
    writeU16(file, 1);
    writeU16(file, 2);
    writeU32(file, static_cast<quint32>(sampleRate));
    writeU32(file, static_cast<quint32>(sampleRate) * 4);
    writeU16(file, 4);
    writeU16(file, 16);
    file.write("data", 4);
    writeU32(file, dataBytes);
}

int16_t toS16(float x) {
    x = std::clamp(x, -1.f, 1.f);
    return static_cast<int16_t>(std::lrintf(x * 32767.f));
}

}  // namespace

SystemAudioRecorder::~SystemAudioRecorder() { stop(); }

bool SystemAudioRecorder::start(const QString& wavPath) {
    stop();
    path_ = wavPath;
    error_.clear();
    hasAudio_ = false;
    stop_.store(false);
    {
        std::lock_guard lock(mu_);
        initDone_ = false;
        initOk_ = false;
    }
    thread_ = std::thread([this] { run(); });
    std::unique_lock lock(mu_);
    cv_.wait_for(lock, std::chrono::seconds(2), [&] { return initDone_; });
    if (initOk_) return true;
    if (error_.isEmpty()) error_ = QStringLiteral("System audio did not start");
    lock.unlock();
    stop();
    return false;
}

void SystemAudioRecorder::stop() {
    stop_.store(true);
    if (thread_.joinable()) thread_.join();
}

void SystemAudioRecorder::run() {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninit = co == S_OK || co == S_FALSE;

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioClient* client = nullptr;
    IAudioCaptureClient* capture = nullptr;
    WAVEFORMATEX* mix = nullptr;

    auto finishInit = [&](bool ok, const QString& err) {
        std::lock_guard lock(mu_);
        initOk_ = ok;
        if (!ok) error_ = err;
        initDone_ = true;
        cv_.notify_one();
    };
    auto release = [&] {
        if (mix) CoTaskMemFree(mix);
        if (capture) capture->Release();
        if (client) client->Release();
        if (device) device->Release();
        if (enumerator) enumerator->Release();
        if (uninit) CoUninitialize();
    };

    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                  reinterpret_cast<void**>(&enumerator));
    if (FAILED(hr) || !enumerator) {
        finishInit(false, QStringLiteral("No audio device enumerator"));
        release();
        return;
    }
    hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    if (FAILED(hr) || !device) {
        finishInit(false, QStringLiteral("No default playback device"));
        release();
        return;
    }
    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client));
    if (FAILED(hr) || !client) {
        finishInit(false, QStringLiteral("Could not open the playback device"));
        release();
        return;
    }
    hr = client->GetMixFormat(&mix);
    if (FAILED(hr) || !mix) {
        finishInit(false, QStringLiteral("Could not read the playback format"));
        release();
        return;
    }
    const bool isFloat = isFloatFormat(mix);
    const bool isPcm = !isFloat && isPcmFormat(mix);
    const int bits = mix->wBitsPerSample;
    const int channels = mix->nChannels;
    const int rate = static_cast<int>(mix->nSamplesPerSec);
    const int block = mix->nBlockAlign;
    if ((!isFloat && !isPcm) || channels < 1 || rate < 8000 || block < channels || (bits != 16 && bits != 32)) {
        finishInit(false, QStringLiteral("Unsupported playback format"));
        release();
        return;
    }

    REFERENCE_TIME period = 0;
    client->GetDevicePeriod(&period, nullptr);
    if (period <= 0) period = 200000;
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, period, 0, mix, nullptr);
    if (FAILED(hr)) {
        finishInit(false, QStringLiteral("System audio loopback is unavailable"));
        release();
        return;
    }
    hr = client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&capture));
    if (FAILED(hr) || !capture) {
        finishInit(false, QStringLiteral("Could not start system audio capture"));
        release();
        return;
    }
    hr = client->Start();
    if (FAILED(hr)) {
        finishInit(false, QStringLiteral("Could not start system audio capture"));
        release();
        return;
    }
    LARGE_INTEGER qpcFreq{};
    LARGE_INTEGER qpcOrigin{};
    QueryPerformanceFrequency(&qpcFreq);
    QueryPerformanceCounter(&qpcOrigin);

    QFile file(path_);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        client->Stop();
        finishInit(false, QStringLiteral("Could not write the audio file"));
        release();
        return;
    }
    writeWavHeader(file, rate, 0);
    finishInit(true, {});

    quint32 dataBytes = 0;
    HRESULT loopHr = S_OK;
    std::vector<char> chunk;
    while (!stop_.load()) {
        UINT32 packet = 0;
        loopHr = capture->GetNextPacketSize(&packet);
        if (FAILED(loopHr)) break;
        if (packet == 0) {
            Sleep(4);
            continue;
        }
        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        UINT64 qpcPos = 0;
        loopHr = capture->GetBuffer(&data, &frames, &flags, nullptr, &qpcPos);
        if (FAILED(loopHr)) break;
        if (qpcPos != 0 && qpcFreq.QuadPart > 0) {
            const double packetSec = static_cast<double>(static_cast<LONGLONG>(qpcPos) - qpcOrigin.QuadPart) / static_cast<double>(qpcFreq.QuadPart);
            const qint64 expected = static_cast<qint64>(std::llround(packetSec * rate));
            const qint64 written = static_cast<qint64>(dataBytes / 4);
            if (expected > written) {
                qint64 gap = expected - written;
                QByteArray zeros(65536, 0);
                while (gap > 0) {
                    const int n = static_cast<int>(std::min<qint64>(gap, 16384));
                    if (file.write(zeros.constData(), n * 4) != n * 4) {
                        capture->ReleaseBuffer(frames);
                        loopHr = E_FAIL;
                        break;
                    }
                    dataBytes += static_cast<quint32>(n) * 4;
                    gap -= n;
                }
                if (FAILED(loopHr)) break;
            }
        }
        const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr;
        const int bytesPerSample = bits / 8;
        chunk.resize(static_cast<size_t>(frames) * 4);
        auto* dst = reinterpret_cast<int16_t*>(chunk.data());
        for (UINT32 i = 0; i < frames; ++i) {
            const BYTE* frame = silent ? nullptr : data + static_cast<size_t>(i) * block;
            auto sample = [&](int ch) -> float {
                if (!frame || ch >= channels) return 0.f;
                const BYTE* p = frame + static_cast<size_t>(ch) * bytesPerSample;
                if (isFloat) return *reinterpret_cast<const float*>(p);
                if (bits == 16) return static_cast<float>(*reinterpret_cast<const int16_t*>(p)) / 32768.f;
                return static_cast<float>(*reinterpret_cast<const int32_t*>(p)) / 2147483648.f;
            };
            const float left = sample(0);
            const float right = channels > 1 ? sample(1) : left;
            dst[i * 2] = toS16(left);
            dst[i * 2 + 1] = toS16(right);
        }
        const qint64 nbytes = static_cast<qint64>(frames) * 4;
        if (file.write(chunk.data(), nbytes) != nbytes) {
            capture->ReleaseBuffer(frames);
            break;
        }
        dataBytes += static_cast<quint32>(nbytes);
        capture->ReleaseBuffer(frames);
    }

    client->Stop();
    if (file.seek(0)) writeWavHeader(file, rate, dataBytes);
    file.close();
    hasAudio_ = dataBytes > 0 && QFileInfo::exists(path_);
    if (!hasAudio_) {
        error_ = FAILED(loopHr) ? QStringLiteral("System audio capture failed (0x%1)").arg(static_cast<uint32_t>(loopHr), 8, 16, QLatin1Char('0'))
                                 : QStringLiteral("System audio was empty");
    }
    release();
}

}  // namespace er
