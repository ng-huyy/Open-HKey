#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "UpdateFiles.h"
#include <objbase.h>
#include <vector>
#include <cstring>

namespace hkey {
namespace {
const char Marker[] = "HKey.Update.1";
bool directory(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) &&
        !(attributes & FILE_ATTRIBUTE_REPARSE_POINT);
}
bool ensureDirectory(const std::wstring& path) {
    return CreateDirectoryW(path.c_str(), nullptr) != FALSE || directory(path);
}
bool marked(const std::wstring& path) {
    HANDLE file = CreateFileW((path + L"\\.hkey-update").c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    char marker[sizeof(Marker)]{};
    DWORD count = 0;
    const bool result = GetFileInformationByHandle(file, &info) &&
        !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
        !info.nFileSizeHigh && info.nFileSizeLow == sizeof(Marker) &&
        ReadFile(file, marker, sizeof(marker), &count, nullptr) &&
        count == sizeof(Marker) && std::memcmp(marker, Marker, sizeof(Marker)) == 0;
    CloseHandle(file);
    return result;
}
void removeOwned(const std::wstring& path) {
    // Chỉ xóa đúng các tên do HKey tạo trong thư mục GUID có dấu nhận diện.
    // Không đi theo junction/symlink và không xóa đệ quy nội dung không xác định.
    if (!directory(path) || !marked(path)) return;
    for (const auto name : {L"setup.part", L"setup.exe"}) {
        const std::wstring file = path + L"\\" + name;
        const DWORD attributes = GetFileAttributesW(file.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES &&
            ((attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) || !DeleteFileW(file.c_str()))) return;
    }
    // Nếu còn tệp lạ thì giữ cả thư mục và dấu nhận diện.
    WIN32_FIND_DATAW entry{};
    HANDLE search = FindFirstFileW((path + L"\\*").c_str(), &entry);
    bool unknown = false;
    if (search != INVALID_HANDLE_VALUE) {
        do {
            if (lstrcmpW(entry.cFileName, L".") && lstrcmpW(entry.cFileName, L"..") &&
                lstrcmpW(entry.cFileName, L".hkey-update")) unknown = true;
        } while (FindNextFileW(search, &entry));
        FindClose(search);
    }
    if (!unknown && DeleteFileW((path + L"\\.hkey-update").c_str())) RemoveDirectoryW(path.c_str());
}
}
UpdateFiles::UpdateFiles(const std::wstring& root) : root_(root) {
    if (!root_.empty()) return;
    wchar_t temp[32768]{};
    const DWORD count = GetTempPathW(_countof(temp), temp);
    if (count && count < _countof(temp)) root_ = std::wstring(temp) + L"HKey\\update";
}
void UpdateFiles::cleanup() const {
    const size_t parent = root_.find_last_of(L"\\/");
    if (root_.empty() || parent == std::wstring::npos || !directory(root_.substr(0, parent)) || !directory(root_)) return;
    WIN32_FIND_DATAW entry{};
    HANDLE search = FindFirstFileW((root_ + L"\\*").c_str(), &entry);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        if (!(entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (entry.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        if (lstrlenW(entry.cFileName) != 38 || entry.cFileName[0] != L'{' || entry.cFileName[37] != L'}') continue;
        GUID guid{};
        if (SUCCEEDED(CLSIDFromString(entry.cFileName, &guid))) removeOwned(root_ + L"\\" + entry.cFileName);
    } while (FindNextFileW(search, &entry));
    FindClose(search);
}
bool validInstaller(const std::wstring& path, const std::wstring& expectedVersion) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    char signature[2]{};
    DWORD read = 0;
    const bool executable = GetFileInformationByHandle(file, &info) &&
        !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
        ReadFile(file, signature, 2, &read, nullptr) && read == 2 && signature[0] == 'M' && signature[1] == 'Z';
    CloseHandle(file);
    if (!executable) return false;
    DWORD unused = 0;
    const DWORD bytes = GetFileVersionInfoSizeW(path.c_str(), &unused);
    if (!bytes || bytes > 1024 * 1024) return false;
    std::vector<BYTE> data(bytes);
    VS_FIXEDFILEINFO* version = nullptr;
    UINT size = 0;
    if (!GetFileVersionInfoW(path.c_str(), 0, bytes, data.data()) ||
        !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&version), &size) ||
        size < sizeof(VS_FIXEDFILEINFO) || version->dwSignature != VS_FFI_SIGNATURE || version->dwFileType != VFT_APP) return false;
    if (expectedVersion.empty()) return true;
    const auto matches = [&expectedVersion](std::wstring actual) {
        const auto padding = [](wchar_t c) { return c == L'\0' || c == L' ' || c == L'\t' || c == L'\r' || c == L'\n'; };
        while (!actual.empty() && padding(actual.back())) actual.pop_back();
        size_t start = 0;
        while (start < actual.size() && padding(actual[start])) ++start;
        int comparison = 0;
        return compareVersions(actual.substr(start), expectedVersion, comparison) && comparison == 0;
    };
    const auto numeric = [](DWORD high, DWORD low) {
        return std::to_wstring(HIWORD(high)) + L"." + std::to_wstring(LOWORD(high)) + L"." +
            std::to_wstring(HIWORD(low)) + L"." + std::to_wstring(LOWORD(low));
    };
    if (version->dwProductVersionMS || version->dwProductVersionLS)
        return matches(numeric(version->dwProductVersionMS, version->dwProductVersionLS));

