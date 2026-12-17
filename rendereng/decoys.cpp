#include "rencommon.hpp"

namespace unmeo {

namespace {
bool isLoadNameOp(const std::string& op) {
    return op == "LOAD_CONST" || op == "LOAD_NAME" || op == "LOAD_GLOBAL"
        || op == "LOAD_FAST" || op == "LOAD_FAST_BORROW";
}

bool isLoadVarOp(const std::string& op) {
    return op == "LOAD_GLOBAL" || op == "LOAD_NAME" || op == "LOAD_FAST" || op == "LOAD_FAST_BORROW";
}

bool isTrueConst(const Ins& x) {
    return x.op == "LOAD_CONST" && x.constval.tag == 1 && x.constval.b;
}

bool isFalseConst(const Ins& x) {
    return x.op == "LOAD_CONST" && x.constval.tag == 1 && !x.constval.b;
}

bool isNoneConst(const Ins& x) {
    return x.op == "LOAD_CONST" && x.constval.isNone();
}

bool isEqCmp(const Ins& x) {
    return x.op == "COMPARE_OP" && x.nameval == "==";
}

bool isJumpIf(const std::string& op) {
    return startsWith(op, "POP_JUMP_IF");
}

bool isFiller3(const std::string& op) {
    return op == "EXTENDED_ARG" || op == "NOT_TAKEN" || op == "NOP";
}

}

static void synthClause(std::unordered_map<int, HandlerInfo>& hd, const std::vector<Ins>& in,
                        long long off) {
    int n = (int)in.size();
    if (off <= 0) return;
    int k = -1;
    for (int q = 0; q < n; q++) if (in[(size_t)q].off == off) { k = q; break; }
    if (k < 0 || k >= n) return;
    while (k < n && (in[(size_t)k].op == "EXTENDED_ARG" || in[(size_t)k].op == "NOT_TAKEN" || in[(size_t)k].op == "NOP")) k++;
    if (k >= n) return;
    if (hd.count(k)) return;
    int j = k;
    std::string excNm;
    bool hasExc = false;
    std::vector<std::string> excNames;
    int tupleCount = 0;
    while (j < n) {
        const Ins& q = in[(size_t)j];
        if (q.op == "LOAD_NAME" || q.op == "LOAD_GLOBAL" || q.op == "LOAD_FAST"
                || q.op == "LOAD_FAST_BORROW" || q.op == "LOAD_DEREF") {
            excNm = q.nameval;
            hasExc = true;
            excNames.push_back(q.nameval);
            j++;
            continue;
        }
        if (q.op == "BUILD_TUPLE") {
            tupleCount = (int)q.arg;
            j++;
            continue;
        }
        if (q.op == "CHECK_EXC_MATCH" || q.op == "CHECK_EG_MATCH") {
            j++;
            break;
        }
        if (isFiller3(q.op)) {
            j++;
            continue;
        }
        return;
    }
    if (!hasExc) return;
    if (tupleCount > 0 && (int)excNames.size() >= tupleCount) {
        excNames.erase(excNames.begin(), excNames.end() - tupleCount);
        std::string tt;
        for (size_t q5 = 0; q5 < excNames.size(); q5++) {
            if (q5) tt += ", ";
            tt += excNames[q5];
        }
        excNm = "(" + tt + ")";
    }
    if (isCjkText(excNm)) return;
    while (j < n && !isJumpIf(in[(size_t)j].op)) j++;
    if (j >= n) return;
    long long pjT = in[(size_t)j].target;
    j++;
    while (j < n && isFiller3(in[(size_t)j].op)) j++;
    if (!(j < n && (startsWith(in[(size_t)j].op, "STORE_") || in[(size_t)j].op == "POP_TOP"))) return;
    std::string bind;
    if (startsWith(in[(size_t)j].op, "STORE_") && !isCjkText(in[(size_t)j].nameval)
            && in[(size_t)j].nameval != "_") {
        bind = in[(size_t)j].nameval;
    }
    j++;
    if (j < n && in[(size_t)j].op == "NOP") j++;
    HandlerInfo h;
    h.exc = excNm;
    h.bind = bind;
    h.body = j;
    h.nxt = pjT;
    h.finally = false;
    hd[k] = h;
    synthClause(hd, in, pjT);
}

DecoyResult stripDecoys(const std::vector<Ins>& ins, const AliasState& al) {
    DecoyResult r;
    int n = (int)ins.size();
    r.skip.assign((size_t)n, 0);
    std::vector<char>& skip = r.skip;
    std::unordered_map<long long, int> tg;
    for (int k = 0; k < n; k++) tg[(long long)ins[(size_t)k].off] = k;
    auto T = [&](long long off) { return offsetIndex(tg, off); };
    auto mark = [&](int a, int b) {
        if (a < 0) a = 0;
        if (b > n) b = n;
        for (int q = a; q < b; q++) skip[(size_t)q] = 1;
    };
    int i = 0;
    while (i < n) {
        const Ins& o = ins[(size_t)i];
        if (o.op == "LOAD_CONST" && o.constval.isCode()) {
            int k = i;
            int lambdas = 0;
            while (k < n && lambdas < 2) {
                const Ins& q = ins[(size_t)k];
                if (q.op == "LOAD_CONST" && q.constval.isCode()) {
                    lambdas++;
                    k++;
                    continue;
                }
                static const char* const lst[] = {"MAKE_FUNCTION", "PUSH_NULL", "EXTENDED_ARG", "NOT_TAKEN", "NOP", "CALL"};
                if (opInList(q.op, lst, 6)) {
                    k++;
                    continue;
                }
                break;
            }
            if (lambdas == 2) {
                static const char* const lst[] = {"MAKE_FUNCTION", "PUSH_NULL", "EXTENDED_ARG", "NOT_TAKEN", "NOP", "CALL"};
                while (k < n && opInList(ins[(size_t)k].op, lst, 6)) k++;
            }
            if (lambdas == 2 && k < n && isEqCmp(ins[(size_t)k])) {
                int j = k + 1;
                while (j < n && ins[(size_t)j].op == "EXTENDED_ARG") j++;
                long long t1 = -1;
                bool hasT1 = false;
                if (j < n && isJumpIf(ins[(size_t)j].op)) {
                    t1 = ins[(size_t)j].target;
                    hasT1 = true;
                } else if (j < n && ins[(size_t)j].op == "COPY" && j + 3 < n
                        && isTrueConst(ins[(size_t)j + 1]) && ins[(size_t)j + 2].op == "IS_OP"
                        && isJumpIf(ins[(size_t)j + 3].op)) {
                    t1 = ins[(size_t)j + 3].target;
                    hasT1 = true;
                }
                if (hasT1) {
                    int e1 = T(t1);
                    if (e1 != -1) {
                        mark(i, e1);
                        i = e1;
                        if (i < n && isFalseConst(ins[(size_t)i]) && i + 2 < n
                                && ins[(size_t)i + 1].op == "IS_OP" && isJumpIf(ins[(size_t)i + 2].op)) {
                            int e2 = T(ins[(size_t)i + 2].target);
                            if (e2 != -1) {
                                mark(i, e2);
                                i = e2;
                            }
                        }
                        continue;
                    }
                }
            }
        }
        if (isLoadNameOp(o.op)) {
            int j = i + 1;
            int operands = 1;
            while (j < n && operands < 2) {
                const Ins& q = ins[(size_t)j];
                if (isLoadNameOp(q.op)) {
                    operands++;
                    j++;
                    continue;
                }
                if (isFiller3(q.op)) {
                    j++;
                    continue;
                }
                break;
            }
            if (operands == 2 && j < n && isEqCmp(ins[(size_t)j])) {
                int k2 = j + 1;
                while (k2 < n && ins[(size_t)k2].op == "EXTENDED_ARG") k2++;
                if (k2 + 2 < n && ins[(size_t)k2].op == "COPY" && isTrueConst(ins[(size_t)k2 + 1])
                        && ins[(size_t)k2 + 2].op == "IS_OP") {
                    int k3 = k2 + 3;
                    while (k3 < n && ins[(size_t)k3].op == "EXTENDED_ARG") k3++;
                    if (k3 < n && isJumpIf(ins[(size_t)k3].op)) {
                        int e1 = T(ins[(size_t)k3].target);
                        if (e1 != -1) {
                            mark(i, e1);
                            i = e1;
                            if (i < n && isFalseConst(ins[(size_t)i]) && i + 2 < n
                                    && ins[(size_t)i + 1].op == "IS_OP" && isJumpIf(ins[(size_t)i + 2].op)) {
                                int e2 = T(ins[(size_t)i + 2].target);
                                if (e2 != -1) {
                                    mark(i, e2);
                                    i = e2;
                                }
                            }
                            continue;
                        }
                    }
                }
            }
        }
        if (isLoadVarOp(o.op) && isCjkText(o.nameval)) {
            int j = i + 1;
            static const char* const lst[] = {"PUSH_NULL", "EXTENDED_ARG", "NOT_TAKEN", "LOAD_CONST",
                "LOAD_NAME", "LOAD_GLOBAL", "LOAD_FAST", "LOAD_FAST_BORROW", "MAKE_FUNCTION", "LOAD_SMALL_INT"};
            while (j < n && opInList(ins[(size_t)j].op, lst, 10)) j++;
            bool saw = false;
            while (j < n && ins[(size_t)j].op == "CALL") {
                saw = true;
                j++;
            }
            if (saw && j < n && ins[(size_t)j].op == "RAISE_VARARGS") {
                mark(i, j + 1);
                i = j + 1;
                continue;
            }
        }
        if (o.op == "PUSH_NULL") {
            int j = i + 1;
            while (j < n && isFiller3(ins[(size_t)j].op)) j++;
            if (j < n && ins[(size_t)j].op == "CALL" && j + 1 < n && ins[(size_t)j + 1].op == "RAISE_VARARGS") {
                mark(i, j + 2);
                i = j + 2;
                continue;
            }
        }
        if (o.op == "LOAD_ATTR" && o.nameval == "args" && i > 0) {
            int p = i - 1;
            while (p > 0 && isFiller3(ins[(size_t)p].op)) p--;
            if (p >= 0 && isLoadVarOp(ins[(size_t)p].op) && isCjkText(ins[(size_t)p].nameval)) {
                int j = i + 1;
                static const char* const lst[] = {"EXTENDED_ARG", "LOAD_CONST", "MAKE_FUNCTION", "PUSH_NULL",
                    "CALL", "BINARY_OP", "BINARY_SUBSCR", "NOP", "NOT_TAKEN"};
                while (j < n && opInList(ins[(size_t)j].op, lst, 8)) {
                    if (ins[(size_t)j].op == "BINARY_OP" && ins[(size_t)j].argrepr != "[]") break;
                    j++;
                }
                if (j < n && isEqCmp(ins[(size_t)j])) {
                    j++;
                    while (j < n && ins[(size_t)j].op == "EXTENDED_ARG") j++;
                    if (j < n && isJumpIf(ins[(size_t)j].op)) {
                        mark(i - 1, j + 1);
                        i = j + 1;
                        continue;
                    }
                }
            }
        }
        if (o.op == "PUSH_EXC_INFO") {
            int j2 = i + 1;
            bool ok2 = false;
            static const char* const lst[] = {"EXTENDED_ARG", "NOT_TAKEN", "NOP", "COPY", "POP_EXCEPT", "POP_TOP",
                "SWAP", "LOAD_CONST", "MAKE_FUNCTION", "PUSH_NULL", "CALL", "LOAD_FAST", "LOAD_FAST_BORROW",
                "DELETE_FAST", "STORE_FAST", "BINARY_OP", "LOAD_ATTR"};
            while (j2 < n && j2 < i + 40) {
                const Ins& q2 = ins[(size_t)j2];
                if (q2.op == "RERAISE") {
                    ok2 = true;
                    break;
                }
                if (skip[(size_t)j2] || opInList(q2.op, lst, 17)) {
                    j2++;
                    continue;
                }
                if (q2.op == "LOAD_GLOBAL" || q2.op == "LOAD_NAME") {
                    std::string rn2 = renName(q2.nameval, al);
                    if (rn2 == "eval" || rn2 == "str" || isCjkText(q2.nameval) || startsWith(q2.nameval, "__")) {
                        j2++;
                        continue;
                    }
                }
                break;
            }
            if (ok2) {
                int k5 = j2;
                static const char* const lst2[] = {"RERAISE", "COPY", "POP_EXCEPT", "EXTENDED_ARG", "NOT_TAKEN", "NOP"};
                while (k5 < n && opInList(ins[(size_t)k5].op, lst2, 6)) k5++;
                mark(i, k5);
                i = k5;
                continue;
            }
            int j = i + 1;
            bool hasExc = false;
            std::string excNm;
            std::vector<std::string> excNames;
            int tupleFrom = -1;
            int tupleCount = 0;
            while (j < n) {
                const Ins& q = ins[(size_t)j];
                if (q.op == "LOAD_NAME" || q.op == "LOAD_GLOBAL" || q.op == "LOAD_FAST"
                        || q.op == "LOAD_FAST_BORROW" || q.op == "LOAD_DEREF") {
                    excNm = q.nameval;
                    hasExc = true;
                    if (tupleFrom == -1) tupleFrom = j;
                    excNames.push_back(q.nameval);
                    j++;
                    continue;
                }
                if (q.op == "BUILD_TUPLE") {
                    tupleCount = (int)q.arg;
                    j++;
                    continue;
                }
                if (q.op == "CHECK_EXC_MATCH" || q.op == "CHECK_EG_MATCH") {
                    j++;
                    break;
                }
                if (isFiller3(q.op)) {
                    j++;
                    continue;
                }
                break;
            }
            if (tupleCount > 0 && (int)excNames.size() >= tupleCount) {
                excNames.erase(excNames.begin(), excNames.end() - tupleCount);
                std::string tt;
                for (size_t q5 = 0; q5 < excNames.size(); q5++) {
                    if (q5) tt += ", ";
                    tt += excNames[q5];
                }
                excNm = "(" + tt + ")";
            }
            if (hasExc && j < n) {
                while (j < n && !isJumpIf(ins[(size_t)j].op)) j++;
                if (j < n) {
                    long long pjT = ins[(size_t)j].target;
                    j++;
                    while (j < n && isFiller3(ins[(size_t)j].op)) j++;
                    if (j < n && (startsWith(ins[(size_t)j].op, "STORE_") || ins[(size_t)j].op == "POP_TOP")) {
                        std::string bind;
                        if (startsWith(ins[(size_t)j].op, "STORE_") && !isCjkText(ins[(size_t)j].nameval)
                                && ins[(size_t)j].nameval != "_") {
                            bind = ins[(size_t)j].nameval;
                        }
                        j++;
                        if (j < n && ins[(size_t)j].op == "NOP") j++;
                        bool fin = false;
                        int k4 = j;
                        int seen = 0;
                        while (k4 < n && seen < 8) {
                            const Ins& q4 = ins[(size_t)k4];
                            if ((q4.op == "JUMP_BACKWARD" || q4.op == "JUMP_BACKWARD_NO_INTERRUPT")
                                    && q4.hasTarget && q4.target < o.off) {
                                fin = true;
                                break;
                            }
                            static const char* const lst3[] = {"POP_EXCEPT", "RERAISE", "COPY", "EXTENDED_ARG", "NOT_TAKEN", "NOP", "POP_TOP"};
                            if (opInList(q4.op, lst3, 7)) {
                                k4++;
                                seen++;
                                continue;
                            }
                            break;
                        }
                        mark(i, j);
                        if (!isCjkText(excNm)) {
                            HandlerInfo h;
                            h.exc = excNm;
                            h.bind = bind;
                            h.body = j;
                            h.nxt = pjT;
                            h.finally = fin;
                            r.handlers[i] = h;
                        }
                        synthClause(r.handlers, ins, pjT);
                        i = j;
                        continue;
                    }
                }
            }
        }
        if (isNoneConst(o) && i + 1 < n && startsWith(ins[(size_t)i + 1].op, "STORE_")) {
            int j = i + 1;
            while (j < n && startsWith(ins[(size_t)j].op, "STORE_")) j++;
            bool ok = false;
            while (j < n && startsWith(ins[(size_t)j].op, "DELETE_")) {
                j++;
                ok = true;
            }
            if (ok) {
                mark(i, j);
                i = j;
                continue;
            }
        }
        if (o.op == "LOAD_GLOBAL" || o.op == "LOAD_NAME") {
            std::string rn = renName(o.nameval, al);
            bool junkFn = rn == "eval" || rn == "str" || isCjkText(o.nameval) || startsWith(o.nameval, "__");
            if (isCjkText(o.nameval)) {
                auto it = al.materialized.find(o.nameval);
                if (it != al.materialized.end() && it->second != "eval" && it->second != "str") junkFn = false;
            }
            if (junkFn) {
                int j = i + 1;
                static const char* const lst[] = {"PUSH_NULL", "EXTENDED_ARG", "NOT_TAKEN", "LOAD_CONST",
                    "LOAD_NAME", "LOAD_GLOBAL", "LOAD_FAST", "LOAD_FAST_BORROW", "MAKE_FUNCTION", "LOAD_SMALL_INT"};
                while (j < n && opInList(ins[(size_t)j].op, lst, 10)) j++;
                bool saw = false;
                while (j < n && ins[(size_t)j].op == "CALL") {
                    saw = true;
                    j++;
                }
                if (saw && j < n && ins[(size_t)j].op == "POP_TOP") {
                    mark(i, j + 1);
                    i = j + 1;
                    continue;
                }
            }
        }
        if (o.op == "BUILD_TUPLE") {
            int j = i + 1;
            while (j < n && ins[(size_t)j].op == "EXTENDED_ARG") j++;
            if (j < n && ins[(size_t)j].op == "POP_TOP") {
                int s = i - 1;
                static const char* const lst[] = {"LOAD_GLOBAL", "LOAD_NAME", "LOAD_CONST", "LOAD_FAST", "LOAD_FAST_BORROW", "EXTENDED_ARG"};
                while (s >= 0 && opInList(ins[(size_t)s].op, lst, 6)) s--;
                mark(s + 1, j + 1);
                i = j + 1;
                continue;
            }
        }
        i++;
    }
    auto rewindPair = [&](int q) {
        if (q < 0 || q + 1 >= n) return false;
        if (ins[(size_t)q].op != "SWAP") return false;
        int m = q + 1;
        while (m < n && isFiller3(ins[(size_t)m].op)) m++;
        if (m >= n || ins[(size_t)m].op != "POP_EXCEPT") return false;
        bool near = false;
        for (int z = q - 1; z >= 0 && z >= q - 6 && !near; z--) if (skip[(size_t)z]) near = true;
        for (int z = m + 1; z < n && z <= m + 6 && !near; z++) if (skip[(size_t)z]) near = true;
        if (!near) return false;
        for (int z = q; z <= m; z++) skip[(size_t)z] = 1;
        return true;
    };
    bool again = true;
    while (again) {
        again = false;
        for (int q = 0; q < n; q++) if (!skip[(size_t)q] && rewindPair(q)) again = true;
        for (int q = 0; q < n; q++) {
            if (skip[(size_t)q]) continue;
            const Ins& a = ins[(size_t)q];
            if (!(a.op == "LOAD_CONST" && a.constval.tag == 4)) continue;
            int a2 = q + 1;
            while (a2 < n && isFiller3(ins[(size_t)a2].op)) a2++;
            if (a2 >= n || !(ins[(size_t)a2].op == "LOAD_CONST" && ins[(size_t)a2].constval.tag == 4)) continue;
            int a3 = a2 + 1;
            while (a3 < n && isFiller3(ins[(size_t)a3].op)) a3++;
            if (a3 >= n || !isEqCmp(ins[(size_t)a3])) continue;
            int a4 = a3 + 1;
            while (a4 < n && isFiller3(ins[(size_t)a4].op)) a4++;
            if (a4 >= n || !isJumpIf(ins[(size_t)a4].op)) continue;
            int bj = -1;
            for (int z = a4 + 1; z < n; z++) {
                if (isFiller3(ins[(size_t)z].op) || skip[(size_t)z]) continue;
                if (ins[(size_t)z].op == "JUMP_FORWARD") { bj = z; break; }
                bj = -2;
                break;
            }
            if (bj < 0) continue;
            int e1 = T(ins[(size_t)a4].target);
            if (e1 <= bj || e1 >= n) continue;
            int e2 = e1;
            while (e2 < n && (isFiller3(ins[(size_t)e2].op) || skip[(size_t)e2])) e2++;
            if (e2 >= n || ins[(size_t)e2].op != "JUMP_FORWARD") continue;
            (void)0;
            for (int z = q; z <= e2 && z < n; z++) skip[(size_t)z] = 1;
            again = true;
        }
    }
    return r;
}

}
