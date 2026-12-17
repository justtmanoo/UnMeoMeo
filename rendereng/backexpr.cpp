#include "stacksim.hpp"
#include <cstdlib>
#include <set>

namespace unmeo {

static const char* const kBackTransparent[] = {
    "EXTENDED_ARG", "NOT_TAKEN", "NOP", "RESUME", "CACHE", "TO_BOOL",
    "GET_ITER", "COPY", "SWAP", "MAKE_FUNCTION", "RERAISE",
    "LOAD_FAST_AND_CLEAR", "LOAD_SPECIAL",
};

static bool isBackTransparent(const std::string& op) {
    for (const char* q : kBackTransparent) if (op == q) return true;
    return false;
}

static int backProd(const std::string& op) {
    static const std::pair<const char*, int> tbl[] = {
        {"LOAD_CONST", 1}, {"LOAD_NAME", 1}, {"LOAD_GLOBAL", 1}, {"LOAD_FAST", 1},
        {"LOAD_FAST_BORROW", 1}, {"LOAD_FAST_CHECK", 1}, {"LOAD_CLOSURE", 1},
        {"LOAD_DEREF", 1}, {"PUSH_NULL", 1}, {"LOAD_SMALL_INT", 1},
        {"LOAD_FAST_LOAD_FAST", 2}, {"LOAD_COMMON_CONSTANT", 1},
    };
    for (auto& t : tbl) if (op == t.first) return t.second;
    return -1;
}

static bool isBalanceWalk(const std::vector<Ins>& in, const std::vector<char>& skip, int ui,
                          int maxback, int lo, int hi, int& start) {
    start = -1;
    if (ui <= 0) return false;
    int bal = 0;
    int i = ui - 1;
    int cnt = 0;
    while (i >= 0 && cnt < maxback) {
        const Ins& o = in[(size_t)i];
        const std::string& op = o.op;
        if (isBackTransparent(op)) {
            i--;
            cnt++;
            continue;
        }
        if (skip[(size_t)i] && op != "LOAD_CONST" && op != "PUSH_NULL") {
            i--;
            cnt++;
            continue;
        }
        if (op == "CALL") bal -= (int)o.arg + 1;
        else if (op == "BINARY_OP" || op == "COMPARE_OP" || op == "IS_OP" || op == "CONTAINS_OP") bal -= 1;
        else if (op == "UNARY_NEGATIVE" || op == "UNARY_NOT" || op == "UNARY_INVERT") {}
        else if (op == "LOAD_ATTR") bal += (!o.argrepr.empty() && o.argrepr.find("NULL") != std::string::npos) ? 1 : 0;
        else if (backProd(op) >= 0) {
            bal += backProd(op);
            if (op == "LOAD_GLOBAL" && !o.argrepr.empty() && o.argrepr.find("NULL") != std::string::npos) bal += 1;
        } else if (op == "BUILD_LIST" || op == "BUILD_TUPLE") bal += 1 - (int)o.arg;
        else if (op == "LIST_EXTEND") {}
        else if (op == "POP_TOP") bal += 1;
        else if (op == "FOR_ITER") bal += 1;
        else if (op == "STORE_FAST_LOAD_FAST") {}
        else if (op == "STORE_FAST_STORE_FAST") bal -= 2;
        else if (op == "LOAD_FAST_BORROW_LOAD_FAST_BORROW") bal += 2;
        else if (op == "UNPACK_SEQUENCE") bal -= (int)o.arg;
        else if (op == "LIST_APPEND") bal += 1;
        else if (op == "IMPORT_NAME") bal += 1;
        else if (startsWith(op, "POP_JUMP_IF")) bal -= 1;
        else if (op == "JUMP_FORWARD" || op == "JUMP_BACKWARD" || op == "JUMP_BACKWARD_NO_INTERRUPT") {}
        else break;
        if (bal == 1) start = i;
        if (bal > hi || bal < lo) break;
        i--;
        cnt++;
    }
    return start != -1;
}

int backExprStart(const std::vector<Ins>& in, std::vector<char>& skip, int ui, int maxback) {
    int start = -1;
    isBalanceWalk(in, skip, ui, maxback, -4096, 6, start);
    return start;
}

int condStart(const std::vector<Ins>& in, const std::vector<char>& skip, int ui) {
    int start = -1;
    isBalanceWalk(in, skip, ui, 200, -3, 6, start);
    return start;
}

std::string backExpr(const std::vector<Ins>& in, std::vector<char>& skip, int ui, const AliasState& al, int maxback) {
    if (ui <= 0) return "??";
    int start = backExprStart(in, skip, ui, maxback);
    int st = start != -1 ? start : ui - 1;
    std::string fallback;
    bool hasFallback = false;
    while (st < ui) {
        StackSim r = StackSim::bare(in, skip, al, false, 0);
        try {
            r.run(st, ui);
        } catch (RenderBudgetExceeded&) {
            st++;
            continue;
        }
        if (!r.st.empty()) {
            std::string txt = rvText(r.st.back(), al);
            if (r.st.size() == 1 && txt.find("??") == std::string::npos && txt.find("<item>") == std::string::npos) return txt;
            if (!hasFallback && r.st.size() > 1 && txt.find("??") == std::string::npos && txt.find("<item>") == std::string::npos) {
                fallback = txt;
                hasFallback = true;
            }
        }
        st++;
    }
    if (hasFallback) return fallback;
    StackSim r = StackSim::bare(in, skip, al, false, 0);
    try {
        r.run(start != -1 ? start : ui - 1, ui);
    } catch (RenderBudgetExceeded&) {
        return "??";
    }
    if (!r.st.empty()) {
        return rvText(r.st.back(), al);
    }
    return "??";
}

bool withDispatchAhead(const std::vector<Ins>& in, const std::vector<char>& skip, int i, int end) {
    int seen = 0;
    int k = i + 1;
    while (k < end && seen < 6) {
        if (skip[(size_t)k] || in[(size_t)k].op == "EXTENDED_ARG" || in[(size_t)k].op == "NOT_TAKEN" || in[(size_t)k].op == "NOP") {
            k++;
            continue;
        }
        if (in[(size_t)k].op == "WITH_EXCEPT_START") return true;
        seen++;
        k++;
    }
    return false;
}

static void collectClauseVars(const std::vector<Ins>& in, int& p, int lim, std::vector<std::string>& v2) {
    while (p < lim) {
        const Ins& q = in[(size_t)p];
        if (q.op == "STORE_FAST" || q.op == "STORE_NAME" || q.op == "STORE_DEREF") {
            v2.push_back(q.nameval);
            p++;
        } else if (q.op == "STORE_FAST_STORE_FAST") {
            std::string ar = q.argrepr;
            size_t c = 0;
            while (c <= ar.size()) {
                size_t d = ar.find(',', c);
                std::string piece = d == std::string::npos ? ar.substr(c) : ar.substr(c, d - c);
                size_t a = piece.find_first_not_of(' ');
                size_t b = piece.find_last_not_of(' ');
                if (a != std::string::npos) v2.push_back(piece.substr(a, b - a + 1));
                if (d == std::string::npos) break;
                c = d + 1;
            }
            p++;
        } else if (q.op == "STORE_FAST_LOAD_FAST") {
            std::string ar = q.argrepr;
            size_t d = ar.find(',');
            std::string piece = d == std::string::npos ? ar : ar.substr(0, d);
            size_t a = piece.find_first_not_of(' ');
            size_t b = piece.find_last_not_of(' ');
            if (a != std::string::npos) v2.push_back(piece.substr(a, b - a + 1));
            p++;
        } else if (q.op == "EXTENDED_ARG" || q.op == "NOT_TAKEN" || q.op == "NOP" || q.op == "SWAP"
                   || q.op == "FOR_ITER" || q.op == "JUMP_BACKWARD" || q.op == "END_FOR" || q.op == "POP_ITER") {
            p++;
        } else break;
    }
}

bool renderGenexpr(const std::shared_ptr<PyCode>& co, const AliasState& al,
                   std::string& expr, std::vector<GenClause>& clauses) {
    std::vector<Ins> in = decodeInsns(co, co->minor);
    DecoyResult dr = stripDecoys(in, al);
    std::vector<char>& skip = dr.skip;
    int n = (int)in.size();
    int fi = -1;
    for (int k = 0; k < n; k++) if (in[(size_t)k].op == "FOR_ITER") { fi = k; break; }
    if (fi == -1) return false;
    int k = fi + 1;
    std::vector<std::string> vars;
    collectClauseVars(in, k, n, vars);
    int yk = -1;
    for (int q = 0; q < n; q++) if (in[(size_t)q].op == "YIELD_VALUE" || in[(size_t)q].op == "LIST_APPEND") { yk = q; break; }
    if (yk == -1) return false;
    expr = backExpr(in, skip, yk, al);
    GenClause c0;
    c0.vars = vars;
    c0.hasIter = false;
    clauses.push_back(c0);
    int pos = k;
    while (pos < yk) {
        int g = -1;
        for (int m = pos; m < yk; m++) if (in[(size_t)m].op == "GET_ITER") { g = m; break; }
        if (g == -1) break;
        int f2 = g + 1;
        while (f2 < yk && (in[(size_t)f2].op == "EXTENDED_ARG" || in[(size_t)f2].op == "NOT_TAKEN" || in[(size_t)f2].op == "NOP")) f2++;
        if (!(f2 < yk && in[(size_t)f2].op == "FOR_ITER")) break;
        int p = f2 + 1;
        std::vector<std::string> v2;
        collectClauseVars(in, p, yk, v2);
        if (v2.empty()) break;
        GenClause cl;
        cl.vars = v2;
        cl.iter = backExpr(in, skip, g, al);
        cl.hasIter = true;
        clauses.push_back(cl);
        pos = p;
    }
    return true;
}

}
