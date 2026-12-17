#include "stacksim.hpp"
#include <cstdlib>
#include <functional>

namespace unmeo {

static bool isBoolFoldOp(const std::string& op) {
    return op == "POP_JUMP_IF_TRUE" || op == "POP_JUMP_IF_FALSE";
}

static bool fillerOp(const std::string& op) {
    return op == "EXTENDED_ARG" || op == "NOT_TAKEN" || op == "NOP" || op == "TO_BOOL";
}

static bool branchOp(const std::string& op) {
    return startsWith(op, "JUMP") || startsWith(op, "POP_JUMP") || op == "FOR_ITER"
            || op == "SEND" || op == "RETURN_VALUE" || op == "RETURN_CONST" || op == "RERAISE";
}


int fwdStmtEnd(const std::vector<Ins>& in, const std::vector<char>& sk, int from, int end,
                      const std::function<int(long long)>& T) {
    int depth = 1;
    int k = from;
    int steps = 0;
    while (k < end && steps < 4000) {
        steps++;
        const Ins& q = in[(size_t)k];
        const std::string& op = q.op;
        if (sk[(size_t)k]) { k++; continue; }
        if (op == "EXTENDED_ARG" || op == "NOT_TAKEN" || op == "NOP" || op == "RESUME" || op == "CACHE"
                || op == "TO_BOOL" || op == "MAKE_FUNCTION" || op == "GET_ITER" || op == "COPY"
                || op == "SWAP" || op == "SET_FUNCTION_ATTRIBUTE" || op == "COPY_FREE_VARS"
                || op == "MAKE_CELL" || op == "FORMAT_SIMPLE" || op == "FORMAT_VALUE"
                || op == "CONVERT_VALUE" || op == "LOAD_SPECIAL") { k++; continue; }
        if (startsWith(op, "JUMP_BACKWARD") || startsWith(op, "POP_JUMP")) return -1;
        if (op == "FOR_ITER" || op == "SEND" || op == "RERAISE" || op == "POP_EXCEPT"
                || op == "PUSH_EXC_INFO" || op == "CHECK_EXC_MATCH") return -1;
        int net = 0;
        if (op == "CALL" || op == "CALL_KW") net = -((int)q.arg + 1);
        else if (op == "CALL_FUNCTION_EX") net = -1 - (int)q.arg;
        else if (op == "LOAD_GLOBAL" || op == "LOAD_NAME") net = (!q.argrepr.empty() && q.argrepr.find("NULL") != std::string::npos) ? 2 : 1;
        else if (op == "LOAD_ATTR") net = (!q.argrepr.empty() && q.argrepr.find("NULL") != std::string::npos) ? 1 : 0;
        else if (op == "LOAD_SUPER_ATTR") net = -1;
        else if (op == "PUSH_NULL" || op == "LOAD_CONST" || op == "LOAD_FAST" || op == "LOAD_DEREF"
                || op == "LOAD_FAST_BORROW" || op == "LOAD_FAST_CHECK" || op == "LOAD_CLOSURE"
                || op == "LOAD_SMALL_INT" || op == "LOAD_COMMON_CONSTANT" || op == "LOAD_BUILD_CLASS") net = 1;
        else if (op == "LOAD_FAST_LOAD_FAST" || op == "LOAD_FAST_BORROW_LOAD_FAST_BORROW") net = 2;
        else if (op == "BINARY_OP" || op == "COMPARE_OP" || op == "IS_OP" || op == "CONTAINS_OP") net = -1;
        else if (op == "BUILD_TUPLE" || op == "BUILD_LIST" || op == "BUILD_SET" || op == "BUILD_STRING"
                || op == "BUILD_SLICE") net = 1 - (int)q.arg;
        else if (op == "BUILD_MAP") net = 1 - 2 * (int)q.arg;
        else if (op == "UNARY_NEGATIVE" || op == "UNARY_NOT" || op == "UNARY_INVERT") net = 0;
        else if (op == "POP_TOP") net = -1;
        else if (startsWith(op, "STORE_")) net = (op == "STORE_ATTR" || op == "STORE_SUBSCR" || op == "STORE_SLICE") ? -2 : -1;
        else if (op == "LIST_APPEND" || op == "SET_ADD" || op == "MAP_ADD" || op == "LIST_EXTEND") net = -1;
        else if (op == "IMPORT_NAME") net = -1;
        else if (op == "IMPORT_FROM") net = 1;
        else if (op == "UNPACK_SEQUENCE") net = (int)q.arg - 1;
        else if (op == "JUMP_FORWARD") {
            int t = T(q.target);
            if (t <= k) return -1;
            k = t;
            continue;
        } else if (op == "RETURN_VALUE" || op == "RETURN_CONST" || op == "RAISE_VARARGS") return -1;
        else return -1;
        depth += net;
        k++;
        if (depth <= 0) return k;
    }
    return -1;
}

int StackSim::handleJump(int i, int end) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    const Ins& o = in[(size_t)i];
    const std::string& op = o.op;
    auto T = [&](long long off) { return offsetIndex(tg, off); };
    int ti = T(o.target);
    if (op == "POP_JUMP_IF_FALSE" && ti > i + 2 && ti <= end && ti < (int)in.size() && !st.empty()
            && in[(size_t)i + 1].op == "POP_TOP"
            && st.back().isKind("CMP") && st.back().extra.size() == 3) {
        RVal c0 = st.back();
        int term = ti - 1;
        while (term > i && (sk[(size_t)term] || fillerOp(in[(size_t)term].op))) term--;
        const std::string& top = in[(size_t)term].op;
        bool termOk = term > i + 2 && (top == "RETURN_VALUE" || top == "RETURN_CONST" || top == "RERAISE"
                || startsWith(top, "STORE_"));
        int cq = -1;
        if (termOk) {
            for (int q = term - 1; q > i; q--) {
                if (fillerOp(in[(size_t)q].op)) continue;
                if (in[(size_t)q].op == "COMPARE_OP") cq = q;
                break;
            }
        }
        if (cq != -1) {
            std::string r = backExpr(in, sk, cq, *al);
            std::string op2 = in[(size_t)cq].argrepr;
            if (r.find("??") == std::string::npos) {
                for (int q = i + 1; q < term; q++) sk[(size_t)q] = 1;
                std::string head = c0.text;
                if (head.size() > 2 && head.front() == '(' && head.back() == ')') {
                    int d = 0;
                    bool wrap = true;
                    for (size_t q = 0; q < head.size(); q++) {
                        if (head[q] == '(') d++;
                        else if (head[q] == ')') d--;
                        if (d == 0 && q + 1 < head.size()) { wrap = false; break; }
                    }
                    if (wrap) head = head.substr(1, head.size() - 2);
                }
                RVal v = RVal::of("CMP", "(" + head + " " + op2 + " " + r + ")");
                st.back() = v;
                return term;
            }
        }
    }
    if (isBoolFoldOp(op) && ti > i + 1 && !st.empty() && xd <= 4) {
        int k = i + 1;
        while (k < ti && fillerOp(in[(size_t)k].op)) k++;
        bool clean = true;
        for (int q = i + 1; q < ti; q++) {
            if (sk[(size_t)q]) continue;
            if (branchOp(in[(size_t)q].op)) { clean = false; break; }
        }
        if (k < ti && in[(size_t)k].op == "POP_TOP") k++;
        if (k < ti && clean) {
            int bs = k;
            StackSim rb = StackSim::bare(in, sk, *al, comp, xd + 1);
            try {
                rb.run(bs, ti);
            } catch (RenderBudgetExceeded&) {
                rb.st.clear();
                rb.out.assign(1, "x");
            }
            if (rb.out.empty() && !rb.pendingActive && rb.st.size() == 1) {
                std::string rhs = rvText(rb.st.back(), *al);
                RVal lhs = pop();
                std::string lh = rvText(lhs, *al);
                if (rhs.find("??") == std::string::npos && lh.find("??") == std::string::npos
                        && rhs != "\x01" && lh != "\x01") {
                    std::string j = (op == "POP_JUMP_IF_TRUE") ? " or " : " and ";
                    push(RVal::of("VAL", "(" + lh + j + rhs + ")"));
                    return ti;
                }
                push(lhs);
            }
        }
    }
    if (op == "POP_JUMP_IF_NONE" || op == "POP_JUMP_IF_NOT_NONE") ti = -1;
    if (ti != -1 && ti > i + 1 && !st.empty() && xd <= 2) {
        int pj = 0;
        for (int q = i + 1; q < ti; q++) {
            if (!sk[(size_t)q] && startsWith(in[(size_t)q].op, "POP_JUMP_IF")) {
                pj++;
                if (pj > 2) break;
            }
        }
        if (pj > 2) ti = -1;
    }
    if (ti != -1 && ti > i + 1 && !st.empty()) {
        std::string cond = rvText(pop(), *al);
        StackSim rThen = StackSim::bare(in, sk, *al, comp, xd + 1);
        rThen.st = st;
        rThen.last = last;
        rThen.hasLast = hasLast;
        try {
            rThen.run(i + 1, ti);
        } catch (RenderBudgetExceeded&) {
            rThen.st.clear();
            rThen.out.assign(1, "x");
        }
        bool thenTopOk = !rThen.st.empty();
        bool noPush = rThen.out.empty() && !rThen.pendingActive && rThen.st.size() == st.size();
        bool onePush = rThen.out.empty() && !rThen.pendingActive && thenTopOk && rThen.st.size() == st.size() + 1
                && rvText(rThen.st.back(), *al).find("??") == std::string::npos;
        if (noPush || onePush) {
            std::string thenVal = (onePush && !rThen.st.empty()) ? rvText(rThen.st.back(), *al)
                : (!st.empty() ? rvText(st.back(), *al) : "??");
            int m3 = -1;
            for (int q3 = i + 1; q3 < ti; q3++) {
                if (in[(size_t)q3].op == "JUMP_FORWARD" && !sk[(size_t)q3]) {
                    int et3 = T(in[(size_t)q3].target);
                    if (et3 != -1 && et3 > ti) m3 = et3;
                }
            }
            if (m3 != -1) {
                StackSim rElse = StackSim::bare(in, sk, *al, comp, xd + 1);
                rElse.st = st;
                rElse.last = last;
                rElse.hasLast = hasLast;
                try {
                    rElse.run(ti, m3);
                } catch (RenderBudgetExceeded&) {
                    rElse.st.clear();
                    rElse.out.assign(1, "x");
                }
                std::string elseVal = rElse.st.empty() ? "??" : rvText(rElse.st.back(), *al);
                if (elseVal.find("??") == std::string::npos && thenVal.find("??") == std::string::npos
                        && cond.find("??") == std::string::npos && rElse.out.empty() && !rElse.pendingActive
                        && rElse.st.size() == st.size() + 1) {
                    RVal merged = RVal::of("VAL", "(" + thenVal + " if " + cond + " else " + elseVal + ")");
                    if (noPush && !st.empty()) st.back() = merged;
                    else push(merged);
                    return m3;
                }
            }
            int j2 = ti;
            int mergeJ = -1, mergeEnd = -1;
            while (j2 < end) {
                const Ins& q2 = in[(size_t)j2];
                if (q2.op == "JUMP_FORWARD" && !sk[(size_t)j2]) {
                    int et2 = T(q2.target);
                    if (et2 != -1 && et2 > j2) {
                        mergeJ = j2;
                        mergeEnd = et2;
                    }
                    break;
                }
                if (q2.op == "EXTENDED_ARG" || q2.op == "NOT_TAKEN" || q2.op == "NOP" || q2.op == "TO_BOOL") {
                    j2++;
                    continue;
                }
                break;
            }
            if (mergeJ != -1) {
                StackSim rElse = StackSim::bare(in, sk, *al, comp, xd + 1);
                rElse.st = st;
                rElse.last = last;
                rElse.hasLast = hasLast;
                try {
                    rElse.run(ti, mergeJ);
                } catch (RenderBudgetExceeded&) {
                    rElse.st.clear();
                    rElse.out.assign(1, "x");
                }
                std::string elseVal = rElse.st.empty() ? "??" : rvText(rElse.st.back(), *al);
                if (elseVal.find("??") == std::string::npos && thenVal.find("??") == std::string::npos && cond.find("??") == std::string::npos) {
                    RVal merged = RVal::of("VAL", "(" + thenVal + " if " + cond + " else " + elseVal + ")");
                    if (noPush && !st.empty()) st.back() = merged;
                    else push(merged);
                    return mergeEnd;
                }
            } else if (true) {
                int se = fwdStmtEnd(in, sk, ti, end, T);
                if (se == -1) se = (ti < end) ? -1 : -1;
                if (se > ti) {
                    StackSim rE = StackSim::bare(in, sk, *al, comp, xd + 1);
                    rE.st = st;
                    rE.last = last;
                    rE.hasLast = hasLast;
                    try {
                        rE.run(ti, se);
                    } catch (RenderBudgetExceeded&) {
                        rE.st.clear();
                        rE.out.assign(1, "x");
                    }
                    std::string elseVal = rE.st.empty() ? "??" : rvText(rE.st.back(), *al);
                    if (elseVal.find("??") == std::string::npos && thenVal.find("??") == std::string::npos
                            && cond.find("??") == std::string::npos && rE.out.empty() && !rE.pendingActive
                            && rE.st.size() == st.size() + 1) {
                        RVal merged = RVal::of("VAL", "(" + thenVal + " if " + cond + " else " + elseVal + ")");
                        if (noPush && !st.empty()) st.back() = merged;
                        else push(merged);
                        return se;
                    }
                }
            } else if (!comp && ti < end) {
                StackSim rElse = StackSim::bare(in, sk, *al, comp, xd + 1);
                rElse.st = st;
                rElse.last = last;
                rElse.hasLast = hasLast;
                try {
                    rElse.run(ti, end);
                } catch (RenderBudgetExceeded&) {
                    rElse.st.clear();
                    rElse.out.assign(1, "x");
                }
                std::string elseVal = rElse.st.empty() ? "??" : rvText(rElse.st.back(), *al);
                if (elseVal.find("??") == std::string::npos && thenVal.find("??") == std::string::npos
                        && cond.find("??") == std::string::npos && rElse.st.size() == st.size() + 1) {
                    RVal merged = RVal::of("VAL", "(" + thenVal + " if " + cond + " else " + elseVal + ")");
                    if (noPush && !st.empty()) st.back() = merged;
                    else push(merged);
                    return end;
                }
            }
        }
    }
    if (!st.empty()) pop();
    return i + 1;
}

}
