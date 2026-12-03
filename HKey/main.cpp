#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <array>
#include <string>
#include <vector>
#include "Telex.h"
#include "ControlShiftHotkey.h"
#include "ModeOverlay.h"
#include "AppSettings.h"
#include "UpdateChecker.h"
#include "OverlayResources.h"
#include "ManifestVersion.h"
#include "AppConfig.h"

namespace {
constexpr wchar_t ClassName[] = L"HKey.Tray.Window";
constexpr wchar_t RunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr UINT TrayMessage = WM_APP + 1;
constexpr UINT UpdateResultMessage = WM_APP + 2;
constexpr UINT InstallerResultMessage = WM_APP + 3;
constexpr UINT StartupCommand = 100;
constexpr UINT UpdateCommand = 101;
constexpr UINT ExitCommand = 102;
constexpr UINT ToggleModeCommand = 103;
constexpr UINT BadgeCommand = 104;
constexpr UINT LanguageCommand = 105;
constexpr UINT OpenSourceCommand = 106;
constexpr UINT ContactCommand = 107;
constexpr UINT DownloadCommand = 108;
constexpr ULONG_PTR InputTag = 0x484B4559;
HWND window = nullptr;
HHOOK keyboardHook = nullptr;
HHOOK mouseHook = nullptr;
HICON vietnameseIcon = nullptr;
HICON englishIcon = nullptr;
UINT taskbarCreated = 0;
bool trayPresent = false;
bool vietnameseEnabled = true;
bool badgeEnabled = true;
bool englishUi = false;
hkey::AppSettings settings;
hkey::UpdateChecker updates;
bool updaterStarted = false;
bool installerOpening = false;
bool updateNotification = false;
hkey::ControlShiftHotkey modeHotkey;
hkey::ModeOverlay modeOverlay;
hkey::Telex engine;
std::array<bool, 256> swallowed{};
HWND previousFocus = nullptr;
HKL previousLayout = nullptr;

const wchar_t* ui(const wchar_t* vietnamese, const wchar_t* english) {
    return englishUi ? english : vietnamese;
}
const wchar_t* trayTip() {
    return vietnameseEnabled ? ui(
        L"HKey — Tiếng Việt (VI) · Ctrl+Shift / Bấm để chuyển EN",
        L"HKey — Vietnamese (VI) · Ctrl+Shift / Click for EN") : ui(
        L"HKey — English (EN) · Ctrl+Shift / Bấm để chuyển VI",
        L"HKey — English (EN) · Ctrl+Shift / Click for VI");
}

std::wstring executablePath() {
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, &path[0], static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) return {};
    path.resize(length);
    return path;
}
std::wstring startupValue() {
    const auto path = executablePath();
    return path.empty() ? L"" : L"\"" + path + L"\"";
}
bool startupEnabled() {
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, RunKey, L"HKey", RRF_RT_REG_SZ,
        nullptr, nullptr, &bytes) != ERROR_SUCCESS || bytes > 65536 || bytes < sizeof(wchar_t))
        return false;
    std::wstring value(bytes / sizeof(wchar_t), L'\0');
    if (RegGetValueW(HKEY_CURRENT_USER, RunKey, L"HKey", RRF_RT_REG_SZ,
        nullptr, &value[0], &bytes) != ERROR_SUCCESS) return false;
    value.resize(wcsnlen(value.c_str(), value.size()));
    return value == startupValue();
}
void notify(const wchar_t* message, bool offersUpdate = false) {
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = window;
    data.uID = 1;
    data.uFlags = NIF_INFO;
    data.dwInfoFlags = NIIF_INFO;
    lstrcpynW(data.szInfoTitle, L"HKey", ARRAYSIZE(data.szInfoTitle));
    lstrcpynW(data.szInfo, message, ARRAYSIZE(data.szInfo));
    updateNotification = Shell_NotifyIconW(NIM_MODIFY, &data) != FALSE && offersUpdate;
}
void toggleStartup() {
    HKEY key = nullptr;
    const auto value = startupValue();
    if (value.empty()) {
        notify(ui(L"Không xác định được đường dẫn HKey.", L"Cannot determine the HKey executable path."));
        return;
    }
    const bool enabled = startupEnabled();
    LSTATUS status = RegCreateKeyExW(HKEY_CURRENT_USER, RunKey, 0, nullptr,
        0, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (status == ERROR_SUCCESS) {
        status = enabled ? RegDeleteValueW(key, L"HKey") :
            RegSetValueExW(key, L"HKey", 0, REG_SZ,
                reinterpret_cast<const BYTE*>(value.c_str()),
                static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
    }
    if (status != ERROR_SUCCESS)
        notify(ui(L"Không thể thay đổi thiết lập tự khởi động cùng Windows.",
            L"Cannot change the start with Windows setting."));
}
void openLink(const wchar_t* url) {
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", url, nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
        notify(ui(L"Không thể mở liên kết trong trình duyệt.", L"Cannot open the link in your browser."));
}
bool launchUpdateInstaller() {
    const std::wstring installer = updates.installerPath();
    const std::wstring application = executablePath();
    const size_t slash = application.find_last_of(L"\\/");
    if (installer.empty() || slash == std::wstring::npos || !hkey::validInstaller(installer, L"")) {
        notify(ui(L"Bộ cài cập nhật không còn tồn tại hoặc không hợp lệ.",
            L"The update installer is missing or invalid."));
        return false;
    }
    std::wstring directory = application.substr(0, slash);
    if (directory.size() == 2 && directory[1] == L':') directory += L"\\.";
    const std::wstring parameters = hkey::installerArguments(directory, englishUi);
    SHELLEXECUTEINFOW setup{};
    setup.cbSize = sizeof(setup);
    setup.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    setup.hwnd = window;
    setup.lpVerb = L"open";
    setup.lpFile = installer.c_str();
    setup.lpParameters = parameters.c_str();
    setup.lpDirectory = directory.c_str();
    setup.nShow = SW_SHOWNORMAL; // Mở setup GUI bình thường, không dùng tham số cài im lặng.
    if (!ShellExecuteExW(&setup)) {
        if (GetLastError() != ERROR_CANCELLED)
            notify(ui(L"Không thể mở bộ cài cập nhật.", L"Could not open the update installer."));
        return false;
    }
    if (setup.hProcess) CloseHandle(setup.hProcess);
    return true;
}
HICON createIcon(bool vietnamese) {
    const int size = GetSystemMetrics(SM_CXSMICON);
    const int scale = 4;
    const int renderSize = size * scale;
    HDC screen = GetDC(nullptr);
    HDC canvas = CreateCompatibleDC(screen);
    HDC output = CreateCompatibleDC(screen);
    HBITMAP large = CreateCompatibleBitmap(screen, renderSize, renderSize);
    BITMAPINFO bitmapInfo{};
    bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmapInfo.bmiHeader.biWidth = size;
    bitmapInfo.bmiHeader.biHeight = -size;
    bitmapInfo.bmiHeader.biPlanes = 1;
    bitmapInfo.bmiHeader.biBitCount = 32;
    bitmapInfo.bmiHeader.biCompression = BI_RGB;
    void* pixels = nullptr;
    HBITMAP color = CreateDIBSection(screen, &bitmapInfo, DIB_RGB_COLORS, &pixels, nullptr, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    if (!screen || !canvas || !output || !large || !color || !mask) {
        if (mask) DeleteObject(mask);
        if (color) DeleteObject(color);
        if (large) DeleteObject(large);
        if (output) DeleteDC(output);
        if (canvas) DeleteDC(canvas);
        if (screen) ReleaseDC(nullptr, screen);
        return nullptr;
    }
    HGDIOBJ oldBitmap = SelectObject(canvas, mask);
    PatBlt(canvas, 0, 0, size, size, BLACKNESS);
    SelectObject(canvas, large);
    RECT bounds{0, 0, renderSize, renderSize};
    HBRUSH background = CreateSolidBrush(vietnamese ? RGB(18, 60, 57) : RGB(60, 59, 110));
    FillRect(canvas, &bounds, background);
    HFONT font = CreateFontW(-(size - 2) * scale, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oldFont = SelectObject(canvas, font);
    SetBkMode(canvas, TRANSPARENT);
    SetTextColor(canvas, vietnamese ? RGB(255, 53, 77) : RGB(255, 255, 255));
    const wchar_t* letter = vietnamese ? L"V" : L"E";
    GLYPHMETRICS glyph{};
    const MAT2 identity{{0, 1}, {0, 0}, {0, 0}, {0, 1}};
    if (GetGlyphOutlineW(canvas, letter[0], GGO_METRICS, &glyph, 0, nullptr, &identity) != GDI_ERROR) {
        // Căn giữa phần nét chữ thực tế, bỏ khoảng trống trên/dưới của phông chữ.
        const int inkX = (renderSize - static_cast<int>(glyph.gmBlackBoxX)) / 2 - glyph.gmptGlyphOrigin.x;
        const int baselineY = (renderSize - static_cast<int>(glyph.gmBlackBoxY)) / 2 + glyph.gmptGlyphOrigin.y;
        SetTextAlign(canvas, TA_LEFT | TA_BASELINE | TA_NOUPDATECP);
        TextOutW(canvas, inkX, baselineY, letter, 1);
    } else {
        DrawTextW(canvas, letter, 1, &bounds, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    // Vẽ lớn gấp 4 rồi lấy trung bình khi thu nhỏ để làm mịn nét chéo,
    // tránh viền màu có thể xuất hiện khi dùng ClearType.
    HGDIOBJ oldOutput = SelectObject(output, color);
    SetStretchBltMode(output, HALFTONE);
    SetBrushOrgEx(output, 0, 0, nullptr);
    StretchBlt(output, 0, 0, size, size, canvas, 0, 0, renderSize, renderSize, SRCCOPY);
    GdiFlush();
    // GDI không tự điền kênh alpha khi vẽ lên bitmap icon 32 bit.
    auto rgba = static_cast<DWORD*>(pixels);
    for (int i = 0; i < size * size; ++i) rgba[i] |= 0xFF000000;
    SelectObject(output, oldOutput);
    SelectObject(canvas, oldFont);
    SelectObject(canvas, oldBitmap);
    ICONINFO info{};
    info.fIcon = TRUE;
    info.hbmColor = color;
    info.hbmMask = mask;
    HICON result = CreateIconIndirect(&info);
    DeleteObject(font);
    DeleteObject(background);
    DeleteObject(color);
    DeleteObject(large);
    DeleteObject(mask);
    DeleteDC(canvas);
    DeleteDC(output);
    ReleaseDC(nullptr, screen);
    return result;
}
bool addTray() {
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = window;
    data.uID = 1;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    data.uCallbackMessage = TrayMessage;
    data.hIcon = vietnameseEnabled ? vietnameseIcon : englishIcon;
    lstrcpynW(data.szTip, trayTip(), ARRAYSIZE(data.szTip));
    trayPresent = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
    return trayPresent;
}
void refreshTray() {
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = window;
    data.uID = 1;
    data.uFlags = NIF_ICON | NIF_TIP;
    data.hIcon = vietnameseEnabled ? vietnameseIcon : englishIcon;
    lstrcpynW(data.szTip, trayTip(), ARRAYSIZE(data.szTip));
    if (!Shell_NotifyIconW(NIM_MODIFY, &data) && !addTray())
        SetTimer(window, 1, 2000, nullptr);
}
void setVietnamese(bool enabled) {
    if (vietnameseEnabled == enabled) return;
    vietnameseEnabled = enabled;
    // Xóa ngữ cảnh từ đang gõ mỗi khi chuyển chế độ.
    engine.reset();
    previousFocus = nullptr;
    previousLayout = nullptr;
    settings.save(vietnameseEnabled, badgeEnabled, englishUi);
    if (badgeEnabled) modeOverlay.show(enabled);
    refreshTray();
}
void showMenu() {
    engine.reset();
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, ToggleModeCommand, vietnameseEnabled ?
        L"EN (Off)\tCtrl+Shift" : L"VI (Telex)\tCtrl+Shift");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (badgeEnabled ? MF_CHECKED : MF_UNCHECKED),
        BadgeCommand, ui(L"Hiệu ứng", L"Badge"));
    AppendMenuW(menu, MF_STRING | (startupEnabled() ? MF_CHECKED : MF_UNCHECKED),
        StartupCommand, ui(L"Tự khởi động cùng Windows", L"Start with Windows"));
#if HKEY_ENABLE_UPDATES
    const bool checking = updates.checking();
    const bool downloading = updates.downloading() || installerOpening;
    const bool available = !checking && updates.available();
    const std::wstring downloadLabel = std::wstring(ui(L"Đang tải cập nhật… ", L"Downloading update… ")) +
        std::to_wstring(updates.downloadProgress()) + L"%";
    AppendMenuW(menu, MF_STRING | ((!updaterStarted || checking || downloading) ? MF_GRAYED : 0),
        available ? DownloadCommand : UpdateCommand, downloading ? downloadLabel.c_str() :
        (checking ? ui(L"Đang kiểm tra cập nhật…", L"Checking for updates…") :
        (available ? ui(L"Tải cập nhật", L"Download update") : ui(L"Kiểm tra cập nhật", L"Check for updates"))));
#endif
    AppendMenuW(menu, MF_STRING, LanguageCommand,
        englishUi ? L"Language: Vietnamese" : L"Ngôn ngữ: Tiếng Anh");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, OpenSourceCommand, ui(L"Mã nguồn mở", L"Open Source"));
    const unsigned version[] = {HKEY_FILE_VERSION};
    const std::wstring contactLabel = std::wstring(ui(L"Liên hệ", L"Contact")) + L" - v" +
        std::to_wstring(version[0]) + L"." + std::to_wstring(version[1]) + L"." + std::to_wstring(version[2]);
    AppendMenuW(menu, MF_STRING, ContactCommand, contactLabel.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ExitCommand, ui(L"Thoát", L"Exit"));
    POINT point{};
    GetCursorPos(&point);
    SetForegroundWindow(window);
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
        point.x, point.y, 0, window, nullptr);
    DestroyMenu(menu);
    PostMessageW(window, WM_NULL, 0, 0);
    if (command) PostMessageW(window, WM_COMMAND, command, 0);
}
bool pressed(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }
void synchronizeContext() {
    HWND foreground = GetForegroundWindow();
    DWORD thread = GetWindowThreadProcessId(foreground, nullptr);
    GUITHREADINFO info{};
    info.cbSize = sizeof(info);
    HWND focus = GetGUIThreadInfo(thread, &info) ? info.hwndFocus : foreground;
    HKL layout = GetKeyboardLayout(thread);
    if (focus != previousFocus || layout != previousLayout) engine.reset();
    previousFocus = focus;
    previousLayout = layout;
}
// Chỉ thay phần đuôi đã đổi bằng sự kiện Unicode, không sử dụng clipboard.
UINT replaceSuffix(const std::wstring& before, const std::wstring& after, UINT& requested) {
    size_t prefix = 0;
    while (prefix < before.size() && prefix < after.size() && before[prefix] == after[prefix])
        ++prefix;
    std::vector<INPUT> events;
    const auto push = [&events](WORD key, WORD character, DWORD flags) {
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = key;
        input.ki.wScan = character;
        input.ki.dwFlags = flags;
        input.ki.dwExtraInfo = InputTag;
        events.push_back(input);
    };
    for (size_t i = prefix; i < before.size(); ++i) {
        push(VK_BACK, 0, 0);
        push(VK_BACK, 0, KEYEVENTF_KEYUP);
    }
    for (size_t i = prefix; i < after.size(); ++i) {
        push(0, static_cast<WORD>(after[i]), KEYEVENTF_UNICODE);
        push(0, static_cast<WORD>(after[i]), KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
    }
    requested = static_cast<UINT>(events.size());
    return SendInput(requested, events.data(), sizeof(INPUT));
}
LRESULT CALLBACK keyboard(int code, WPARAM message, LPARAM parameter) {
    if (code != HC_ACTION) return CallNextHookEx(nullptr, code, message, parameter);
    const auto& key = *reinterpret_cast<KBDLLHOOKSTRUCT*>(parameter);
    if ((key.flags & LLKHF_INJECTED) && key.dwExtraInfo == InputTag) {
        return CallNextHookEx(nullptr, code, message, parameter);
    }
    const bool keyUp = message == WM_KEYUP || message == WM_SYSKEYUP;
    const bool control = key.vkCode == VK_CONTROL || key.vkCode == VK_LCONTROL ||
        key.vkCode == VK_RCONTROL;
    const bool shift = key.vkCode == VK_SHIFT || key.vkCode == VK_LSHIFT ||
        key.vkCode == VK_RSHIFT;
    // Nhận Ctrl/Shift theo cả hai thứ tự, chuyển một lần khi thả tổ hợp.
    // Phím thứ ba hủy chuyển để giữ nguyên các phím tắt như Ctrl+Shift+C.
    using HotkeyKey = hkey::ControlShiftHotkey::Key;
    if (modeHotkey.update(control ? HotkeyKey::Control : (shift ? HotkeyKey::Shift : HotkeyKey::Other),
        !keyUp, pressed(VK_CONTROL), pressed(VK_SHIFT),
        pressed(VK_MENU) || pressed(VK_LWIN) || pressed(VK_RWIN)))
        setVietnamese(!vietnameseEnabled);
    if (keyUp) {
        if (key.vkCode < swallowed.size() && swallowed[key.vkCode]) {
            swallowed[key.vkCode] = false;
            return 1;
        }
        return CallNextHookEx(nullptr, code, message, parameter);
    }
    if (!vietnameseEnabled)
        return CallNextHookEx(nullptr, code, message, parameter);
    synchronizeContext();
    if (pressed(VK_CONTROL) || pressed(VK_MENU) || pressed(VK_LWIN) || pressed(VK_RWIN) ||
        message == WM_SYSKEYDOWN) {
        engine.reset();
        return CallNextHookEx(nullptr, code, message, parameter);
    }
    if (key.vkCode == VK_BACK) {
        // Shift+Backspace có thể được ứng dụng hiện tại xử lý theo cách riêng.
        if (pressed(VK_SHIFT)) engine.reset(); else engine.backspace();
        return CallNextHookEx(nullptr, code, message, parameter);
    }
    if (key.vkCode == VK_SHIFT || key.vkCode == VK_LSHIFT || key.vkCode == VK_RSHIFT)
        return CallNextHookEx(nullptr, code, message, parameter);
    BYTE state[256]{};
    GetKeyboardState(state);
    state[VK_SHIFT] = pressed(VK_SHIFT) ? 0x80 : 0;
    state[VK_CAPITAL] = static_cast<BYTE>(GetKeyState(VK_CAPITAL) & 1);
    wchar_t translated[8]{};
    // Cờ 4 giữ nguyên trạng thái phím chết của ứng dụng đang nhận bàn phím.
    int length = ToUnicodeEx(key.vkCode, key.scanCode, state, translated,
        ARRAYSIZE(translated), 4, previousLayout);
    const wchar_t c = translated[0];
    if (length != 1 || !((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z'))) {
        engine.reset();
        return CallNextHookEx(nullptr, code, message, parameter);
    }
    // Thu gọn ngữ cảnh trước khi tính phần văn bản cần thay thế.
    engine.prepareForInput();
    const std::wstring before = engine.text();
    engine.type(c);
    if (engine.text() == before + c)
        return CallNextHookEx(nullptr, code, message, parameter);
    UINT requested = 0;
    const UINT sent = replaceSuffix(before, engine.text(), requested);
    if (sent != requested) engine.reset();
    if (!sent) return CallNextHookEx(nullptr, code, message, parameter);
    if (key.vkCode < swallowed.size()) swallowed[key.vkCode] = true;
    return 1;
}
LRESULT CALLBACK mouse(int code, WPARAM message, LPARAM parameter) {
    if (code == HC_ACTION && message != WM_MOUSEMOVE) engine.reset();
    return CallNextHookEx(nullptr, code, message, parameter);
}
LRESULT CALLBACK windowProcedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == taskbarCreated && taskbarCreated) {
        if (!addTray()) SetTimer(hwnd, 1, 2000, nullptr);
        return 0;
    }
    switch (message) {
    case InstallerResultMessage:
        if (static_cast<hkey::InstallerOutcome>(wparam) == hkey::InstallerOutcome::Ready) {
            // Chỉ thoát khi Windows đã chấp nhận mở setup; hủy UAC vẫn giữ HKey chạy.
            installerOpening = true;
            const bool launched = launchUpdateInstaller();
            installerOpening = false;
            if (launched) DestroyWindow(hwnd);
        } else if (static_cast<hkey::InstallerOutcome>(wparam) == hkey::InstallerOutcome::NoPackage) {
            notify(ui(L"Máy chủ chưa có bộ cài EXE cho phiên bản mới.",
                L"The server does not have an EXE installer for the new version yet."));
        } else if (static_cast<hkey::InstallerOutcome>(wparam) == hkey::InstallerOutcome::NoUpdate) {
            notify(ui(L"Không còn bản cập nhật mới.", L"No newer update is available."));
        } else if (static_cast<hkey::InstallerOutcome>(wparam) == hkey::InstallerOutcome::DownloadFailed) {
            notify(ui(L"Không tải được bộ cài. Vui lòng kiểm tra kết nối rồi thử lại.",
                L"Could not download the installer. Check your connection and try again."));
        } else if (static_cast<hkey::InstallerOutcome>(wparam) == hkey::InstallerOutcome::InvalidInstaller) {
            notify(ui(L"Bộ cài tải về không hợp lệ hoặc không khớp phiên bản cập nhật.",
                L"The downloaded installer is invalid or does not match the update version."));
        } else if (static_cast<hkey::InstallerOutcome>(wparam) == hkey::InstallerOutcome::StorageFailed) {
            notify(ui(L"Không thể lưu bộ cài vào thư mục tạm.", L"Could not save the installer to the temporary folder."));
        } else {
            notify(ui(L"Không thể đọc thông tin bản cập nhật. Vui lòng kiểm tra lại.",
                L"Could not read the update information. Please check again."));
        }
        return 0;
    case UpdateResultMessage:
        if (lparam) { // Chỉ phản hồi khi kiểm tra thủ công; kiểm tra lúc mở app chạy im lặng.
            const auto outcome = static_cast<hkey::UpdateOutcome>(wparam);
            if (outcome == hkey::UpdateOutcome::Available)
                notify(ui(L"Có phiên bản mới. Bấm thông báo này để tải cập nhật.",
                    L"A new version is available. Click this notification to download the update."), true);
            else if (outcome == hkey::UpdateOutcome::Current)
                notify(ui(L"Không có bản cập nhật mới.", L"No new update is available."));
            else
                notify(ui(L"Không thể kiểm tra cập nhật. Vui lòng thử lại sau.",
                    L"Could not check for updates. Please try again later."));
        }
        return 0;
    case WM_TIMER:
        if (wparam == 1 && addTray()) KillTimer(hwnd, 1);
        return 0;
    case TrayMessage:
        if (lparam == NIN_BALLOONUSERCLICK) {
            // Chỉ thông báo có bản mới được phép bắt đầu luồng tải và mở setup.
            const bool offersUpdate = updateNotification;
            updateNotification = false;
            if (offersUpdate) SendMessageW(hwnd, WM_COMMAND, DownloadCommand, 0);
        } else if (lparam == NIN_BALLOONTIMEOUT || lparam == NIN_BALLOONHIDE)
            updateNotification = false;
        else if (lparam == WM_LBUTTONUP)
            setVietnamese(!vietnameseEnabled);
        else if (lparam == WM_RBUTTONUP || lparam == WM_CONTEXTMENU)
            showMenu();
        return 0;
    case WM_COMMAND:
        if (LOWORD(wparam) == UpdateCommand) updates.request(true);
        if (LOWORD(wparam) == DownloadCommand) {
            if (!installerOpening && !updates.downloading() && !updates.checking() &&
                !updates.download()) updates.request(true);
        }
        if (LOWORD(wparam) == ToggleModeCommand) setVietnamese(!vietnameseEnabled);
        if (LOWORD(wparam) == BadgeCommand) {
            badgeEnabled = !badgeEnabled;
            settings.save(vietnameseEnabled, badgeEnabled, englishUi);
            if (!badgeEnabled) modeOverlay.dismiss();
        }
        if (LOWORD(wparam) == LanguageCommand) {
            englishUi = !englishUi;
            settings.save(vietnameseEnabled, badgeEnabled, englishUi);
            refreshTray();
        }
        if (LOWORD(wparam) == OpenSourceCommand) openLink(L"https://github.com/ng-huyy/Open-HKey");
        if (LOWORD(wparam) == ContactCommand) openLink(L"https://apps.vnapps.com/help");
        if (LOWORD(wparam) == StartupCommand) toggleStartup();
        if (LOWORD(wparam) == ExitCommand) DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    hkey::ModeOverlay::enableDpiAwareness();
    HANDLE singleton = CreateMutexW(nullptr, FALSE, L"Local\\HKey.Telex.Singleton");
    if (!singleton) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(singleton); return 0; }
    const auto saved = settings.load();
    vietnameseEnabled = saved.vietnamese;
    badgeEnabled = saved.badge;
    englishUi = saved.englishUi;
    WNDCLASSW type{};
    type.lpfnWndProc = windowProcedure;
    type.hInstance = instance;
    type.lpszClassName = ClassName;
    type.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP_ICON));
    if (!RegisterClassW(&type)) { CloseHandle(singleton); return 1; }
    window = CreateWindowExW(0, ClassName, L"HKey", WS_OVERLAPPED,
        0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (!window) { CloseHandle(singleton); return 1; }
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    if (!modeOverlay.start(instance))
        OutputDebugStringW(L"HKey: mode overlay unavailable; typing remains enabled.\n");
    vietnameseIcon = createIcon(true);
    englishIcon = createIcon(false);
    if (!addTray()) SetTimer(window, 1, 2000, nullptr);
    if (!settings.start()) notify(ui(L"Không thể lưu cài đặt HKey trong phiên này.",
        L"Cannot save HKey settings in this session."));
    else settings.save(vietnameseEnabled, badgeEnabled, englishUi);
    updaterStarted = updates.start(instance, window, UpdateResultMessage, InstallerResultMessage);
    keyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard, instance, 0);
    mouseHook = SetWindowsHookExW(WH_MOUSE_LL, mouse, instance, 0);
    int result = 0;
    if (!keyboardHook || !mouseHook) {
        OutputDebugStringW(L"HKey: cannot install input hooks.\n");
        result = 1;
    } else {
        MSG message{};
        int status;
        while ((status = GetMessageW(&message, nullptr, 0, 0)) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (status == -1) result = 1;
    }
    if (keyboardHook) UnhookWindowsHookEx(keyboardHook);
    if (mouseHook) UnhookWindowsHookEx(mouseHook);
    updates.stop();
    settings.stop();
    modeOverlay.stop();
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = window;
    data.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &data);
    if (IsWindow(window)) DestroyWindow(window);
    if (vietnameseIcon) DestroyIcon(vietnameseIcon);
    if (englishIcon) DestroyIcon(englishIcon);
    UnregisterClassW(ClassName, instance);
    CloseHandle(singleton);
    return result;
}
