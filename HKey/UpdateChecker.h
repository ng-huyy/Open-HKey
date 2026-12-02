#pragma once
#include <windows.h>
#include <winhttp.h>
#include <atomic>
#include <functional>
#include <mutex>
#include "UpdateData.h"
#include "UpdateFiles.h"

namespace hkey {
class UpdateChecker {
public:
    using Fetch = std::function<bool(const std::wstring&, std::wstring&, HANDLE)>;
    using Clock = std::function<std::uint64_t()>;
    explicit UpdateChecker(const wchar_t* cacheKey = L"Software\\HKey\\Update",
        Fetch fetch = Fetch(), Clock clock = Clock(), PackageDownload download = PackageDownload(),
        const std::wstring& temporaryRoot = L"") : cache_(cacheKey), fetch_(fetch), clock_(clock),
        download_(download), files_(temporaryRoot) {}
    ~UpdateChecker() { stop(); }
    bool start(HINSTANCE instance, HWND receiver, UINT message, UINT installerMessage = 0);
    void request(bool manual);
    bool download();
    void stop();
    bool checking() const { return checking_.load(); }
    bool available() const { return available_.load(); }
    bool downloading() const { return downloading_.load(); }
    int downloadProgress() const { return progress_.load(); }
    std::wstring downloadUrl() const;
    std::wstring installerPath() const;

private:
    static unsigned __stdcall worker(void* self);
    void run();
    void prepareInstaller(const AppManifest& app, bool validManifest);
    bool stopped() const;
    UpdateCacheStore cache_;
    Fetch fetch_;
    Clock clock_;
    PackageDownload download_;
    UpdateFiles files_;
    HINSTANCE instance_ = nullptr;
    HWND receiver_ = nullptr;
    UINT message_ = 0;
    UINT installerMessage_ = 0;
    HANDLE thread_ = nullptr;
    HANDLE requested_ = nullptr;
    HANDLE stopping_ = nullptr;
    std::atomic<bool> checking_{false};
    std::atomic<bool> available_{false};
    std::atomic<bool> manual_{false};
    std::atomic<bool> downloading_{false};
    std::atomic<bool> downloadRequested_{false};
    std::atomic<int> progress_{0};
    mutable std::mutex pageMutex_;
    std::wstring page_;
    std::wstring installer_;
};
}
