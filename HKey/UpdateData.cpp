#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "UpdateData.h"
#include <windows.h>
#include <roapi.h>
#include <windows.data.json.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>
#include <vector>
#include <limits>
#include <cmath>

namespace hkey {
namespace {
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HString;
using Microsoft::WRL::Wrappers::HStringReference;
namespace Json = ABI::Windows::Data::Json;

class JsonObject {
public:
    explicit JsonObject(const std::wstring& text) {
        initialized_ = RoInitialize(RO_INIT_MULTITHREADED);
        if (FAILED(initialized_) && initialized_ != RPC_E_CHANGED_MODE) return;
        ComPtr<Json::IJsonObjectStatics> factory;
        if (FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Data_Json_JsonObject).Get(),
            IID_PPV_ARGS(&factory)))) return;
        HString input;
        if (SUCCEEDED(input.Set(text.c_str(), static_cast<UINT32>(text.size()))))
            factory->Parse(input.Get(), &object_);
    }
    ~JsonObject() {
        object_.Reset();
        if (SUCCEEDED(initialized_)) RoUninitialize();
    }
    bool valid() const { return object_ != nullptr; }
    ComPtr<Json::IJsonValue> value(const wchar_t* name) const {
        ComPtr<Json::IJsonValue> result;
        if (object_) object_->GetNamedValue(HStringReference(name).Get(), &result);
        return result;
    }
