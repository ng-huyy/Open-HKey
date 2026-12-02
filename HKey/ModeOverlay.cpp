#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ModeOverlay.h"
#include "OverlayMotion.h"
#include "OverlayResources.h"
#include <objidl.h>
namespace Gdiplus { using std::min; using std::max; }
#pragma warning(push)
#pragma warning(disable: 4458)
#include <gdiplus.h>
#pragma warning(pop)
#include <process.h>
#include <cmath>
#include <cstring>

namespace hkey {
namespace {
const wchar_t OverlayClass[] = L"HKey.Mode.Overlay";
const UINT ShowModeMessage = WM_APP + 70;
const UINT HideModeMessage = WM_APP + 71;

UINT primaryDpi(HMONITOR monitor) {
    UINT x = 96, y = 96;
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (shcore) {
        typedef HRESULT(WINAPI* GetDpi)(HMONITOR, int, UINT*, UINT*);
        const auto getDpi = reinterpret_cast<GetDpi>(GetProcAddress(shcore, "GetDpiForMonitor"));
        if (getDpi && FAILED(getDpi(monitor, 0, &x, &y))) x = 96;
        FreeLibrary(shcore);
    }
    return x ? x : 96;
}

HBITMAP decodeBadge(HINSTANCE instance, int resource, int width, int height) {
    HRSRC entry = FindResourceW(instance, MAKEINTRESOURCEW(resource), RT_RCDATA);
    if (!entry) return nullptr;
    const DWORD bytes = SizeofResource(instance, entry);
    const void* source = LockResource(LoadResource(instance, entry));
    if (!bytes || !source) return nullptr;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory) return nullptr;
    void* destination = GlobalLock(memory);
    if (!destination) { GlobalFree(memory); return nullptr; }
    std::memcpy(destination, source, bytes);
    GlobalUnlock(memory);
    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream))) {
        GlobalFree(memory);
        return nullptr;
    }
    HBITMAP result = nullptr;
    {
        Gdiplus::Bitmap png(stream);
        if (png.GetLastStatus() == Gdiplus::Ok) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void* pixels = nullptr;
            result = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
            if (result) {
                std::memset(pixels, 0, static_cast<size_t>(width) * height * 4);
                Gdiplus::Bitmap target(width, height, width * 4, PixelFormat32bppPARGB,
                    static_cast<BYTE*>(pixels));
                Gdiplus::Graphics graphics(&target);
                graphics.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
                graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                if (graphics.DrawImage(&png, 0, 0, width, height) != Gdiplus::Ok) {
                    DeleteObject(result);
                    result = nullptr;
                }
            }
        }
    }
    stream->Release();
    return result;
}
}

