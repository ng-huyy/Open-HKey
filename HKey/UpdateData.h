#pragma once
#include <string>
#include <cstdint>

namespace hkey {
struct AppManifest {
    std::wstring applicationId;
    std::wstring version;
    std::wstring name;
    std::uint64_t build = 0;
};
enum class UpdateOutcome { Unknown, Current, Available };
struct ReleaseInfo {
    std::wstring version;
    std::uint64_t build = 0;
    std::wstring packagePath;
};
bool compareVersions(const std::wstring& left, const std::wstring& right, int& result);
bool parseAppManifest(const std::wstring& json, AppManifest& result);
UpdateOutcome evaluateRelease(const std::wstring& json, const AppManifest& installed, ReleaseInfo& latest);
std::wstring metadataPath(const AppManifest& app);
std::wstring downloadPage(const AppManifest& app);

struct UpdateCacheEntry {
    AppManifest installed;
    std::uint64_t checkedAt = 0; // Thời điểm BẮT ĐẦU request, tính bằng mili giây UTC.
    std::wstring metadata; // Rỗng khi lỗi để không hiện lại kết quả cập nhật cũ.
};
bool freshUpdateCache(const UpdateCacheEntry& cache, const AppManifest& app, std::uint64_t now);
class UpdateCacheStore {
public:
    explicit UpdateCacheStore(const wchar_t* key = L"Software\\HKey\\Update") : key_(key) {}
    bool load(UpdateCacheEntry& entry) const;
    bool save(const UpdateCacheEntry& entry) const;
private:
    std::wstring key_;
};
}
