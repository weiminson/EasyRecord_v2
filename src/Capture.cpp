#include "Capture.h"
#include "AudioCapture.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QStandardPaths>

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace er {
namespace {

class GdiGrabber {
public:
    ~GdiGrabber() { release(); }

    bool blit(int x, int y, int w, int h, uint8_t* dst, int dstStride) {
        if (w <= 0 || h <= 0) return false;
        if (!ensure(w, h)) return false;
        if (!BitBlt(mem_, 0, 0, w, h, screen_, x, y, SRCCOPY | CAPTUREBLT)) return false;
        if (dstStride == w * 4) {
            std::memcpy(dst, bits_, static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
        } else {
            for (int row = 0; row < h; ++row) {
                std::memcpy(dst + static_cast<size_t>(row) * dstStride,
                            static_cast<uint8_t*>(bits_) + static_cast<size_t>(row) * static_cast<size_t>(w) * 4,
                            static_cast<size_t>(w) * 4);
            }
        }
        return true;
    }

private:
    bool ensure(int w, int h) {
        if (dib_ && w == w_ && h == h_) return true;
        release();
        screen_ = GetDC(nullptr);
        if (!screen_) return false;
        mem_ = CreateCompatibleDC(screen_);
        if (!mem_) return false;
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        dib_ = CreateDIBSection(screen_, &bi, DIB_RGB_COLORS, &bits_, nullptr, 0);
        if (!dib_ || !bits_) return false;
        old_ = SelectObject(mem_, dib_);
        w_ = w;
        h_ = h;
        return true;
    }

    void release() {
        if (mem_ && old_) SelectObject(mem_, old_);
        if (dib_) DeleteObject(dib_);
        if (mem_) DeleteDC(mem_);
        if (screen_) ReleaseDC(nullptr, screen_);
        dib_ = nullptr;
        mem_ = nullptr;
        screen_ = nullptr;
        old_ = nullptr;
        bits_ = nullptr;
        w_ = h_ = 0;
    }

    HDC screen_ = nullptr;
    HDC mem_ = nullptr;
    HBITMAP dib_ = nullptr;
    HGDIOBJ old_ = nullptr;
    void* bits_ = nullptr;
    int w_ = 0;
    int h_ = 0;
};

class DxgiGrabber {
public:
    bool init(const QRect& region) {
        release();
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        D3D_FEATURE_LEVEL level{};
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0,
                                       D3D11_SDK_VERSION, &device_, &level, &context_);
        if (FAILED(hr)) return false;

        ComPtr<IDXGIDevice> dxgi;
        if (FAILED(device_.As(&dxgi))) return false;
        ComPtr<IDXGIAdapter> adapter;
        if (FAILED(dxgi->GetAdapter(&adapter))) return false;

        for (UINT i = 0;; ++i) {
            ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(i, &output) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_OUTPUT_DESC desc{};
            output->GetDesc(&desc);
            const RECT& d = desc.DesktopCoordinates;
            const bool inside = region.x() >= d.left && region.y() >= d.top &&
                                region.x() + region.width() <= d.right &&
                                region.y() + region.height() <= d.bottom;
            if (!inside) continue;
            ComPtr<IDXGIOutput1> output1;
            if (FAILED(output.As(&output1))) return false;
            if (FAILED(output1->DuplicateOutput(device_.Get(), &dup_))) return false;
            originX_ = d.left;
            originY_ = d.top;

            D3D11_TEXTURE2D_DESC td{};
            td.Width = static_cast<UINT>(region.width());
            td.Height = static_cast<UINT>(region.height());
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_STAGING;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(device_->CreateTexture2D(&td, nullptr, &staging_))) return false;
            region_ = region;
            return true;
        }
        return false;
    }

    // Returns true when a fresh desktop frame was copied. False on timeout or loss.
    enum class Status { Frame, Timeout, Lost };

    Status grab(uint8_t* dst, int dstStride) {
        if (!dup_) return Status::Lost;
        DXGI_OUTDUPL_FRAME_INFO info{};
        ComPtr<IDXGIResource> resource;
        const HRESULT hr = dup_->AcquireNextFrame(0, &info, &resource);
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) return Status::Timeout;
        if (FAILED(hr)) return Status::Lost;

        Status status = Status::Lost;
        ComPtr<ID3D11Texture2D> tex;
        if (SUCCEEDED(resource.As(&tex))) {
            D3D11_BOX box{};
            box.left = static_cast<UINT>(region_.x() - originX_);
            box.top = static_cast<UINT>(region_.y() - originY_);
            box.right = box.left + static_cast<UINT>(region_.width());
            box.bottom = box.top + static_cast<UINT>(region_.height());
            box.back = 1;
            context_->CopySubresourceRegion(staging_.Get(), 0, 0, 0, 0, tex.Get(), 0, &box);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
                const int w = region_.width();
                const int h = region_.height();
                for (int y = 0; y < h; ++y) {
                    std::memcpy(dst + static_cast<size_t>(y) * dstStride,
                                static_cast<uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                                static_cast<size_t>(w) * 4);
                }
                context_->Unmap(staging_.Get(), 0);
                status = Status::Frame;
            }
        }
        dup_->ReleaseFrame();
        return status;
    }

    void release() {
        staging_.Reset();
        dup_.Reset();
        context_.Reset();
        device_.Reset();
    }

private:
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGIOutputDuplication> dup_;
    ComPtr<ID3D11Texture2D> staging_;
    QRect region_;
    int originX_ = 0;
    int originY_ = 0;
};

}  // namespace

