#include "Telex.h"

#include <algorithm>
#include <cwctype>
#include <vector>

namespace hkey {
namespace {
// Hàng: a, ă, â, e, ê, i, o, ô, ơ, u, ư, y.
// Cột: ngang, sắc, huyền, hỏi, ngã, nặng. Các ký tự đều là Unicode dựng sẵn.
const wchar_t* const lower[] = {
    L"aáàảãạ", L"ăắằẳẵặ", L"âấầẩẫậ", L"eéèẻẽẹ",
    L"êếềểễệ", L"iíìỉĩị", L"oóòỏõọ", L"ôốồổỗộ",
    L"ơớờởỡợ", L"uúùủũụ", L"ưứừửữự", L"yýỳỷỹỵ"
};
const wchar_t* const upper[] = {
    L"AÁÀẢÃẠ", L"ĂẮẰẲẴẶ", L"ÂẤẦẨẪẬ", L"EÉÈẺẼẸ",
    L"ÊẾỀỂỄỆ", L"IÍÌỈĨỊ", L"OÓÒỎÕỌ", L"ÔỐỒỔỖỘ",
    L"ƠỚỜỞỠỢ", L"UÚÙỦŨỤ", L"ƯỨỪỬỮỰ", L"YÝỲỶỸỴ"
};
struct Letter {
    explicit Letter(wchar_t c) : raw(c), row(-1), tone(0), capital(false) {}
    wchar_t raw;
    int row;
    int tone;
    bool capital;
};

Letter decode(wchar_t c) {
    Letter result{c};
    for (int r = 0; r < 12; ++r)
        for (int t = 0; t < 6; ++t) {
            if (c == lower[r][t] || c == upper[r][t]) {
                result.row = r;
                result.tone = t;
                result.capital = c == upper[r][t];
                return result;
            }
        }
    return result;
}
wchar_t encode(const Letter& c) {
    return c.row < 0 ? c.raw : (c.capital ? upper : lower)[c.row][c.tone];
}
int baseRow(int row) {
    if (row == 1 || row == 2) return 0;
    if (row == 4) return 3;
    if (row == 7 || row == 8) return 6;
    if (row == 10) return 9;
    return row;
}
int tonePosition(const std::vector<Letter>& word) {
    std::vector<int> vowels;
    for (int i = 0; i < static_cast<int>(word.size()); ++i)
        if (word[i].row >= 0) vowels.push_back(i);
    if (vowels.empty()) return -1;
    // u trong qu và i trong gi thuộc âm đầu khi còn nguyên âm phía sau.
    if (vowels.size() > 1 && vowels.front() == 1) {
        const wchar_t first = static_cast<wchar_t>(std::towlower(word[0].raw));
        const int row = baseRow(word[1].row);
        if ((first == L'q' && row == 9) || (first == L'g' && row == 5))
            vowels.erase(vowels.begin());
    }
    for (auto i = vowels.rbegin(); i != vowels.rend(); ++i)
        if (baseRow(word[*i].row) != word[*i].row) return *i;
    if (vowels.size() >= 3) return vowels[vowels.size() - 2];
    if (vowels.size() == 2 && vowels.back() + 1 < static_cast<int>(word.size()))
        return vowels.back();
    return vowels.front();
}
void moveTone(std::vector<Letter>& word) {
    int tone = 0;
    for (auto& letter : word) {
        if (letter.tone) tone = letter.tone;
        letter.tone = 0;
    }
    const int position = tonePosition(word);
    if (position >= 0) word[position].tone = tone;
}
wchar_t plainLetter(const Letter& letter) {
    if (letter.row >= 0) return lower[baseRow(letter.row)][0];
    if (letter.raw == L'Đ') return L'đ';
    return static_cast<wchar_t>(std::towlower(letter.raw));
}
bool possibleSyllable(const std::vector<Letter>& word) {
    // Ngoại lệ viết tắt thông dụng: ddc -> đc, không chuyển sang gõ nguyên trạng.
    if (word.size() == 2 && plainLetter(word[0]) == L'đ' && plainLetter(word[1]) == L'c') return true;
    // Kiểm tra tiền tố đang gõ, không bắt buộc âm tiết đã hoàn chỉnh.
    // Cho phép gõ dấu muộn; chỉ loại cấu trúc không thể tiếp tục thành tiếng Việt.
    static const wchar_t* const onsets[] = {
        L"", L"b", L"c", L"ch", L"d", L"đ", L"g", L"gh", L"gi", L"h", L"k", L"kh",
        L"l", L"m", L"n", L"ng", L"ngh", L"nh", L"p", L"ph", L"qu", L"r", L"s", L"t", L"th", L"tr", L"v", L"x"
    };
    size_t firstVowel = 0;
    std::wstring onset;
    while (firstVowel < word.size() && word[firstVowel].row < 0)
        onset.push_back(plainLetter(word[firstVowel++]));
    if (firstVowel == word.size()) {
        for (const auto full : onsets)
            if (std::wstring(full).compare(0, onset.size(), onset) == 0) return true;
        return false;
    }
    // u trong qu và i trong gi có thể thuộc âm đầu, không tính vào cụm nguyên âm.
    if (onset == L"q" && firstVowel == 1 && word[1].row == 9 && !word[1].tone) {
        if (word.size() == 2) return true; // Tiền tố qu còn chờ nguyên âm chính.
        if (word[2].row < 0) return false;
        onset = L"qu";
        firstVowel = 2;
    } else if (onset == L"g" && firstVowel == 1 && word[1].row == 5 && !word[1].tone &&
        word.size() > 2 && word[2].row >= 0) {
        onset = L"gi";
        firstVowel = 2;
    }
    bool validOnset = false;
    for (const auto full : onsets) if (onset == full) validOnset = true;
    if (!validOnset) return false;
    size_t endVowels = firstVowel;
    while (endVowels < word.size() && word[endVowels].row >= 0) ++endVowels;
    if (endVowels - firstVowel > 3) return false;
    // Bỏ riêng dấu phụ để vẫn chấp nhận ie/uo/uye trước khi gõ ê/ô/ơ muộn.
    // Đây là kiểm tra tổ hợp chữ, chưa phải từ điển hay bộ kiểm tra chính tả đầy đủ.
    std::wstring vowelBases;
    for (size_t i = firstVowel; i < endVowels; ++i) vowelBases.push_back(plainLetter(word[i]));
    static const wchar_t* const vowelGroups[] = {
        L"a", L"ai", L"ao", L"au", L"ay", L"e", L"eo", L"eu",
        L"i", L"ia", L"ie", L"ieu", L"io", L"iu",
        L"o", L"oa", L"oai", L"oao", L"oau", L"oay", L"oe", L"oeo", L"oeu", L"oi", L"oo",
        L"u", L"ua", L"uai", L"uao", L"uau", L"uay", L"ue", L"ueu", L"ui",
        L"uo", L"uoi", L"uou", L"uu", L"uy", L"uya", L"uye", L"uyu",
        L"y", L"ye", L"yeu"
    };
    bool validVowels = false;
    for (const auto group : vowelGroups) if (vowelBases == group) validVowels = true;
    if (!validVowels) return false;
    std::wstring coda;
    for (size_t i = endVowels; i < word.size(); ++i) {
        if (word[i].row >= 0) return false; // Không mở lại nguyên âm sau âm cuối.
        coda.push_back(plainLetter(word[i]));
    }
    return coda.empty() || coda == L"c" || coda == L"ch" || coda == L"m" ||
        coda == L"n" || coda == L"ng" || coda == L"nh" || coda == L"p" || coda == L"t";
}
}

void Telex::type(wchar_t letter) {
    if (!((letter >= L'a' && letter <= L'z') || (letter >= L'A' && letter <= L'Z'))) {
        reset();
        return;
    }
    // Giới hạn vùng sửa lại và bộ nhớ ngay cả khi từ đang gõ rất dài.
    prepareForInput();
    if (literalWord_) {
        text_.push_back(letter);
        return;
    }
    std::vector<Letter> word;
    for (wchar_t c : text_) word.push_back(decode(c));
    const wchar_t key = static_cast<wchar_t>(std::towlower(letter));
    bool consumed = false;
    bool escape = false;
    std::uint64_t targets = 0;
    bool toneStroke = false;
    const std::wstring tones = L"sfrxj";
    const auto toneKey = tones.find(key);
    const int position = tonePosition(word);
    if (toneKey != std::wstring::npos && position >= 0) {
        targets = 1ull << position;
        toneStroke = true;
        const int tone = static_cast<int>(toneKey) + 1;
        escape = word[position].tone == tone;
        for (auto& c : word) c.tone = 0;
        if (!escape) word[position].tone = tone;
        consumed = true;
    } else if (key == L'z') {
        for (size_t i = 0; i < word.size(); ++i) {
            auto& c = word[i];
            if (c.tone || (c.row >= 0 && c.row != baseRow(c.row)) ||
                c.raw == L'đ' || c.raw == L'Đ') {
                consumed = true;
                targets |= 1ull << i;
            }
            c.tone = 0;
            c.row = baseRow(c.row);
            if (c.raw == L'đ') c.raw = L'd';
            if (c.raw == L'Đ') c.raw = L'D';
        }
    } else if (key == L'd') {
        for (auto i = word.rbegin(); i != word.rend(); ++i) {
            if (i->raw == L'd' || i->raw == L'D' || i->raw == L'đ' || i->raw == L'Đ') {
                targets = 1ull << (i.base() - word.begin() - 1);
                escape = i->raw == L'đ' || i->raw == L'Đ';
                i->raw = (i->raw == L'D' || i->raw == L'Đ') ?
                    (escape ? L'D' : L'Đ') : (escape ? L'd' : L'đ');
                consumed = true;
                break;
            }
        }
    } else if (key == L'a' || key == L'e' || key == L'o') {
        for (auto i = word.rbegin(); i != word.rend(); ++i) {
            if (i->row < 0) continue;
            const int target = key == L'a' ? 0 : (key == L'e' ? 3 : 6);
            if (baseRow(i->row) == target) {
                targets = 1ull << (i.base() - word.begin() - 1);
                const int shaped = target == 0 ? 2 : (target == 3 ? 4 : 7);
                escape = i->row == shaped;
                i->row = escape ? target : shaped;
                consumed = true;
            }
            break;
        }
    } else if (key == L'w') {
        int last = -1;
        for (int i = static_cast<int>(word.size()) - 1; i >= 0; --i)
            if (word[i].row >= 0) { last = i; break; }
        if (last >= 0) {
            const int base = baseRow(word[last].row);
            if (base == 0 || base == 6 || base == 9) {
                const int shaped = base == 0 ? 1 : (base == 6 ? 8 : 10);
                int previous = -1;
                if (base == 6 && last > 0 && baseRow(word[last - 1].row) == 9 &&
                    !(last == 2 && std::towlower(word[0].raw) == L'q'))
                    previous = last - 1;
                escape = word[last].row == shaped &&
                    (previous < 0 || word[previous].row == 10);
                if (escape && previous >= 0) {
                    // Với uwow, dấu móc của o đã tự điền từ w gõ trước o.
                    // w đầu tiên sau o chỉ xác nhận dấu đó, không phải yêu cầu bỏ dấu.
                    size_t horn = strokes_.size(), vowelO = strokes_.size();
                    for (size_t i = 0; i < strokes_.size(); ++i) {
                        const auto& stroke = strokes_[i];
                        if (!(stroke.targets & (1ull << last))) continue;
                        const wchar_t raw = static_cast<wchar_t>(std::towlower(stroke.key));
                        if (raw == L'w') horn = i;
                        if (raw == L'o') vowelO = i;
                    }
                    if (horn < vowelO && vowelO < strokes_.size()) escape = false;
                }
                word[last].row = escape ? base : shaped;
                if (previous >= 0) word[previous].row = escape ? 9 : 10;
                targets = 1ull << last;
                if (previous >= 0) targets |= 1ull << previous;
                consumed = true;
            }
        }
    }
    if (!consumed || escape) {
        targets |= 1ull << word.size();
        word.push_back(decode(letter));
        if (!escape && key == L'o' && word.size() >= 2 && word[word.size() - 2].row == 10) {
            // Ghép ư + o thành ươ trước khi đặt thanh, kể cả thanh đã gõ trên ư.
            const size_t previous = word.size() - 2;
            word.back().row = 8;
            // Một phím w nay tác động cả hai nguyên âm; Backspace phải giữ dấu
            // của ư khi xóa ơ, đồng thời vẫn khôi phục đúng phím đã gõ khi cần.
            for (auto i = strokes_.rbegin(); i != strokes_.rend(); ++i)
                if (std::towlower(i->key) == L'w' && (i->targets & (1ull << previous))) {
                    i->targets |= 1ull << (previous + 1);
                    break;
                }
        }
    }
    moveTone(word);
    strokes_.push_back({letter, targets, toneStroke});
    // Dấu thanh đi theo nguyên âm khi vị trí đặt dấu thay đổi trong lúc gõ.
    for (size_t i = 0; i < word.size(); ++i)
        if (word[i].tone)
            for (auto& stroke : strokes_) if (stroke.tone) stroke.targets = 1ull << i;
    if (!escape && !possibleSyllable(word)) {
        // Khôi phục phím thật đã gõ, kể cả phím dấu từng bị giữ lại hoặc thay chữ.
        text_.clear();
        for (const auto& stroke : strokes_) text_.push_back(stroke.key);
        literalWord_ = true;
        strokes_.clear();
        return;
    }
    text_.clear();
    for (const auto& c : word) text_.push_back(encode(c));
    // Lặp phím dấu để khôi phục là yêu cầu gõ nguyên trạng phần còn lại của từ.
    if (escape) {
        literalWord_ = true;
        strokes_.clear();
    }
}
void Telex::backspace() {
    if (!text_.empty()) {
        if (!literalWord_) {
            // Bỏ phím thuộc chữ đã xóa; giữ phím dấu dùng chung cho chữ còn lại (uow).
            const std::uint64_t removed = 1ull << (text_.size() - 1);
            for (auto& stroke : strokes_) stroke.targets &= ~removed;
            strokes_.erase(std::remove_if(strokes_.begin(), strokes_.end(),
                [](const Stroke& stroke) { return stroke.targets == 0; }), strokes_.end());
        }
        text_.pop_back();
    }
    else if (discardedCharacters_) --discardedCharacters_;
    if (literalWord_) {
        // Backspace cho phép sửa lại bằng Telex từ phần chữ còn đang hiện.
        // Dựng lại lịch sử để lần khôi phục sau không dùng phím đã xóa.
        literalWord_ = false;
        rebuildStrokes();
    }
}
void Telex::prepareForInput() {
    if (text_.size() >= 64) {
        discardedCharacters_ += text_.size();
        text_.clear();
        strokes_.clear();
    }
    // Chặn lịch sử tăng vô hạn khi liên tục đổi dấu trên cùng một ký tự.
    if (strokes_.size() >= 256) rebuildStrokes();
}
void Telex::rebuildStrokes() {
    // Chuẩn hóa lịch sử quá dài thành chuỗi Telex tương đương với chữ đang hiện.
    strokes_.clear();
    for (size_t i = 0; i < text_.size(); ++i) {
        const Letter c = decode(text_[i]);
        const std::uint64_t target = 1ull << i;
        if (c.row >= 0) {
            strokes_.push_back({(c.capital ? upper : lower)[baseRow(c.row)][0], target, false});
            if (c.row != baseRow(c.row)) {
                wchar_t mark = L'w';
                if (c.row == 2) mark = L'a';
                if (c.row == 4) mark = L'e';
                if (c.row == 7) mark = L'o';
                strokes_.push_back({mark, target, false});
            }
            if (c.tone) strokes_.push_back({L"sfrxj"[c.tone - 1], target, true});
        } else if (c.raw == L'đ' || c.raw == L'Đ') {
            strokes_.push_back({c.raw == L'Đ' ? L'D' : L'd', target, false});
            strokes_.push_back({L'd', target, false});
        } else {
            strokes_.push_back({c.raw, target, false});
        }
    }
}
void Telex::reset() {
    text_.clear();
    literalWord_ = false;
    discardedCharacters_ = 0;
    strokes_.clear();
}
}
