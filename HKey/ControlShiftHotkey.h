#pragma once

namespace hkey {
class ControlShiftHotkey {
public:
    enum class Key { Control, Shift, Other };

    // Trạng thái Ctrl/Shift được lấy TRƯỚC sự kiện, theo quy ước của hook bàn phím.
    // Trả về true đúng một lần khi bắt đầu thả tổ hợp chỉ gồm Ctrl+Shift.
    bool update(Key key, bool down, bool controlDown, bool shiftDown, bool otherModifierDown) {
        if (key == Key::Other) {
            if (down) pending_ = false;
        } else if (!down && pending_) {
            pending_ = false;
            return true;
        } else if (down && !otherModifierDown &&
            ((key == Key::Control && shiftDown) || (key == Key::Shift && controlDown))) {
            pending_ = true;
        }
        return false;
    }

private:
    bool pending_ = false;
};
}
