#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "UpdateData.h"
#include <windows.h>
#include <map>
#include <sstream>
#include <locale>
#include <vector>
#include <limits>
#include <cmath>

namespace hkey {
namespace {
struct JsonValue {
    enum Kind { Other, String, Number } kind = Other;
    std::wstring text;
};

// Only retain root properties, but validate the entire document. Avoid WinRT,
// which is unavailable on Windows 7, and bound untrusted update metadata.
class JsonObject {
public:
    explicit JsonObject(const std::wstring& text) : input_(text) {
        if (input_.size() > 64 * 1024) return;
        whitespace();
        valid_ = container(true, 0) && (whitespace(), position_ == input_.size());
    }
    bool valid() const { return valid_; }
    const JsonValue* value(const wchar_t* name) const {
        auto found = values_.find(name);
        return valid_ && found != values_.end() ? &found->second : nullptr;
    }
private:
    wchar_t peek() const { return position_ < input_.size() ? input_[position_] : 0; }
    bool take(wchar_t c) {
        if (position_ == input_.size() || input_[position_] != c) return false;
        ++position_;
        return true;
    }
    void whitespace() {
        while (peek() == L' ' || peek() == L'\t' || peek() == L'\r' || peek() == L'\n') ++position_;
    }
    bool hex(wchar_t& result) {
        unsigned code = 0;
        for (int i = 0; i < 4; ++i) {
            const wchar_t c = peek();
            unsigned digit;
            if (c >= L'0' && c <= L'9') digit = c - L'0';
            else if (c >= L'a' && c <= L'f') digit = c - L'a' + 10;
            else if (c >= L'A' && c <= L'F') digit = c - L'A' + 10;
            else return false;
            ++position_;
            code = code * 16 + digit;
        }
        result = static_cast<wchar_t>(code);
        return true;
    }
    bool string(std::wstring& result) {
        if (!take(L'"')) return false;
        result.clear();
        while (position_ < input_.size()) {
            wchar_t c = input_[position_++];
            if (c == L'"') return true;
            if (c < 0x20) return false;
            if (c == L'\\') {
                if (position_ == input_.size()) return false;
                c = input_[position_++];
                switch (c) {
                case L'"': case L'\\': case L'/': break;
                case L'b': c = L'\b'; break;
                case L'f': c = L'\f'; break;
                case L'n': c = L'\n'; break;
                case L'r': c = L'\r'; break;
                case L't': c = L'\t'; break;
                case L'u':
                    if (!hex(c)) return false;
                    if (c >= 0xD800 && c <= 0xDBFF) {
                        wchar_t low;
                        if (!take(L'\\') || !take(L'u') || !hex(low) || low < 0xDC00 || low > 0xDFFF) return false;
                        result += c;
                        c = low;
                    } else if (c >= 0xDC00 && c <= 0xDFFF) return false;
                    break;
                default: return false;
                }
            }
            result += c;
        }
        return false;
    }
    bool digit() const { return peek() >= L'0' && peek() <= L'9'; }
    bool number(JsonValue& value) {
        const size_t start = position_;
        take(L'-');
        if (!take(L'0')) {
            if (peek() < L'1' || peek() > L'9') return false;
            while (digit()) ++position_;
        }
        if (take(L'.')) {
            if (!digit()) return false;
            while (digit()) ++position_;
        }
        if (take(L'e') || take(L'E')) {
            if (!take(L'+')) take(L'-');
            if (!digit()) return false;
            while (digit()) ++position_;
        }
        value.kind = JsonValue::Number;
        value.text = input_.substr(start, position_ - start);
        return true;
    }
    bool literal(const wchar_t* text) {
        while (*text) if (!take(*text++)) return false;
        return true;
    }
    bool parseValue(JsonValue& value, unsigned depth) {
        whitespace();
        if (peek() == L'"') { value.kind = JsonValue::String; return string(value.text); }
        if (peek() == L'{') return container(true, depth);
        if (peek() == L'[') return container(false, depth);
        if (peek() == L't') return literal(L"true");
        if (peek() == L'f') return literal(L"false");
        if (peek() == L'n') return literal(L"null");
        return number(value);
    }
    bool container(bool object, unsigned depth) {
        if (depth >= 64 || !take(object ? L'{' : L'[')) return false;
        const wchar_t end = object ? L'}' : L']';
        whitespace();
        if (take(end)) return true;
        for (;;) {
            std::wstring key;
            if (object) {
                if (!string(key)) return false;
                whitespace();
                if (!take(L':')) return false;
            }
            JsonValue value;
            if (!parseValue(value, depth + 1)) return false;
            if (object && depth == 0 && !values_.emplace(key, value).second) return false;
            whitespace();
            if (take(end)) return true;
            if (!take(L',')) return false;
            whitespace();
        }
    }
    const std::wstring& input_;
    size_t position_ = 0;
    bool valid_ = false;
    std::map<std::wstring, JsonValue> values_;
};
bool stringValue(const JsonValue* value, std::wstring& text) {
    if (!value || value->kind != JsonValue::String) return false;
    text = value->text;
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
bool buildValue(const JsonValue* value, std::uint64_t& build) {
    if (!value) return false;
    if (value->kind == JsonValue::String) return unsignedInteger(value->text, build);
    std::wistringstream input(value->text);
    input.imbue(std::locale::classic());
    double number = 0;
    if (value->kind != JsonValue::Number || !(input >> number) || !input.eof() ||
        !std::isfinite(number) || number < 0 || number > 9007199254740991.0 || std::floor(number) != number)
        return false;
    build = static_cast<std::uint64_t>(number);
    return true;
}
const JsonValue* alias(const JsonObject& object, std::initializer_list<const wchar_t*> names) {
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
    if (!object.valid() || !stringValue(object.value(L"applicationId"), parsed.applicationId) ||
        !validId(parsed.applicationId) || !stringValue(object.value(L"version"), parsed.version) ||
        !compareVersions(parsed.version, parsed.version, ignored) ||
        !buildValue(object.value(L"build"), parsed.build)) return false;
    if (!stringValue(object.value(L"name"), parsed.name)) parsed.name = L"HKey";
    result = parsed;
    return true;
}
UpdateOutcome evaluateRelease(const std::wstring& json, const AppManifest& installed, ReleaseInfo& latest) {
    latest = ReleaseInfo{};
    JsonObject object(json);
    if (!object.valid()) return UpdateOutcome::Unknown;
    auto identity = object.value(L"applicationId");
    std::wstring id;
    if (identity && (!stringValue(identity, id) || id != installed.applicationId))
        return UpdateOutcome::Unknown;
    // Endpoint EXE cố định theo update.txt; không ghép tên file hay đoán link /install.
    latest.packagePath = L"/download/" + installed.applicationId + L"/update";
    auto version = alias(object, {L"version", L"appVersion", L"latestVersion"});
    if (version) {
        int comparison = 0;
        if (!stringValue(version, latest.version) ||
            !compareVersions(latest.version, installed.version, comparison)) return UpdateOutcome::Unknown;
        return comparison > 0 ? UpdateOutcome::Available : UpdateOutcome::Current;
    }
    if (!buildValue(alias(object, {L"build", L"buildCode", L"build_code"}), latest.build))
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
