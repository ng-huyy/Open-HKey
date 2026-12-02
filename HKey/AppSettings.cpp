#define WIN32_LEAN_AND_MEAN
#include "AppSettings.h"
#include <process.h>

namespace hkey {
AppSettings::AppSettings(const wchar_t* key, const wchar_t* languageFile) : key_(key) {
    if (languageFile) {
        languageFile_ = languageFile;
        return;
    }
    // Tìm tệp cạnh HKey.exe, không phụ thuộc thư mục làm việc của lối tắt.
    wchar_t executable[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, executable, _countof(executable));
    if (length == 0 || length >= _countof(executable)) return;
    const std::wstring path(executable, length);
    const auto separator = path.find_last_of(L"\\/");
    if (separator != std::wstring::npos)
        languageFile_ = path.substr(0, separator + 1) + L"lang.ini";
}
Preferences AppSettings::load() const {
    Preferences result;
    // Dùng ngôn ngữ bộ cài cho lần đầu; ưu tiên lựa chọn người dùng đã lưu.
    if (!languageFile_.empty()) {
        wchar_t language[16]{};
        GetPrivateProfileStringW(L"Language", L"Code", L"vi", language,
            _countof(language), languageFile_.c_str());
        result.englishUi = lstrcmpiW(language, L"en") == 0;
    }
    DWORD flags = 0;
    DWORD bytes = sizeof(flags);
    // Lưu các lựa chọn trong cùng một giá trị để luôn đọc được trạng thái nhất quán.
    if (RegGetValueW(HKEY_CURRENT_USER, key_.c_str(), L"Preferences", RRF_RT_REG_DWORD,
        nullptr, &flags, &bytes) == ERROR_SUCCESS && bytes == sizeof(flags) && flags <= 7) {
        result.vietnamese = (flags & 1) != 0;
        result.badge = (flags & 2) != 0;
        result.englishUi = (flags & 4) != 0;
    }
    return result;
}
bool AppSettings::start() {
    if (thread_) return true;
    changed_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    stopping_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (changed_ && stopping_)
        thread_ = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, worker, this, 0, nullptr));
    if (!thread_) { stop(); return false; }
    return true;
}
bool AppSettings::save(bool vietnamese, bool badge, bool englishUi) {
    if (!thread_) return false;
    pending_.store((vietnamese ? 1u : 0u) | (badge ? 2u : 0u) | (englishUi ? 4u : 0u));
    dirty_.store(true);
    return SetEvent(changed_) != FALSE;
}
void AppSettings::stop() {
    if (thread_) {
        SetEvent(stopping_);
        WaitForSingleObject(thread_, INFINITE);
        CloseHandle(thread_);
        thread_ = nullptr;
    }
    if (changed_) { CloseHandle(changed_); changed_ = nullptr; }
    if (stopping_) { CloseHandle(stopping_); stopping_ = nullptr; }
}
unsigned __stdcall AppSettings::worker(void* self) {
    static_cast<AppSettings*>(self)->run();
    return 0;
}
void AppSettings::run() {
    const HANDLE events[] = {stopping_, changed_};
    for (;;) {
        const DWORD wake = WaitForMultipleObjects(2, events, FALSE, INFINITE);
        if (wake == WAIT_FAILED) break;
        // Lưu trạng thái mới nhất kể cả khi người dùng thoát ngay sau khi chuyển đổi.
        if (dirty_.exchange(false)) {
            const DWORD flags = pending_.load();
            HKEY key = nullptr;
            LSTATUS status = RegCreateKeyExW(HKEY_CURRENT_USER, key_.c_str(), 0,
                nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
            if (status == ERROR_SUCCESS) {
                status = RegSetValueExW(key, L"Preferences", 0, REG_DWORD,
                    reinterpret_cast<const BYTE*>(&flags), sizeof(flags));
                RegCloseKey(key);
            }
            if (status != ERROR_SUCCESS)
                OutputDebugStringW(L"HKey: unable to persist preferences.\n");
        }
        if (wake == WAIT_OBJECT_0) break;
    }
}
}
