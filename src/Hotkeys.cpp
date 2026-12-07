#include "Hotkeys.h"

#include <QMetaObject>

#include <windows.h>

#include <atomic>
#include <chrono>
#include <thread>

namespace er {
namespace {

constexpr int kF7 = VK_F7;
constexpr int kF8 = VK_F8;
GlobalHotkeys* g_hotkeys = nullptr;
HHOOK g_hook = nullptr;

LRESULT CALLBACK llProc(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) && g_hotkeys) {
        const auto* info = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
        if (info->vkCode == kF7) g_hotkeys->emitKey(true);
        else if (info->vkCode == kF8) g_hotkeys->emitKey(false);
    }
    return CallNextHookEx(g_hook, code, wParam, lParam);
}

}  // namespace

class GlobalHotkeys::Thread {
public:
    std::thread thread;
    std::atomic<bool> run{false};
    DWORD id = 0;
    std::chrono::steady_clock::time_point lastF7{};
    std::chrono::steady_clock::time_point lastF8{};
};

GlobalHotkeys::GlobalHotkeys(QObject* parent) : QObject(parent) {}

GlobalHotkeys::~GlobalHotkeys() { stop(); }

void GlobalHotkeys::start() {
    if (alive_) return;
    alive_ = true;
    thread_ = new Thread();
    thread_->run.store(true);
    g_hotkeys = this;
    thread_->thread = std::thread([this] { threadMain(); });
}

void GlobalHotkeys::stop() {
    alive_ = false;
    if (!thread_) return;
    thread_->run.store(false);
    if (thread_->id) PostThreadMessageW(thread_->id, WM_QUIT, 0, 0);
    if (thread_->thread.joinable()) thread_->thread.join();
    delete thread_;
    thread_ = nullptr;
    g_hotkeys = nullptr;
}

void GlobalHotkeys::emitKey(bool isF7) {
    if (!thread_) return;
    const auto now = std::chrono::steady_clock::now();
    auto& last = isF7 ? thread_->lastF7 : thread_->lastF8;
    if (now - last < std::chrono::milliseconds(180)) return;
    last = now;
    QMetaObject::invokeMethod(this, [this, isF7] {
        if (isF7) emit f7Pressed();
        else emit f8Pressed();
    }, Qt::QueuedConnection);
}

void GlobalHotkeys::threadMain() {
    thread_->id = GetCurrentThreadId();
    g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, llProc, GetModuleHandleW(nullptr), 0);
    RegisterHotKey(nullptr, 1, MOD_NOREPEAT, kF7);
    RegisterHotKey(nullptr, 2, MOD_NOREPEAT, kF8);

    bool prev7 = false;
    bool prev8 = false;
    MSG msg;
    while (thread_->run.load()) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                thread_->run.store(false);
                break;
            }
            if (msg.message == WM_HOTKEY) {
                if (msg.wParam == 1) emitKey(true);
                else if (msg.wParam == 2) emitKey(false);
            } else {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        const bool f7 = (GetAsyncKeyState(kF7) & 0x8000) != 0;
        const bool f8 = (GetAsyncKeyState(kF8) & 0x8000) != 0;
        if (f7 && !prev7) emitKey(true);
        if (f8 && !prev8) emitKey(false);
        prev7 = f7;
        prev8 = f8;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    if (g_hook) {
        UnhookWindowsHookEx(g_hook);
        g_hook = nullptr;
    }
    UnregisterHotKey(nullptr, 1);
    UnregisterHotKey(nullptr, 2);
}

}  // namespace er