    // Bộ cài Inno cũ để hai bản số nhị phân bằng 0, nhưng AppVersion nằm trong
    // chuỗi ProductVersion có đệm khoảng trắng. Vẫn kiểm tra đúng phiên bản này.
    struct Translation { WORD language; WORD codePage; };
    Translation* translations = nullptr;
    UINT translationBytes = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&translations),
        &translationBytes) || translationBytes % sizeof(Translation)) return false;
    for (UINT i = 0; i < translationBytes / sizeof(Translation); ++i) {
        wchar_t key[64]{};
        wsprintfW(key, L"\\StringFileInfo\\%04x%04x\\ProductVersion", translations[i].language, translations[i].codePage);
        wchar_t* text = nullptr;
        UINT characters = 0;
        if (VerQueryValueW(data.data(), key, reinterpret_cast<void**>(&text), &characters) &&
            text && characters && characters <= data.size() / sizeof(wchar_t) && matches(std::wstring(text, characters))) return true;
    }
    return false;
}
bool UpdateFiles::prepare(const ReleaseInfo& release, HANDLE cancel, const PackageDownload& download,
    const DownloadProgress& progress, std::wstring& installer, InstallerOutcome* failure) const {
    installer.clear();
    if (failure) *failure = InstallerOutcome::StorageFailed;
    if (root_.empty() || release.packagePath.empty() || WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0) return false;
    // Thư mục mặc định có hai lớp dưới TEMP; không tạo quyền ghi trong Program Files.
    const size_t slash = root_.find_last_of(L"\\/");
    if (slash == std::wstring::npos || !ensureDirectory(root_.substr(0, slash)) || !ensureDirectory(root_)) return false;
    GUID guid{};
    wchar_t name[40]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, name, _countof(name))) return false;
    const std::wstring transaction = root_ + L"\\" + name;
    if (!CreateDirectoryW(transaction.c_str(), nullptr)) return false;
    HANDLE marker = CreateFileW((transaction + L"\\.hkey-update").c_str(), GENERIC_WRITE, 0,
        nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (marker == INVALID_HANDLE_VALUE) { RemoveDirectoryW(transaction.c_str()); return false; }
    DWORD count = 0;
    const bool markerWritten = WriteFile(marker, Marker, sizeof(Marker), &count, nullptr) && count == sizeof(Marker);
    CloseHandle(marker);
    if (!markerWritten) {
        DeleteFileW((transaction + L"\\.hkey-update").c_str());
        RemoveDirectoryW(transaction.c_str());
        return false;
    }
    const std::wstring partial = transaction + L"\\setup.part";
    const std::wstring complete = transaction + L"\\setup.exe";
    const bool received = download ? download(release.packagePath, partial, cancel, progress) :
        downloadUpdatePackage(release.packagePath, partial, cancel, progress);
    if (!received || WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0) {
        if (failure) *failure = InstallerOutcome::DownloadFailed;
        removeOwned(transaction);
        return false;
    }
    if (!validInstaller(partial, release.version)) {
        if (failure) *failure = InstallerOutcome::InvalidInstaller;
        removeOwned(transaction);
        return false;
    }
    if (!MoveFileExW(partial.c_str(), complete.c_str(), MOVEFILE_WRITE_THROUGH)) {
        removeOwned(transaction);
        return false;
    }
    installer = complete;
    return true;
}
std::wstring installerArguments(const std::wstring& applicationDirectory, bool english) {
    return L"/DIR=\"" + applicationDirectory + L"\" /LANG=" + (english ? L"en" : L"vi");
}
}
