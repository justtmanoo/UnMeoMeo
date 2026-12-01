#include "rencommon.hpp"

namespace unmeo {

const char* const kNullText = "NULL";

bool startsWith(const std::string& s, const char* pre) {
    size_t n = 0;
    while (pre[n]) n++;
    if (s.size() < n) return false;
    return s.compare(0, n, pre) == 0;
}

bool isCjkText(const std::string& s) {
    size_t k = 0;
    while (k < s.size()) {
        long long cp = utfDecodeAt(s, k);
        if (cp > 0x2E7F) return true;
        unsigned char c = (unsigned char)s[k];
        k += (c < 0x80) ? 1 : ((c & 0xe0) == 0xc0) ? 2 : ((c & 0xf0) == 0xe0) ? 3 : 4;
    }
    return false;
}

std::string renName(const std::string& nm, const AliasState& al) {
    auto it = al.materialized.find(nm);
    if (it != al.materialized.end()) return it->second;
    return nm;
}

bool isSkipOp(const std::string& op) {
    static const char* const lst[] = {
        "EXTENDED_ARG", "NOT_TAKEN", "NOP", "RESUME", "CACHE", "TO_BOOL",
        "MAKE_FUNCTION", "RERAISE", "END_FOR", "POP_ITER", "GET_ITER",
        "JUMP_FORWARD", "JUMP_BACKWARD", "CHECK_EXC_MATCH", "SET_FUNCTION_ATTRIBUTE",
        "COPY_FREE_VARS", "MAKE_CELL", "RETURN_GENERATOR", "POP_EXCEPT",
        "LOAD_SPECIAL", "WITH_EXCEPT_START", "PRECALL", "COPY_FREE_VARS_SIMPLE",
        "JUMP_BACKWARD_NO_INTERRUPT", "SEND",
        "CLEANUP_THROW", "INSTRUMENTED_RETURN_VALUE", "GET_YIELD_FROM_ITER",
        "END_SEND", "INTRINSIC_1_STAR",
    };
    for (const char* q : lst) if (op == q) return true;
    return false;
}

bool isCodeConst(const Ins& x) {
    return x.op == "LOAD_CONST" && x.constval.isCode();
}

int offsetIndex(const std::unordered_map<long long, int>& tg, long long off) {
    auto it = tg.find(off);
    return it == tg.end() ? -1 : it->second;
}

}

namespace unmeo {

std::string joinNames(const std::vector<std::string>& v) {
    std::string s;
    for (size_t k = 0; k < v.size(); k++) {
        if (k) s += ", ";
        s += v[k];
    }
    return s;
}

std::string replaceAll(std::string s, const std::string& a, const std::string& b) {
    size_t p = 0;
    while ((p = s.find(a, p)) != std::string::npos) {
        s.replace(p, a.size(), b);
        p += b.size();
    }
    return s;
}


std::vector<std::string> parseTupleRepr(const std::string& txt) {
    std::vector<std::string> out;
    if (txt.size() < 2 || txt.front() != '(' || txt.back() != ')') return out;
    std::string inner = txt.substr(1, txt.size() - 2);
    size_t p = 0;
    while (p < inner.size()) {
        size_t q = inner.find(',', p);
        std::string piece = q == std::string::npos ? inner.substr(p) : inner.substr(p, q - p);
        size_t a = piece.find_first_not_of(' ');
        if (a != std::string::npos) {
            piece = piece.substr(a);
            if (piece.size() >= 2 && (piece.front() == '\'' || piece.front() == '"') && piece.back() == piece.front()) piece = piece.substr(1, piece.size() - 2);
            out.push_back(piece);
        }
        if (q == std::string::npos) break;
        p = q + 1;
    }
    return out;
}

}

namespace unmeo {

bool startsWithStr(const std::string& s, const std::string& pre) {
    return startsWith(s, pre.c_str());
}

}
