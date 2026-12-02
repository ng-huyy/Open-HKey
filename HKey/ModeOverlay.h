#pragma once
#include <windows.h>

namespace hkey {
// Luồng riêng xử lý giải mã PNG, vẽ, bộ hẹn giờ và trạng thái chuyển động.
// Luồng bàn phím chỉ gửi thông điệp khi chế độ thực sự thay đổi.
class ModeOverlay {
public:
    ~ModeOverlay() { stop(); }
    static void enableDpiAwareness();
    bool start(HINSTANCE instance);
    void show(bool vietnamese);
    void dismiss();
    void stop();

private:
    static unsigned __stdcall threadMain(void* self);
    static LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
    void run();
    void begin(bool vietnamese);
    void tick();
    void hide();
    bool loadBadges(UINT dpi);
    void releaseBadges();

    HINSTANCE instance_ = nullptr;
    HANDLE thread_ = nullptr;
    HANDLE ready_ = nullptr;
    unsigned threadId_ = 0;
    HWND hwnd_ = nullptr;
    HDC canvas_[2] = {};
    HBITMAP bitmap_[2] = {};
    HGDIOBJ original_[2] = {};
    UINT dpi_ = 0;
    int width_ = 0;
    int height_ = 0;
    int x_ = 0;
    double startY_ = 0;
    double endY_ = 0;
    int mode_ = 0;
    ULONGLONG started_ = 0;
};
}