private:
    HRESULT initialized_ = E_FAIL;
    ComPtr<Json::IJsonObject> object_;
};
bool stringValue(Json::IJsonValue* value, std::wstring& text) {
    if (!value) return false;
    HString result;
    if (FAILED(value->GetString(result.GetAddressOf()))) return false;
    UINT32 length = 0;
    const wchar_t* data = result.GetRawBuffer(&length);
    text.assign(data, length);
    return true;
}
bool unsignedInteger(const std::wstring& text, std::uint64_t& number) {
    if (text.empty()) return false;
    number = 0;
    for (wchar_t c : text) {
        if (c < L'0' || c > L'9' || number > ((std::numeric_limits<std::uint64_t>::max)() - (c - L'0')) / 10)
            return false;
        number = number * 10 + (c - L'0');
    }
    return true;
}
bool buildValue(Json::IJsonValue* value, std::uint64_t& build) {
    if (!value) return false;
    Json::JsonValueType type;
    if (FAILED(value->get_ValueType(&type))) return false;
    if (type == Json::JsonValueType_String) {
        std::wstring text;
        return stringValue(value, text) && unsignedInteger(text, build);
    }
    double number = 0;
    if (type != Json::JsonValueType_Number || FAILED(value->GetNumber(&number)) ||
        !std::isfinite(number) || number < 0 || number > 9007199254740991.0 || std::floor(number) != number)
        return false;
    build = static_cast<std::uint64_t>(number);
    return true;
}
ComPtr<Json::IJsonValue> alias(const JsonObject& object, std::initializer_list<const wchar_t*> names) {
    for (const auto name : names) {
        auto value = object.value(name);
        if (value) return value;
    }
    return {};
}
bool validId(const std::wstring& id) {
    if (id.empty() || id.size() > 200) return false;
    for (wchar_t c : id)
        if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
            (c >= L'0' && c <= L'9') || c == L'.' || c == L'_' || c == L'-')) return false;
    return true;
}
bool components(const std::wstring& version, std::vector<std::wstring>& parts) {
    if (version.empty() || version.size() > 4096) return false;
    size_t start = 0;
    while (start < version.size()) {
        size_t end = version.find(L'.', start);
        if (end == std::wstring::npos) end = version.size();
        if (end == start) return false;
        for (size_t i = start; i < end; ++i)
            if (version[i] < L'0' || version[i] > L'9') return false;
        while (start + 1 < end && version[start] == L'0') ++start;
        parts.push_back(version.substr(start, end - start));
        if (end == version.size()) return true;
        start = end + 1;
    }
    return false; // Chuỗi phiên bản kết thúc bằng dấu chấm.
}
}
bool compareVersions(const std::wstring& left, const std::wstring& right, int& result) {
    std::vector<std::wstring> a, b;
    if (!components(left, a) || !components(right, b)) return false;
    result = 0;
    const size_t count = a.size() > b.size() ? a.size() : b.size();
    for (size_t i = 0; i < count; ++i) {
        const std::wstring x = i < a.size() ? a[i] : L"0";
        const std::wstring y = i < b.size() ? b[i] : L"0";
        if (x != y) {
            result = x.size() != y.size() ? (x.size() > y.size() ? 1 : -1) : (x > y ? 1 : -1);
            return true;
        }
    }
    return true;
}
bool parseAppManifest(const std::wstring& json, AppManifest& result) {
    JsonObject object(json);
    AppManifest parsed;
    int ignored = 0;
    if (!object.valid() || !stringValue(object.value(L"applicationId").Get(), parsed.applicationId) ||
        !validId(parsed.applicationId) || !stringValue(object.value(L"version").Get(), parsed.version) ||
        !compareVersions(parsed.version, parsed.version, ignored) ||
        !buildValue(object.value(L"build").Get(), parsed.build)) return false;
    if (!stringValue(object.value(L"name").Get(), parsed.name)) parsed.name = L"HKey";
    result = parsed;
    return true;
}
UpdateOutcome evaluateRelease(const std::wstring& json, const AppManifest& installed, ReleaseInfo& latest) {
    latest = ReleaseInfo{};
    JsonObject object(json);
    if (!object.valid()) return UpdateOutcome::Unknown;
    auto identity = object.value(L"applicationId");
    std::wstring id;
    if (identity && (!stringValue(identity.Get(), id) || id != installed.applicationId))
        return UpdateOutcome::Unknown;
    // Endpoint EXE cố định theo update.txt; không ghép tên file hay đoán link /install.
    latest.packagePath = L"/download/" + installed.applicationId + L"/update";
    auto version = alias(object, {L"version", L"appVersion", L"latestVersion"});
    if (version) {
        int comparison = 0;
        if (!stringValue(version.Get(), latest.version) ||
            !compareVersions(latest.version, installed.version, comparison)) return UpdateOutcome::Unknown;
        return comparison > 0 ? UpdateOutcome::Available : UpdateOutcome::Current;
    }
    if (!buildValue(alias(object, {L"build", L"buildCode", L"build_code"}).Get(), latest.build))
        return UpdateOutcome::Unknown;
    return latest.build > installed.build ? UpdateOutcome::Available : UpdateOutcome::Current;
}
std::wstring metadataPath(const AppManifest& app) { return L"/" + app.applicationId + L".json"; }
std::wstring downloadPage(const AppManifest& app) { return L"https://apps.vnapps.com/?q=" + app.applicationId; }
bool freshUpdateCache(const UpdateCacheEntry& cache, const AppManifest& app, std::uint64_t now) {
    return cache.installed.applicationId == app.applicationId && cache.installed.version == app.version &&
        cache.installed.build == app.build && cache.checkedAt != 0 && now >= cache.checkedAt &&
        now - cache.checkedAt < 30ull * 60 * 1000;
}
bool UpdateCacheStore::load(UpdateCacheEntry& entry) const {
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, key_.c_str(), L"Cache", RRF_RT_REG_SZ, nullptr,
        nullptr, &bytes) != ERROR_SUCCESS || bytes < 2 || bytes > 256 * 1024 || bytes % sizeof(wchar_t)) return false;
    std::wstring text(bytes / sizeof(wchar_t), L'\0');
    if (RegGetValueW(HKEY_CURRENT_USER, key_.c_str(), L"Cache", RRF_RT_REG_SZ, nullptr,
        &text[0], &bytes) != ERROR_SUCCESS) return false;
    text.resize(bytes / sizeof(wchar_t));
    if (text.empty() || text.back() != L'\0') return false;
    text.pop_back();
    if (text.find(L'\0') != std::wstring::npos) return false;
    size_t offset = 0;
    const auto line = [&text, &offset](std::wstring& value) {
        const size_t end = text.find(L'\n', offset);
        if (end == std::wstring::npos) return false;
        value = text.substr(offset, end - offset);
        offset = end + 1;
        return true;
    };
    UpdateCacheEntry loaded;
    std::wstring schema, build, checked;
    int ignored = 0;
    if (!line(schema) || schema != L"HKey.UpdateCache.1" || !line(loaded.installed.applicationId) ||
        !validId(loaded.installed.applicationId) || !line(loaded.installed.version) ||
        !compareVersions(loaded.installed.version, loaded.installed.version, ignored) || !line(build) ||
        !unsignedInteger(build, loaded.installed.build) || !line(checked) ||
        !unsignedInteger(checked, loaded.checkedAt)) return false;
    loaded.metadata = text.substr(offset);
    entry = loaded;
    return true;
}
bool UpdateCacheStore::save(const UpdateCacheEntry& entry) const {
    // Ghi cùng một giá trị registry: thời điểm, danh tính bản cài và metadata gốc.
    const std::wstring text = L"HKey.UpdateCache.1\n" + entry.installed.applicationId + L"\n" +
        entry.installed.version + L"\n" + std::to_wstring(entry.installed.build) + L"\n" +
        std::to_wstring(entry.checkedAt) + L"\n" + entry.metadata;
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key_.c_str(), 0, nullptr, 0, KEY_SET_VALUE,
        nullptr, &key, nullptr) != ERROR_SUCCESS) return false;
    const LSTATUS status = RegSetValueExW(key, L"Cache", 0, REG_SZ,
        reinterpret_cast<const BYTE*>(text.c_str()), static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}
}
