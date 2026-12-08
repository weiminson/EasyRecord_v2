#include "Types.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <windows.h>

#include <cstring>
#include <mutex>
#include <vector>

namespace er {
namespace {

constexpr qint64 kWindow = 64ll * 1024 * 1024;
constexpr qint64 kDiskReserve = 1024ll * 1024 * 1024;
constexpr qint64 kMaxFrameBytes = 512ll * 1024 * 1024;

QString winError(const char* what) {
    return QStringLiteral("%1 (%2)").arg(QLatin1String(what)).arg(GetLastError());
}

}  // namespace

struct FrameStore::Impl {
    mutable std::mutex mu;
    QString path;
    QString error;
    HANDLE file = INVALID_HANDLE_VALUE;
    HANDLE mapping = nullptr;
    void* writeView = nullptr;
    void* readView = nullptr;
    qint64 writeOff = 0;
    qint64 writeLen = 0;
    qint64 readOff = 0;
    qint64 readLen = 0;
    qint64 allocated = 0;
    qint64 granularity = 65536;
    int frameBytes = 0;
    int count = 0;

    ~Impl() { close(); }

    void unmapWrite(bool flush) {
        if (!writeView) return;
        if (flush) FlushViewOfFile(writeView, 0);
        UnmapViewOfFile(writeView);
        writeView = nullptr;
        writeOff = 0;
        writeLen = 0;
    }

    void unmapRead() {
        if (!readView) return;
        UnmapViewOfFile(readView);
        readView = nullptr;
        readOff = 0;
        readLen = 0;
    }

    void close() {
        unmapWrite(true);
        unmapRead();
        if (mapping) {
            CloseHandle(mapping);
            mapping = nullptr;
        }
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
            file = INVALID_HANDLE_VALUE;
        }
        allocated = 0;
        count = 0;
    }

    bool openFile() {
        close();
        const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath(QStringLiteral("EasyRecord"));
        QDir().mkpath(dir);
        path = QDir(dir).filePath(QStringLiteral("frames_%1_%2.bin")
                                      .arg(QDateTime::currentMSecsSinceEpoch())
                                      .arg(reinterpret_cast<quintptr>(this), 0, 16));
        file = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            error = QStringLiteral("Could not create the frame cache on disk");
            return false;
        }
        SYSTEM_INFO info{};
        GetSystemInfo(&info);
        if (info.dwAllocationGranularity > 0) granularity = info.dwAllocationGranularity;
        return true;
    }

    bool diskHasRoom(qint64 extra) const {
        ULARGE_INTEGER avail{};
        const QString dir = QFileInfo(path).absolutePath();
        if (!GetDiskFreeSpaceExW(reinterpret_cast<LPCWSTR>(dir.utf16()), &avail, nullptr, nullptr)) return true;
        return static_cast<qint64>(avail.QuadPart) >= extra + kDiskReserve;
    }

    bool grow(qint64 minSize) {
        if (minSize <= allocated) return true;
        qint64 target = minSize;
        if (allocated > 0) {
            const qint64 step = allocated > (1ll << 30) ? allocated + (1ll << 30) : allocated * 2;
            if (step > target && diskHasRoom(step - allocated)) target = step;
        }
        if (!diskHasRoom(target - allocated)) {
            error = QStringLiteral("Not enough disk space");
            return false;
        }
        unmapWrite(true);
        unmapRead();
        if (mapping) {
            CloseHandle(mapping);
            mapping = nullptr;
        }
        const qint64 newSize = (target + granularity - 1) & ~(granularity - 1);
        HANDLE next = CreateFileMappingW(file, nullptr, PAGE_READWRITE, static_cast<DWORD>(newSize >> 32),
                                          static_cast<DWORD>(newSize & 0xffffffffu), nullptr);
        if (!next) {
            error = winError("Could not grow the frame cache");
            if (allocated > 0) {
                mapping = CreateFileMappingW(file, nullptr, PAGE_READWRITE, static_cast<DWORD>(allocated >> 32),
                                              static_cast<DWORD>(allocated & 0xffffffffu), nullptr);
            }
            return false;
        }
        mapping = next;
        allocated = newSize;
        return true;
    }

    bool mapWindow(qint64 frameOff, void** view, qint64* off, qint64* len, bool writable) {
        const qint64 frameEnd = frameOff + frameBytes;
        if (*view && frameOff >= *off && frameEnd <= *off + *len) return true;
        if (*view) {
            if (writable) FlushViewOfFile(*view, 0);
            UnmapViewOfFile(*view);
            *view = nullptr;
        }
        const qint64 viewOff = frameOff & ~(granularity - 1);
        qint64 viewEnd = viewOff + kWindow;
        if (viewEnd < frameEnd) viewEnd = (frameEnd + granularity - 1) & ~(granularity - 1);
        if (writable) {
            if (!grow(viewEnd)) return false;
        } else if (viewEnd > allocated) {
            viewEnd = allocated;
        }
        if (viewEnd <= viewOff || frameEnd > allocated) {
            error = QStringLiteral("Frame cache is incomplete");
            return false;
        }
        const DWORD access = writable ? FILE_MAP_WRITE : FILE_MAP_READ;
        void* mapped = MapViewOfFile(mapping, access, static_cast<DWORD>(viewOff >> 32),
                                     static_cast<DWORD>(viewOff & 0xffffffffu), static_cast<SIZE_T>(viewEnd - viewOff));
        if (!mapped) {
            error = winError("Could not map the frame cache");
            return false;
        }
        *view = mapped;
        *off = viewOff;
        *len = viewEnd - viewOff;
        return true;
    }

    uint8_t* writeAt(qint64 frameOff) {
        if (!mapWindow(frameOff, &writeView, &writeOff, &writeLen, true)) return nullptr;
        return static_cast<uint8_t*>(writeView) + (frameOff - writeOff);
    }

    const uint8_t* readAt(qint64 frameOff) {
        if (!mapWindow(frameOff, &readView, &readOff, &readLen, false)) return nullptr;
        return static_cast<const uint8_t*>(readView) + (frameOff - readOff);
    }
};

