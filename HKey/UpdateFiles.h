#pragma once
#include <windows.h>
#include <string>
#include "UpdateTransport.h"

namespace hkey {
using PackageDownload = std::function<bool(const std::wstring&, const std::wstring&, HANDLE, const DownloadProgress&)>;
enum class InstallerOutcome { Ready, NoUpdate, NoPackage, Failed, DownloadFailed, InvalidInstaller, StorageFailed };
class UpdateFiles {
public:
    explicit UpdateFiles(const std::wstring& root = L"");
    void cleanup() const;
    bool prepare(const ReleaseInfo& release, HANDLE cancel, const PackageDownload& download,
        const DownloadProgress& progress, std::wstring& installer, InstallerOutcome* failure = nullptr) const;
    const std::wstring& root() const { return root_; }
private:
    std::wstring root_;
};
bool validInstaller(const std::wstring& path, const std::wstring& expectedVersion);
std::wstring installerArguments(const std::wstring& applicationDirectory, bool english);
}
