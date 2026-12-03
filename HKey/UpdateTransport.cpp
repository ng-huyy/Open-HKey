#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "UpdateTransport.h"
#include "OverlayResources.h"
#include <winhttp.h>
#include <atomic>

namespace hkey {
namespace {
bool cancelled(HANDLE cancel) { return WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0; }
bool fromUtf8(const char* bytes, size_t length, std::wstring& result) {
    if (!length || length > 64 * 1024) return false;
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, static_cast<int>(length), nullptr, 0);
    if (!count) return false;
    result.resize(count);
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, static_cast<int>(length), &result[0], count)) return false;
    if (!result.empty() && result.front() == 0xFEFF) result.erase(result.begin());
    return true;
}
struct InternetHandle {
    explicit InternetHandle(HINTERNET value) : value(value) {}
    ~InternetHandle() { if (value) WinHttpCloseHandle(value); }
    HINTERNET value;
};
struct AsyncRequest {
    HINTERNET handle = nullptr;
    HANDLE completed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE closed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::atomic<DWORD> status{0};
    std::atomic<DWORD> bytesRead{0};
    char buffer[16384] = {};
    bool callbackInstalled = false;
    static void CALLBACK callback(HINTERNET, DWORD_PTR context, DWORD notification, void*, DWORD bytes) {
        auto self = reinterpret_cast<AsyncRequest*>(context);
        if (!self) return;
        if (notification == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) { SetEvent(self->closed); return; }
        if (notification == WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE ||
            notification == WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE ||
            notification == WINHTTP_CALLBACK_STATUS_READ_COMPLETE || notification == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR) {
            self->bytesRead.store(bytes);
            self->status.store(notification);
            SetEvent(self->completed);
        }
    }
    bool initialize() {
        if (!handle || !completed || !closed) return false;
        DWORD_PTR context = reinterpret_cast<DWORD_PTR>(this);
        if (!WinHttpSetOption(handle, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context))) return false;
        callbackInstalled = WinHttpSetStatusCallback(handle, callback,
            WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) != WINHTTP_INVALID_STATUS_CALLBACK;
        return callbackInstalled;
    }
    bool wait(HANDLE cancel, DWORD expected) {
        const HANDLE events[] = {cancel, completed};
        return WaitForMultipleObjects(2, events, FALSE, 10000) == WAIT_OBJECT_0 + 1 && status.load() == expected;
    }
    ~AsyncRequest() {
        // Giữ callback và bộ đệm đến khi WinHTTP xác nhận đóng hoàn toàn request.
        if (handle && WinHttpCloseHandle(handle) && callbackInstalled) WaitForSingleObject(closed, INFINITE);
        if (completed) CloseHandle(completed);
        if (closed) CloseHandle(closed);
    }
};
bool receive(const std::wstring& path, HANDLE cancel, std::uint64_t limit, DWORD deadline,
    const std::function<bool(const char*, DWORD)>& write, const DownloadProgress& progress) {
    // Đích tải cố định ở VNApps; không nhận URL tùy ý hoặc chuyển hướng sang nguồn khác.
    if (path.empty() || path.front() != L'/' || path.find_first_of(L"\r\n") != std::wstring::npos) return false;
    HINTERNET opened = WinHttpOpen(L"HKey Windows/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    // Automatic proxy mode requires Windows 8.1. Windows 7 uses WinHTTP's configured proxy.
    if (!opened && GetLastError() == ERROR_INVALID_PARAMETER)
        opened = WinHttpOpen(L"HKey Windows/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    InternetHandle session(opened);
    if (!session.value || !WinHttpSetTimeouts(session.value, 8000, 8000, 8000, 8000)) return false;
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    if (!WinHttpSetOption(session.value, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) return false;
    InternetHandle connection(WinHttpConnect(session.value, L"apps.vnapps.com", INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connection.value || cancelled(cancel)) return false;
    AsyncRequest operation;
    operation.handle = WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH);
    if (!operation.initialize() || cancelled(cancel)) return false;
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!WinHttpSetOption(operation.handle, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)) ||
        !WinHttpSendRequest(operation.handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
            reinterpret_cast<DWORD_PTR>(&operation)) || !operation.wait(cancel, WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE) ||
        cancelled(cancel) || !WinHttpReceiveResponse(operation.handle, nullptr) ||
        !operation.wait(cancel, WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE)) return false;
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(operation.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) || status != 200) return false;
    DWORD expected = 0;
    size = sizeof(expected);
    const bool knownLength = WinHttpQueryHeaders(operation.handle, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &expected, &size, WINHTTP_NO_HEADER_INDEX) != FALSE;
    if (knownLength && (!expected || expected > limit)) return false;
    std::uint64_t received = 0;
    const ULONGLONG began = GetTickCount64();
    int previousPercent = -1;
    for (;;) {
        if (cancelled(cancel) || GetTickCount64() - began > deadline) return false;
        if (!WinHttpReadData(operation.handle, operation.buffer, sizeof(operation.buffer), nullptr) ||
            !operation.wait(cancel, WINHTTP_CALLBACK_STATUS_READ_COMPLETE)) return false;
        const DWORD count = operation.bytesRead.load();
        if (!count) break;
        received += count;
        if (received > limit || (knownLength && received > expected) || !write(operation.buffer, count)) return false;
        const int percent = knownLength ? static_cast<int>(received * 100 / expected) : 0;
        if (progress && percent != previousPercent) { progress(percent); previousPercent = percent; }
    }
    return received != 0 && (!knownLength || received == expected);
}
}
bool loadEmbeddedAppManifest(HINSTANCE instance, AppManifest& result) {
    HRSRC resource = FindResourceW(instance, MAKEINTRESOURCEW(IDR_APP_MANIFEST), RT_RCDATA);
    if (!resource) return false;
    const auto bytes = static_cast<const char*>(LockResource(LoadResource(instance, resource)));
    std::wstring json;
    return bytes && fromUtf8(bytes, SizeofResource(instance, resource), json) && parseAppManifest(json, result);
}
bool fetchAppMetadata(const std::wstring& path, std::wstring& body, HANDLE cancel) {
    std::string bytes;
    return receive(path, cancel, 64 * 1024, 15000, [&bytes](const char* data, DWORD count) {
        bytes.append(data, count);
        return true;
    }, DownloadProgress()) && fromUtf8(bytes.data(), bytes.size(), body);
}
bool downloadUpdatePackage(const std::wstring& path, const std::wstring& destination,
    HANDLE cancel, const DownloadProgress& progress) {
    HANDLE file = CreateFileW(destination.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    bool success = receive(path, cancel, 256ull * 1024 * 1024, 600000, [file](const char* data, DWORD count) {
        DWORD written = 0;
        return WriteFile(file, data, count, &written, nullptr) && written == count;
    }, progress);
    if (success) success = FlushFileBuffers(file) != FALSE;
    CloseHandle(file);
    if (!success) DeleteFileW(destination.c_str());
    return success;
}
}
