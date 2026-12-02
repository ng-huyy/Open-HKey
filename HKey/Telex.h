#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace hkey {
// Theo dõi một từ bằng Unicode dựng sẵn; lõi không phụ thuộc API Windows.
class Telex {
public:
    void type(wchar_t letter);
    void backspace();
    void reset();
    // Thu gọn ngữ cảnh trước khi lấy text() để tính phần đuôi cần thay thế.
    void prepareForInput();
    const std::wstring& text() const { return text_; }

private:
    struct Stroke {
        wchar_t key;
        std::uint64_t targets; // Mỗi bit chỉ một ký tự chịu tác động trong vùng 64 ký tự.
        bool tone; // Phím thanh cần đi theo nguyên âm khi vị trí đặt dấu thay đổi.
    };
    void rebuildStrokes();
    std::wstring text_;
    std::vector<Stroke> strokes_;
    bool literalWord_ = false;
    std::size_t discardedCharacters_ = 0;
};
}
