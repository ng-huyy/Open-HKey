#pragma once
#include <windows.h>
#include <string>
#include <functional>
#include "UpdateData.h"

namespace hkey {
using DownloadProgress = std::function<void(int)>;
bool loadEmbeddedAppManifest(HINSTANCE instance, AppManifest& result);
bool fetchAppMetadata(const std::wstring& path, std::wstring& body, HANDLE cancel);
bool downloadUpdatePackage(const std::wstring& path, const std::wstring& destination,
    HANDLE cancel, const DownloadProgress& progress);
}
