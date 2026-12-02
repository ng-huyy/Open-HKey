#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "UpdateChecker.h"
#include "UpdateTransport.h"
#include "AppConfig.h"
#include <process.h>

namespace hkey {
namespace {
std::uint64_t utcMillis() {
    FILETIME time;
    GetSystemTimeAsFileTime(&time);
    ULARGE_INTEGER value;
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    return value.QuadPart < 116444736000000000ull ? 0 : (value.QuadPart - 116444736000000000ull) / 10000;
}
}
bool UpdateChecker::start(HINSTANCE instance, HWND receiver, UINT message, UINT installerMessage) {
    if (!HKEY_ENABLE_UPDATES) return false;
    if (thread_) return true;
    instance_ = instance;
    receiver_ = receiver;
    message_ = message;
    installerMessage_ = installerMessage;
    requested_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    stopping_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (requested_ && stopping_)
        thread_ = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, worker, this, 0, nullptr));
    if (!thread_) { stop(); return false; }
    request(false);
    return true;
}
void UpdateChecker::request(bool manual) {
    if (!thread_ || downloading_.load()) return;
    if (manual) manual_.store(true);
    available_.store(false);
    checking_.store(true);
    SetEvent(requested_);
}
bool UpdateChecker::download() {
    if (!thread_ || !installerMessage_ || checking_.load() || !available_.load() || downloading_.exchange(true)) return false;
    progress_.store(0);
    downloadRequested_.store(true);
    SetEvent(requested_);
    return true;
}
void UpdateChecker::stop() {
    if (thread_) {
        SetEvent(stopping_);
        WaitForSingleObject(thread_, INFINITE);
        CloseHandle(thread_);
        thread_ = nullptr;
    }
    if (requested_) { CloseHandle(requested_); requested_ = nullptr; }
    if (stopping_) { CloseHandle(stopping_); stopping_ = nullptr; }
    checking_.store(false);
    downloading_.store(false);
}
bool UpdateChecker::stopped() const { return WaitForSingleObject(stopping_, 0) == WAIT_OBJECT_0; }
std::wstring UpdateChecker::downloadUrl() const {
    std::lock_guard<std::mutex> lock(pageMutex_);
    return page_;
}
std::wstring UpdateChecker::installerPath() const {
    std::lock_guard<std::mutex> lock(pageMutex_);
    return installer_;
}
unsigned __stdcall UpdateChecker::worker(void* self) {
    static_cast<UpdateChecker*>(self)->run();
    return 0;
}
void UpdateChecker::run() {
    // Dọn phần tải tạm ngay khi mở app, độc lập với khoảng đệm kiểm tra cập nhật.
    files_.cleanup();
    AppManifest app;
    const bool validManifest = loadEmbeddedAppManifest(instance_, app);
    if (validManifest) {
        std::lock_guard<std::mutex> lock(pageMutex_);
        page_ = downloadPage(app);
    }
    const HANDLE events[] = {stopping_, requested_};
    for (;;) {
        const DWORD wake = WaitForMultipleObjects(2, events, FALSE, INFINITE);
        if (wake != WAIT_OBJECT_0 + 1) break;
        if (downloadRequested_.exchange(false)) {
            prepareInstaller(app, validManifest);
            continue;
        }
        const bool manual = manual_.exchange(false);
        checking_.store(true);
        available_.store(false);
        UpdateOutcome outcome = UpdateOutcome::Unknown;
        if (validManifest) {
            const std::uint64_t now = clock_ ? clock_() : utcMillis();
            UpdateCacheEntry entry;
            ReleaseInfo release;
            if (!manual && cache_.load(entry) && freshUpdateCache(entry, app, now)) {
                // Luôn so sánh lại metadata thay vì tin riêng cờ có cập nhật trong cache.
                outcome = evaluateRelease(entry.metadata, app, release);
            } else {
                entry.installed = app;
                entry.checkedAt = now;
                entry.metadata.clear();
                cache_.save(entry);
                std::wstring metadata;
                const bool received = fetch_ ? fetch_(metadataPath(app), metadata, stopping_) :
                    fetchAppMetadata(metadataPath(app), metadata, stopping_);
                if (stopped()) break;
                if (received) outcome = evaluateRelease(metadata, app, release);
                if (outcome != UpdateOutcome::Unknown) {
                    entry.metadata = metadata;
                    cache_.save(entry);
                }
            }
        }
        if (stopped()) break;
        available_.store(outcome == UpdateOutcome::Available);
        checking_.store(false);
        PostMessageW(receiver_, message_, static_cast<WPARAM>(outcome), manual ? 1 : 0);
    }
}
void UpdateChecker::prepareInstaller(const AppManifest& app, bool validManifest) {
    InstallerOutcome result = InstallerOutcome::Failed;
    std::wstring prepared;
    if (validManifest) {
        // Khi bấm tải phải đọc lại manifest trực tiếp, không cài dựa trên cache cũ.
        UpdateCacheEntry entry;
        entry.installed = app;
        entry.checkedAt = clock_ ? clock_() : utcMillis();
        cache_.save(entry);
        available_.store(false);
        std::wstring metadata;
        ReleaseInfo release;
        const bool received = fetch_ ? fetch_(metadataPath(app), metadata, stopping_) :
            fetchAppMetadata(metadataPath(app), metadata, stopping_);
        if (received) {
            const auto state = evaluateRelease(metadata, app, release);
            if (state != UpdateOutcome::Unknown) {
                entry.metadata = metadata;
                cache_.save(entry);
            }
            if (state == UpdateOutcome::Current) {
                available_.store(false);
                result = InstallerOutcome::NoUpdate;
            } else if (state == UpdateOutcome::Available) {
                available_.store(true);
                if (release.packagePath.empty()) result = InstallerOutcome::NoPackage;
                else if (files_.prepare(release, stopping_, download_, [this](int percent) {
                    progress_.store(percent);
                }, prepared, &result)) result = InstallerOutcome::Ready;
            }
        }
    }
    {
        std::lock_guard<std::mutex> lock(pageMutex_);
        installer_ = prepared;
    }
    downloading_.store(false);
    if (!stopped()) PostMessageW(receiver_, installerMessage_, static_cast<WPARAM>(result), 0);
}
}