QImage grabScreenBgra(const QRect& physical) {
    QImage img(physical.width(), physical.height(), QImage::Format_RGB32);
    if (img.isNull()) return img;
    GdiGrabber gdi;
    if (!gdi.blit(physical.x(), physical.y(), physical.width(), physical.height(), img.bits(), img.bytesPerLine()))
        img.fill(Qt::black);
    return img;
}

void CaptureState::requestStop() {
    stop.store(true);
    cv.notify_all();
}

void CaptureState::run(QRect physical, double fps, std::uint64_t maxBytes, int maxFrames, bool recordSystemAudio) {
    running.store(true);
    fps = std::clamp(fps, 1.0, 120.0);
    if (physical.width() < 2 || physical.height() < 2) {
        error = QStringLiteral("Capture region is too small");
        running.store(false);
        return;
    }

    clip->reset(physical.width(), physical.height(), fps);
    const int frameBytes = clip->frameBytes();
    std::vector<uint8_t> slot(static_cast<size_t>(frameBytes));
    std::vector<uint8_t> held(static_cast<size_t>(frameBytes));
    bool haveHeld = false;

    DxgiGrabber dxgi;
    bool useDxgi = dxgi.init(physical);
    GdiGrabber gdi;

    SystemAudioRecorder audio;
    QString audioPath;
    if (recordSystemAudio) {
        const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath(QStringLiteral("EasyRecord"));
        QDir().mkpath(dir);
        audioPath = QDir(dir).filePath(QStringLiteral("audio_%1.wav").arg(QDateTime::currentMSecsSinceEpoch()));
        if (!audio.start(audioPath)) audioNote = audio.error();
    }

    const auto interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(1.0 / fps));
    auto next = std::chrono::steady_clock::now();
    const auto started = next;

    while (!stop.load()) {
        bool wrote = false;
        if (useDxgi) {
            const auto status = dxgi.grab(slot.data(), clip->stride);
            if (status == DxgiGrabber::Status::Frame) {
                held = slot;
                haveHeld = true;
                wrote = true;
            } else if (status == DxgiGrabber::Status::Timeout && haveHeld) {
                slot = held;
                wrote = true;
            } else if (status == DxgiGrabber::Status::Lost) {
                useDxgi = false;
                dxgi.release();
            }
        }
        if (!wrote) {
            if (!gdi.blit(physical.x(), physical.y(), physical.width(), physical.height(), slot.data(), clip->stride)) {
                error = QStringLiteral("Screen grab failed");
                break;
            }
            held = slot;
            haveHeld = true;
            wrote = true;
        }

        if (stop.load()) break;

        {
            std::lock_guard lock(clipMu);
            clip->appendCopy(slot.data(), clip->stride);
            frameCount.store(clip->frameCount());
        }

        const auto used = static_cast<std::uint64_t>(frameCount.load()) * static_cast<std::uint64_t>(frameBytes);
        if (frameCount.load() >= maxFrames || used >= maxBytes) {
            limitReached.store(true);
            stop.store(true);
            break;
        }

        next += interval;
        const auto now = std::chrono::steady_clock::now();
        if (now > next) {
            next = now;
        } else {
            std::unique_lock lock(waitMu);
            cv.wait_until(lock, next, [&] { return stop.load(); });
        }
    }

    const auto ended = std::chrono::steady_clock::now();
    if (recordSystemAudio) audio.stop();
    const double elapsed = std::chrono::duration<double>(ended - started).count();
    std::lock_guard lock(clipMu);
    if (clip->frameCount() > 0 && elapsed > 0.05) clip->fps = clip->frameCount() / elapsed;
    if (recordSystemAudio && audio.hasAudio() && QFileInfo::exists(audioPath) && QFileInfo(audioPath).size() > 44) {
        auto take = std::make_shared<AudioTake>();
        take->path = audioPath;
        clip->audio = std::move(take);
        audioNote.clear();
    } else if (!audioPath.isEmpty()) {
        QFile::remove(audioPath);
        if (audioNote.isEmpty()) audioNote = audio.error().isEmpty() ? QStringLiteral("System audio was not captured") : audio.error();
    }
    running.store(false);
}

CaptureSession::~CaptureSession() {
    requestStop();
    if (thread_.joinable()) thread_.join();
}

void CaptureSession::start(const QRect& physical, double fps, int maxMemoryMb, bool recordSystemAudio, QObject* receiver,
                           std::function<void()> onDone) {
    requestStop();
    if (thread_.joinable()) thread_.join();
    state_ = std::make_shared<CaptureState>();
    const std::uint64_t maxBytes = static_cast<std::uint64_t>(std::max(256, maxMemoryMb)) * 1024ull * 1024ull;
    constexpr int kMaxFrames = 20000;
    thread_ = std::thread([state = state_, physical, fps, maxBytes, recordSystemAudio, receiver, onDone = std::move(onDone)] {
        state->run(physical, fps, maxBytes, kMaxFrames, recordSystemAudio);
        if (!receiver) return;
        QMetaObject::invokeMethod(receiver, std::move(onDone), Qt::QueuedConnection);
    });
}

void CaptureSession::requestStop() {
    if (state_) state_->requestStop();
}

ClipPtr CaptureSession::clip() const {
    if (!state_) return {};
    std::lock_guard lock(state_->clipMu);
    return state_->clip;
}

QString CaptureSession::error() const {
    if (!state_) return {};
    std::lock_guard lock(state_->clipMu);
    return state_->error;
}

QString CaptureSession::audioNote() const {
    if (!state_) return {};
    std::lock_guard lock(state_->clipMu);
    return state_->audioNote;
}

}  // namespace er
