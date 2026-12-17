#include "modfilter.hpp"
#include "modfilterinternal.hpp"
#include <regex>

namespace unmeo {

std::string wordClass() {
    return "[A-Za-z0-9_\\x80-\\xff]";
}

static std::regex compilePat(const std::string& pat) {
    std::string out;
    for (size_t k = 0; k < pat.size(); k++) {
        if (pat[k] == '\\' && k + 1 < pat.size() && pat[k + 1] == 'w') {
            out += wordClass();
            k++;
        } else out += pat[k];
    }
    return std::regex(out, std::regex::ECMAScript);
}

bool regexSearch(const std::string& pat, const std::string& txt) {
    return std::regex_search(txt, compilePat(pat));
}

bool regexMatch(const std::string& pat, const std::string& txt) {
    std::smatch m;
    return std::regex_search(txt, m, compilePat(pat), std::regex_constants::match_continuous);
}

bool regexFull(const std::string& pat, const std::string& txt) {
    return std::regex_match(txt, compilePat(pat));
}

std::string regexGroup1(const std::string& pat, const std::string& txt) {
    std::smatch m;
    if (std::regex_search(txt, m, compilePat(pat), std::regex_constants::match_continuous) && m.size() > 1) return m[1].str();
    return "";
}

std::vector<std::string> regexGroups(const std::string& pat, const std::string& txt) {
    std::smatch m;
    std::vector<std::string> out;
    if (std::regex_search(txt, m, compilePat(pat), std::regex_constants::match_continuous)) {
        for (size_t q = 1; q < m.size(); q++) out.push_back(m[q].str());
    }
    return out;
}

bool regexGroup1Search(const std::string& pat, const std::string& txt, std::string& g1) {
    std::smatch m;
    if (std::regex_search(txt, m, compilePat(pat), std::regex_constants::match_continuous)) {
        g1 = m.size() > 1 ? m[1].str() : std::string();
        return true;
    }
    return false;
}

std::string trimCopy(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n\f");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n\f");
    return s.substr(a, b - a + 1);
}

int indentWidth(const std::string& s) {
    int n = 0;
    for (char c : s) {
        if (c == ' ') n++;
        else if (c == '\t') n += 8 - (n % 8);
        else break;
    }
    return n;
}
bool hasCjkCode(const std::string& s) {
    size_t k = 0;
    size_t n = s.size();
    while (k < n) {
        unsigned char c = (unsigned char)s[k];
        if (c == '#') {
            while (k < n && s[k] != '\n') k++;
            continue;
        }
        if (c == '\'' || c == '"') {
            char q = (char)c;
            bool tri = (k + 2 < n && s[k + 1] == q && s[k + 2] == q);
            size_t step = tri ? 3 : 1;
            k += step;
            while (k < n) {
                if (s[k] == '\\') {
                    k += 2;
                    continue;
                }
                if (s[k] == q && (!tri || (k + 2 < n && s[k + 1] == q && s[k + 2] == q))) {
                    k += step;
                    break;
                }
                k++;
            }
            continue;
        }
        if (c < 0x80) {
            k++;
            continue;
        }
        unsigned int cp = 0;
        int extra = 0;
        if ((c & 0xE0) == 0xC0) {
            cp = c & 0x1F;
            extra = 1;
        } else if ((c & 0xF0) == 0xE0) {
            cp = c & 0x0F;
            extra = 2;
        } else if ((c & 0xF8) == 0xF0) {
            cp = c & 0x07;
            extra = 3;
        } else {
            k++;
            continue;
        }
        for (int q = 1; q <= extra && k + q < n; q++) cp = (cp << 6) | ((unsigned char)s[k + q] & 0x3F);
        if (cp > 0x2E7F) return true;
        k += extra + 1;
    }
    return false;
}

std::string joinLines(const std::vector<std::string>& v, const std::string& sep) {
    std::string out;
    for (size_t k = 0; k < v.size(); k++) {
        if (k) out += sep;
        out += v[k];
    }
    return out;
}

std::vector<std::string> splitWords(const std::string& txt) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : txt) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || (unsigned char)c >= 0x80) cur += c;
        else if (!cur.empty()) {
            out.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

}
