#include "rencommon.hpp"
#include "../evalmini/lambdadecode.hpp"

namespace unmeo {

const char* const kNullText = "NULL";

bool startsWith(const std::string& s, const char* pre) {
    size_t n = 0;
    while (pre[n]) n++;
    if (s.size() < n) return false;
    return s.compare(0, n, pre) == 0;
}

bool startsWithStr(const std::string& s, const std::string& pre) {
    return startsWith(s, pre.c_str());
}

bool isCjkText(const std::string& s) {
    size_t k = 0;
    while (k < s.size()) {
        if (utfDecodeAt(s, k) > 0x2E7F) return true;
        unsigned char c = (unsigned char)s[k];
        k += (c < 0x80) ? 1 : ((c & 0xe0) == 0xc0) ? 2 : ((c & 0xf0) == 0xe0) ? 3 : 4;
    }
    return false;
}

std::string renName(const std::string& nm, const AliasState& al) {
    auto it = al.materialized.find(nm);
    return it != al.materialized.end() ? it->second : nm;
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
    return opInList(op, lst, (int)(sizeof(lst) / sizeof(lst[0])));
}

int offsetIndex(const std::unordered_map<long long, int>& tg, long long off) {
    auto it = tg.find(off);
    return it == tg.end() ? -1 : it->second;
}

std::string padIndent(int ind) {
    return std::string((size_t)(ind > 0 ? ind : 0) * 4, ' ');
}

bool opInList(const std::string& op, const char* const* lst, int cnt) {
    for (int k = 0; k < cnt; k++) if (op == lst[k]) return true;
    return false;
}

void splitCommaTrim(const std::string& ar, std::vector<std::string>& out) {
    size_t p = 0;
    while (p <= ar.size()) {
        size_t c = ar.find(',', p);
        std::string piece = c == std::string::npos ? ar.substr(p) : ar.substr(p, c - p);
        size_t a = piece.find_first_not_of(' ');
        size_t b = piece.find_last_not_of(' ');
        if (a != std::string::npos) out.push_back(piece.substr(a, b - a + 1));
        if (c == std::string::npos) break;
        p = c + 1;
    }
}

std::vector<std::string> splitLinesOf(const std::string& txt) {
    std::vector<std::string> out;
    size_t p = 0;
    while (p <= txt.size()) {
        size_t c = txt.find('\n', p);
        out.push_back(c == std::string::npos ? txt.substr(p) : txt.substr(p, c - p));
        if (c == std::string::npos) break;
        p = c + 1;
    }
    return out;
}

std::string joinNames(const std::vector<std::string>& v) {
    return joinLinesOf(v, ", ");
}

std::string joinLinesOf(const std::vector<std::string>& v, const std::string& sep) {
    std::string s;
    for (size_t k = 0; k < v.size(); k++) {
        if (k) s += sep;
        s += v[k];
    }
    return s;
}

bool isJunkNameText(const std::string& s) {
    return !s.empty() && isCjkText(s);
}

Value lambdaValueOf(const std::shared_ptr<PyCode>& c, const AliasState& al) {
    Value v = decodeLambda(c, 0, const_cast<AliasState*>(&al));
    if (!isJunkValue(v)) return v;
    EvalEnv env;
    env.aliases = const_cast<AliasState*>(&al);
    for (auto& kv : al.globalValues) env.global()[kv.first] = kv.second;
    EvalResult r = evalStatic(c, {}, env);
    return r.ok ? r.val : makeJunk();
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
            if (piece.size() >= 2 && (piece.front() == '\'' || piece.front() == '"') && piece.back() == piece.front())
                piece = piece.substr(1, piece.size() - 2);
            out.push_back(piece);
        }
        if (q == std::string::npos) break;
        p = q + 1;
    }
    return out;
}

}