void ModeOverlay::enableDpiAwareness() {
    typedef BOOL(WINAPI* SetContext)(HANDLE);
    const auto setContext = reinterpret_cast<SetContext>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"));
    if (setContext && setContext(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) return;
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (shcore) {
        typedef HRESULT(WINAPI* SetAwareness)(int);
        const auto setAwareness = reinterpret_cast<SetAwareness>(
            GetProcAddress(shcore, "SetProcessDpiAwareness"));
        if (setAwareness) setAwareness(2); 
        FreeLibrary(shcore);
    } else {
        SetProcessDPIAware();
    }
}

bool ModeOverlay::start(HINSTANCE instance) {
    if (thread_) return true;
    instance_ = instance;
    ready_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ready_) return false;
    thread_ = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, threadMain, this, 0, &threadId_));
    if (!thread_) { CloseHandle(ready_); ready_ = nullptr; return false; }
    const bool ready = WaitForSingleObject(ready_, 5000) == WAIT_OBJECT_0;
    if (!ready || !hwnd_) { stop(); return false; }
    return true;
}
void ModeOverlay::show(bool vietnamese) {
    if (thread_) PostThreadMessageW(threadId_, ShowModeMessage, vietnamese ? 1 : 0, 0);
}
void ModeOverlay::dismiss() {
    if (thread_) PostThreadMessageW(threadId_, HideModeMessage, 0, 0);
}
void ModeOverlay::stop() {
    if (thread_) {
        PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
        WaitForSingleObject(thread_, INFINITE);
        CloseHandle(thread_);
        thread_ = nullptr;
    }
    if (ready_) { CloseHandle(ready_); ready_ = nullptr; }
}
unsigned __stdcall ModeOverlay::threadMain(void* self) {
    static_cast<ModeOverlay*>(self)->run();
    return 0;
}
LRESULT CALLBACK ModeOverlay::procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    auto self = reinterpret_cast<ModeOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<ModeOverlay*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (message == WM_NCHITTEST) return HTTRANSPARENT;
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (message == WM_TIMER && wparam == 1 && self) { self->tick(); return 0; }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}
void ModeOverlay::run() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR gdiplus = 0;
    if (Gdiplus::GdiplusStartup(&gdiplus, &input, nullptr) != Gdiplus::Ok) {
        SetEvent(ready_);
        if (SUCCEEDED(com)) CoUninitialize();
        return;
    }
    WNDCLASSW type{};
    type.hInstance = instance_;
    type.lpfnWndProc = procedure;
    type.lpszClassName = OverlayClass;
    if (RegisterClassW(&type)) {
        hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE |
            WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW, OverlayClass, L"HKey Mode", WS_POPUP,
            0, 0, 0, 0, nullptr, nullptr, instance_, this);
    }
    SetEvent(ready_);
    if (hwnd_) {
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (!message.hwnd && (message.message == ShowModeMessage || message.message == HideModeMessage)) {
                UINT action = message.message;
                WPARAM mode = message.wParam;
                while (PeekMessageW(&message, nullptr, ShowModeMessage, HideModeMessage, PM_REMOVE)) {
                    action = message.message;
                    mode = message.wParam;
                }
                if (action == ShowModeMessage) begin(mode != 0); else hide();
            } else {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        hide();
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    releaseBadges();
    UnregisterClassW(OverlayClass, instance_);
    Gdiplus::GdiplusShutdown(gdiplus);
    if (SUCCEEDED(com)) CoUninitialize();
}
void ModeOverlay::releaseBadges() {
    for (int i = 0; i < 2; ++i) {
        if (canvas_[i]) {
            SelectObject(canvas_[i], original_[i]);
            DeleteDC(canvas_[i]);
            canvas_[i] = nullptr;
        }
        if (bitmap_[i]) { DeleteObject(bitmap_[i]); bitmap_[i] = nullptr; }
    }
    dpi_ = 0;
}
bool ModeOverlay::loadBadges(UINT dpi) {
    if (dpi_ == dpi) return true;
    releaseBadges();
    width_ = MulDiv(112, dpi, 96);
    height_ = MulDiv(112, dpi, 96);
    for (int i = 0; i < 2; ++i) {
        bitmap_[i] = decodeBadge(instance_, i ? IDR_BADGE_VI : IDR_BADGE_EN, width_, height_);
        canvas_[i] = CreateCompatibleDC(nullptr);
        if (!bitmap_[i] || !canvas_[i]) { releaseBadges(); return false; }
        original_[i] = SelectObject(canvas_[i], bitmap_[i]);
    }
    dpi_ = dpi;
    return true;
}
void ModeOverlay::begin(bool vietnamese) {
    hide();
    POINT origin{};
    HMONITOR primary = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(primary, &monitor) || !loadBadges(primaryDpi(primary))) return;
    const RECT screen = monitor.rcMonitor; 
    x_ = screen.left + (screen.right - screen.left - width_) / 2;
    startY_ = screen.bottom + height_ / 2.0 + 1.0;
    endY_ = screen.top + (screen.bottom - screen.top) * 0.8;
    mode_ = vietnamese ? 1 : 0;
    started_ = GetTickCount64();
    if (!SetTimer(hwnd_, 1, 16, nullptr)) return;
    tick();
}

void ModeOverlay::hide() {
    if (!hwnd_) return;
    KillTimer(hwnd_, 1);
    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
        SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_HIDEWINDOW);
}

void ModeOverlay::tick() {
    const auto frame = overlayFrame(static_cast<double>(GetTickCount64() - started_), startY_, endY_);
    if (frame.finished) { hide(); return; }
    POINT position{x_, static_cast<LONG>(std::lround(frame.centerY - height_ / 2.0))};
    POINT source{};
    SIZE size{width_, height_};
    // Độ đục tối đa 60%; hệ số chuyển động tiếp tục làm mờ badge về 0.
    const BYTE opacity = static_cast<BYTE>((frame.alpha * 153 + 127) / 255);
    BLENDFUNCTION blend{AC_SRC_OVER, 0, opacity, AC_SRC_ALPHA};
    if (!UpdateLayeredWindow(hwnd_, nullptr, &position, &size, canvas_[mode_], &source,
        0, &blend, ULW_ALPHA)) { hide(); return; }
    SetWindowPos(hwnd_, HWND_TOPMOST, position.x, position.y, width_, height_,
        SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
}
}
