#pragma once
#include <windows.h>
#include <atomic>
#include <string>

namespace hkey {
struct Preferences {
    bool vietnamese = true;
    bool badge = true;
    bool englishUi = false;
};

// Ghi registry trên một luồng riêng để giữ thứ tự lưu và không chặn hook bàn phím.
class AppSettings {
public:
    explicit AppSettings(const wchar_t* key = L"Software\\HKey", const wchar_t* languageFile = nullptr);
    ~AppSettings() { stop(); }
    Preferences load() const;
    bool start();
    bool save(bool vietnamese, bool badge, bool englishUi);
    void stop();

private:
    static unsigned __stdcall worker(void* self);
    void run();
    std::wstring key_;
    std::wstring languageFile_;
    HANDLE changed_ = nullptr;
    HANDLE stopping_ = nullptr;
    HANDLE thread_ = nullptr;
    std::atomic<DWORD> pending_{3};
    std::atomic<bool> dirty_{false};
};
}