FrameStore::FrameStore() : impl_(std::make_unique<Impl>()) {}

FrameStore::~FrameStore() = default;

void FrameStore::reset(int frameBytes) {
    std::lock_guard lock(impl_->mu);
    impl_->error.clear();
    impl_->frameBytes = 0;
    impl_->count = 0;
    if (frameBytes <= 0 || static_cast<qint64>(frameBytes) > kMaxFrameBytes) {
        impl_->close();
        impl_->error = QStringLiteral("Frame is too large to cache");
        return;
    }
    if (!impl_->openFile()) return;
    impl_->frameBytes = frameBytes;
}

bool FrameStore::append(const uint8_t* src, int srcStride, int width, int height, int stride) {
    std::lock_guard lock(impl_->mu);
    if (!src || impl_->file == INVALID_HANDLE_VALUE || impl_->frameBytes <= 0 || width <= 0 || height <= 0) {
        if (impl_->error.isEmpty()) impl_->error = QStringLiteral("Frame cache is not ready");
        return false;
    }
    const qint64 frameOff = static_cast<qint64>(impl_->count) * impl_->frameBytes;
    uint8_t* dst = impl_->writeAt(frameOff);
    if (!dst) return false;
    if (srcStride == stride) {
        std::memcpy(dst, src, static_cast<size_t>(impl_->frameBytes));
    } else {
        for (int y = 0; y < height; ++y) {
            std::memcpy(dst + static_cast<size_t>(y) * stride, src + static_cast<size_t>(y) * srcStride,
                        static_cast<size_t>(stride));
        }
    }
    ++impl_->count;
    return true;
}

void FrameStore::seal() {
    std::lock_guard lock(impl_->mu);
    impl_->unmapWrite(true);
}

int FrameStore::count() const {
    std::lock_guard lock(impl_->mu);
    return impl_->count;
}

const uint8_t* FrameStore::frame(int index) const {
    std::lock_guard lock(impl_->mu);
    thread_local std::vector<uint8_t> buf;
    if (index < 0 || index >= impl_->count || impl_->frameBytes <= 0) return nullptr;
    if (buf.size() < static_cast<size_t>(impl_->frameBytes)) buf.resize(static_cast<size_t>(impl_->frameBytes));
    impl_->unmapWrite(true);
    const qint64 frameOff = static_cast<qint64>(index) * impl_->frameBytes;
    const uint8_t* src = impl_->readAt(frameOff);
    if (!src) {
        std::memset(buf.data(), 0, static_cast<size_t>(impl_->frameBytes));
        return buf.data();
    }
    std::memcpy(buf.data(), src, static_cast<size_t>(impl_->frameBytes));
    return buf.data();
}

QString FrameStore::error() const {
    std::lock_guard lock(impl_->mu);
    return impl_->error;
}

Clip::~Clip() = default;

int Clip::frameCount() const { return store_.count(); }

const uint8_t* Clip::frame(int i) const { return store_.frame(i); }

void Clip::reset(int w, int h, double captureFps) {
    width = std::max(1, w);
    height = std::max(1, h);
    stride = width * 4;
    fps = captureFps > 0 ? captureFps : 15.0;
    const qint64 bytes = static_cast<qint64>(stride) * height;
    store_.reset(bytes > 0 && bytes <= 0x7fffffff ? static_cast<int>(bytes) : 0);
}

bool Clip::appendCopy(const uint8_t* src, int srcStride) { return store_.append(src, srcStride, width, height, stride); }

void Clip::seal() { store_.seal(); }

QString Clip::storeError() const { return store_.error(); }

}  // namespace er
