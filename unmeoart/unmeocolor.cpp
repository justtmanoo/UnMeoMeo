#include "unmeoart.hpp"
#include <unistd.h>

namespace unmeo {

static size_t utf8Len(unsigned char c) {
    if (c < 0x80) return 1;
    if ((c >> 5) == 0x6) return 2;
    if ((c >> 4) == 0xE) return 3;
    if ((c >> 3) == 0x1E) return 4;
    return 1;
}

static std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == '\n') {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

static size_t charCount(const std::string& s) {
    size_t n = 0;
    for (size_t q = 0; q < s.size();) {
        size_t k = utf8Len((unsigned char)s[q]);
        if (q + k > s.size()) k = s.size() - q;
        q += k;
        n++;
    }
    return n;
}

std::vector<std::string> stageGradient() {
    std::string dark = "100;100;100";
    std::string light = "255;255;255";
    return mixDynamic({dark, light, dark});
}

std::string colorDiagonal(const std::vector<std::string>& grad, const std::string& text) {
    std::vector<std::string> lines = splitLines(text);
    std::string result;
    size_t colorN = 0;
    for (auto& lin : lines) {
        size_t q = 0;
        while (q < lin.size()) {
            size_t n = utf8Len((unsigned char)lin[q]);
            if (q + n > lin.size()) n = lin.size() - q;
            std::string car = lin.substr(q, n);
            std::string stripped = car;
            while (!stripped.empty() && stripped.back() == ' ') stripped.pop_back();
            if (car != stripped) {
                result += std::string(car.size() - stripped.size(), ' ');
            }
            result += "\x1b[38;2;" + grad[colorN] + "m" + stripped + ansiWhite();
            if (colorN + 1 < grad.size()) colorN++;
            else colorN = 1;
            q += n;
        }
        result += "\n";
    }
    while (!result.empty() && result.back() == '\n') result.pop_back();
    return result;
}

std::string bannerMerge(const std::string& left, const std::string& right, bool center) {
    std::vector<std::string> ban1 = splitLines(left);
    std::vector<std::string> ban2 = splitLines(right);
    size_t split1 = ban1.size();
    size_t split2 = ban2.size();
    size_t spaces = 0;
    if (center) {
        if (split1 > split2) spaces = (split1 - split2) / 2;
        else if (split2 > split1) spaces = (split2 - split1) / 2;
    }
    size_t size = 0;
    for (auto& l : ban1) {
        size_t n = charCount(l);
        if (n > size) size = n;
    }
    for (auto& l : ban1) {
        size_t n = charCount(l);
        if (n < size) l += std::string(size - n, ' ');
    }
    size_t ban1line = 0;
    size_t ban2line = 0;
    std::string text;
    for (size_t q = 0; q < spaces; q++) {
        if (ban1.size() >= ban2.size()) {
            text += ban1[ban1line] + "\n";
            ban1line++;
        } else {
            text += std::string(size, ' ') + ban2[ban2line] + "\n";
            ban2line++;
        }
    }
    while (ban1line < ban1.size() || ban2line < ban2.size()) {
        std::string a = ban1line < ban1.size() ? ban1[ban1line] : std::string(size, ' ');
        std::string b = ban2line < ban2.size() ? ban2[ban2line] : std::string();
        text += a + b + "\n";
        ban1line++;
        ban2line++;
    }
    return text;
}

std::string stageSymbol(const std::string& symbol, const std::string& col, const std::string& bracket) {
    return bracket + "[" + col + symbol + bracket + "]" + ansiReset();
}

std::string stageLine(const std::string& text, const std::string& symbol) {
    std::string dark = ansiColor(100, 100, 100);
    std::string light = ansiWhite();
    return " " + stageSymbol(symbol, light, dark) + " " + colorDiagonal(stageGradient(), text) + light;
}

bool stdoutHasColor() {
    return isatty(1) != 0;
}

}
