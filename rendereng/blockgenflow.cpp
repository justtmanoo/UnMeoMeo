#include "blockgen.hpp"
#include "../evalmini/lambdadecode.hpp"

#include <cstdlib>
namespace unmeo {
static const char* const kPureExpr[] = {
    "EXTENDED_ARG", "NOT_TAKEN", "NOP", "TO_BOOL", "MAKE_FUNCTION", "PUSH_NULL", "CALL", "LOAD_CONST",
    "LOAD_NAME", "LOAD_GLOBAL", "LOAD_FAST", "LOAD_FAST_BORROW", "LOAD_FAST_CHECK", "LOAD_FAST_LOAD_FAST",
    "LOAD_ATTR", "BINARY_OP", "COMPARE_OP", "BUILD_LIST", "BUILD_TUPLE", "BUILD_STRING", "BINARY_SUBSCR",
    "CONTAINS_OP", "IS_OP", "UNARY_NEGATIVE", "UNARY_NOT", "UNARY_INVERT", "COPY", "SWAP", "LIST_APPEND",
};
static const int kPureExprCnt = 28;

static bool pureExprOk(const Ins& o) {
    return opInList(o.op, kPureExpr, kPureExprCnt) && (o.op != "LOAD_CONST" || !o.constval.isCode() || o.constval.code->name == "<lambda>");
}

bool BlockGen::ternaryStmt(int i, int te, int end, int& s3, int& e3) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    int k = i + 1;
    int jf = -1;
    while (k < te) {
        const Ins& o = in[(size_t)k];
        if (sk[(size_t)k] || o.op == "EXTENDED_ARG" || o.op == "NOT_TAKEN" || o.op == "NOP") {
            k++;
            continue;
        }
        if (o.op == "JUMP_FORWARD") {
            jf = k;
            break;
        }
        if (pureExprOk(o)) {
            k++;
            continue;
        }
        return false;
    }
    if (jf == -1) return false;
    int m = T(in[(size_t)jf].target);
    if (m == -1 || m <= te) return false;
    StackSim r1 = StackSim::bare(in, sk, *al, false, 0);
    r1.run(i + 1, jf);
    if (!r1.out.empty() || r1.pendingActive || r1.st.size() != 1 || rvText(r1.st.back(), *al).find("??") != std::string::npos) return false;
    StackSim r2 = StackSim::bare(in, sk, *al, false, 0);
    r2.run(te, m);
    if (!r2.out.empty() || r2.pendingActive || r2.st.size() != 1 || rvText(r2.st.back(), *al).find("??") != std::string::npos) return false;
    int k2 = m;
    int callI = -1;
    int seen = 0;
    while (k2 < end && seen < 8) {
        const Ins& o = in[(size_t)k2];
        if (sk[(size_t)k2] || o.op == "EXTENDED_ARG" || o.op == "NOT_TAKEN" || o.op == "NOP") {
            k2++;
            continue;
        }
        if (o.op == "CALL" || startsWith(o.op, "STORE_") || o.op == "POP_TOP") {
            callI = k2;
            break;
        }
        if (pureExprOk(o)) {
            k2++;
            seen++;
            continue;
        }
        return false;
    }
    if (callI == -1) return false;
    int e3l = callI + 1;
    while (e3l < end) {
        const Ins& o = in[(size_t)e3l];
        if (sk[(size_t)e3l] || o.op == "EXTENDED_ARG" || o.op == "NOT_TAKEN" || o.op == "NOP") {
            e3l++;
            continue;
        }
        if (o.op == "POP_TOP" || startsWith(o.op, "STORE_")) e3l++;
        break;
    }
    int s3l = i;
    int cs = condStart(in, sk, i);
    if (cs != -1 && cs < i) s3l = cs;
    while (s3l > 0) {
        const Ins& o = in[(size_t)s3l - 1];
        if (sk[(size_t)s3l - 1] || o.op == "EXTENDED_ARG" || o.op == "NOT_TAKEN" || o.op == "NOP" || o.op == "TO_BOOL") {
            s3l--;
            continue;
        }
        if (opInList(o.op, kPureExpr, kPureExprCnt) && (o.op != "LOAD_CONST" || !o.constval.isCode())) {
            s3l--;
            continue;
        }
        break;
    }
    s3 = s3l;
    e3 = e3l;
    return true;
}

bool BlockGen::elseRegionExits(int te, int e2) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    long long lo = ct(in[(size_t)te].off);
    long long hi = ct(in[(size_t)e2].off);
    for (int k = te; k < e2; k++) {
        if (sk[(size_t)k]) continue;
        const Ins& o = in[(size_t)k];
        if (o.op == "JUMP_BACKWARD" || o.op == "JUMP_FORWARD" || o.op == "JUMP_ABSOLUTE") {
            long long tv = ct(o.target);
            if (tv < lo || tv > hi) return true;
        }
    }
    return false;
}

std::string BlockGen::tryMergeChain(int i, int te) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    if (te <= i + 3) return "";
    int cmpI = -1;
    int k = i + 1;
    std::vector<std::pair<int, std::string>> loadsCmps;
    while (k < te) {
        const Ins& o = in[(size_t)k];
        if (sk[(size_t)k] || o.op == "EXTENDED_ARG" || o.op == "NOT_TAKEN" || o.op == "NOP") {
            k++;
            continue;
        }
        if (o.op == "LOAD_NAME" || o.op == "LOAD_GLOBAL" || o.op == "LOAD_FAST" || o.op == "LOAD_FAST_BORROW"
                || o.op == "LOAD_FAST_CHECK" || o.op == "LOAD_SMALL_INT" || (o.op == "LOAD_CONST" && !o.constval.isCode())) {
            k++;
            continue;
        }
        if (o.op == "COMPARE_OP") {
            loadsCmps.push_back({k, o.argrepr});
            k++;
            continue;
        }
        if (o.op == "SWAP" || o.op == "COPY") {
            k++;
            continue;
        }
        if (startsWith(o.op, "POP_JUMP_IF")) {
            if (cmpI == -1 && !loadsCmps.empty()) {
                cmpI = loadsCmps.back().first;
                k++;
                continue;
            }
            return "";
        }
        if (o.op == "JUMP_FORWARD" || o.op == "JUMP_BACKWARD" || o.op == "POP_TOP") {
            k++;
            continue;
        }
        return "";
    }
    if (cmpI == -1) return "";
    int c1 = -1;
    std::string op1;
    for (int k2 = i - 1; k2 >= std::max(0, i - 12); k2--) {
        if (sk[(size_t)k2]) continue;
        if (in[(size_t)k2].op == "COMPARE_OP") {
            c1 = k2;
            op1 = in[(size_t)k2].argrepr;
            break;
        }
        if (in[(size_t)k2].op != "EXTENDED_ARG" && in[(size_t)k2].op != "NOT_TAKEN" && in[(size_t)k2].op != "NOP") break;
    }
    if (c1 == -1) return "";
    std::string cond1 = backExpr(in, sk, i, *al);
    std::string txt = strStrip(cond1);
    if (txt.size() >= 2 && txt.front() == '(' && txt.back() == ')') txt = txt.substr(1, txt.size() - 2);
    std::string sep = " " + op1 + " ";
    size_t sp = txt.find(sep);
    if (sp == std::string::npos) return "";
    std::string a = strStrip(txt.substr(0, sp)), b = strStrip(txt.substr(sp + sep.size()));
    if (b.find(sep) != std::string::npos) return "";
    std::string cTxt = backExpr(in, sk, cmpI, *al);
    std::string op2 = in[(size_t)cmpI].argrepr;
    if (cTxt.find("??") != std::string::npos || a.find("??") != std::string::npos
            || b.find("??") != std::string::npos) return "";
    return "(" + a + " " + op1 + " " + b + " " + op2 + " " + cTxt + ")";
}

int BlockGen::mergePj2(int i, int te) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    int k = i + 1;
    int second = -1;
    while (k < te) {
        const Ins& o = in[(size_t)k];
        if (sk[(size_t)k] || o.op == "EXTENDED_ARG" || o.op == "NOT_TAKEN" || o.op == "NOP") {
            k++;
            continue;
        }
        if (startsWith(o.op, "POP_JUMP_IF")) second = k;
        k++;
    }
    return second;
}


static RVal realOf(const std::vector<RVal>& st, const AliasState& al) {
    (void)al;
    for (size_t k = st.size(); k-- > 0; ) if (!isNullText(st[k])) return st[k];
    return st.empty() ? RVal::plain("??") : st.back();
}

bool BlockGen::renderIfWhile(int i, int end, std::vector<std::string>& out, int ind, int& next) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    const Ins& o = in[(size_t)i];
    if (!startsWith(o.op, "POP_JUMP_IF")) return false;
    {
        int cs0 = condStart(in, sk, i);
        if (cs0 > 0 && cs0 <= i) {
            int pk = cs0 - 1;
            while (pk >= 0 && (sk[(size_t)pk] || in[(size_t)pk].op == "EXTENDED_ARG"
                               || in[(size_t)pk].op == "NOT_TAKEN" || in[(size_t)pk].op == "NOP")) pk--;
            if (pk >= 0) {
                const std::string& po = in[(size_t)pk].op;
                static const char* const term2[] = {
                    "POP_TOP", "RETURN_VALUE", "RETURN_CONST", "RERAISE", "JUMP_FORWARD",
                    "JUMP_BACKWARD", "JUMP_BACKWARD_NO_INTERRUPT", "PUSH_EXC_INFO", "FOR_ITER",
                    "YIELD_VALUE", "RAISE_VARARGS", "POP_EXCEPT", "CHECK_EXC_MATCH", "NOP", "RESUME",
                    "LIST_APPEND", "SET_ADD", "MAP_ADD", "LIST_EXTEND", "END_FOR", "POP_ITER",
                };
                bool isTerm = false;
                for (const char* q : term2) if (po == q) isTerm = true;
                if (startsWith(po, "STORE_") || startsWith(po, "DELETE_")) isTerm = true;
                if (!isTerm)
                    for (int q2 = cs0; q2 < i; q2++)
                        if (in[(size_t)q2].nameval == "__name__") { isTerm = true; break; }
                if (!isTerm) return false;
            }
        }
    }
    if ((o.op == "POP_JUMP_IF_TRUE" || o.op == "POP_JUMP_IF_FALSE") && i > 0
            && in[(size_t)i - 1].op == "COPY" && in[(size_t)i - 1].arg == 1) {
        int te4 = T(o.target);
        int cs4 = backExprStart(in, sk, i, 400);
        int lim4 = (int)in.size();
        int pt4 = -1;
        for (int q4 = i + 1; q4 < te4 && q4 < lim4; q4++) {
            const std::string& qop = in[(size_t)q4].op;
            if (qop == "EXTENDED_ARG" || qop == "NOT_TAKEN" || qop == "NOP") continue;
            if (qop == "POP_TOP") pt4 = q4;
            break;
        }
        if (te4 > i + 1 && cs4 != -1 && cs4 < i && pt4 != -1) {
            std::vector<char> clean(in.size(), 0);
            StackSim l4 = StackSim::bare(in, clean, *al, false, 0);
            if (hasCarry) {
                l4.st = neCarry;
                hasCarry = false;
            }
            bool okL = false;
            try {
                l4.run(cs4, i - 1);
                okL = l4.out.empty() && !l4.pendingActive && !l4.st.empty();
            } catch (RenderBudgetExceeded&) {
                okL = false;
            }
            if (okL) {
                size_t real = 0;
                for (auto& v : l4.st) if (!isNullText(v)) real++;
                if (real != 1) okL = false;
            }
            StackSim r4 = StackSim::bare(in, clean, *al, false, 0);
            bool okR = false;
            try {
                r4.run(pt4 + 1, te4);
                okR = r4.out.empty() && !r4.pendingActive && r4.st.size() == 1;
            } catch (RenderBudgetExceeded&) {
                okR = false;
            }
            if (okL && okR) {
                std::string lh = rvText(realOf(l4.st, *al), *al);
                std::string rh = rvText(realOf(r4.st, *al), *al);
                if (lh.find("??") == std::string::npos && rh.find("??") == std::string::npos
                        && lh != "\x01" && rh != "\x01") {
                    std::string jw = (o.op == "POP_JUMP_IF_TRUE") ? " or " : " and ";
                    std::vector<RVal> merged;
                    merged.push_back(RVal::of("VAL", "(" + lh + jw + rh + ")"));
                    neCarry = merged;
                    hasCarry = true;
                    next = te4;
                    return true;
                }
            }
            if (!hasCarry && !l4.st.empty() && !l4.out.empty()) {
                hasCarry = true;
                neCarry = l4.st;
            }
        }
    }
    {
        int tec = T(o.target);
        if (tec != -1 && tec > i + 1) {
            int jf = -1;
            for (int q = i + 1; q < tec; q++) {
                if (sk[(size_t)q]) continue;
                if (in[(size_t)q].op == "JUMP_FORWARD") { jf = q; break; }
                if (!pureExprOk(in[(size_t)q])) { jf = -2; break; }
            }
            if (jf > i) {
                int mj = T(in[(size_t)jf].target);
                int ret = -1;
                if (mj > tec) {
                    int q = mj;
                    while (q < end) {
                        const Ins& cq = in[(size_t)q];
                        const std::string& co2 = cq.op;
                        if (co2 == "RETURN_VALUE") { ret = q; break; }
                        if (co2 == "EXTENDED_ARG" || co2 == "NOT_TAKEN" || co2 == "NOP" || co2 == "SWAP"
                                || co2 == "COPY" || co2 == "POP_EXCEPT" || co2 == "POP_TOP"
                                || co2 == "PUSH_NULL" || co2 == "MAKE_FUNCTION" || co2 == "CALL"
                                || co2 == "LOAD_CONST" || startsWith(co2, "STORE_") || startsWith(co2, "DELETE_")) {
                            q++;
                            continue;
                        }
                        if ((co2 == "LOAD_GLOBAL" || co2 == "LOAD_NAME")
                                && (renName(cq.nameval, *al) == "str" || isCjkText(cq.nameval))) {
                            q++;
                            continue;
                        }
                        break;
                    }
                }
                if (ret != -1) {
                    StackSim t1 = StackSim::bare(in, sk, *al, false, 0);
                    StackSim t2 = StackSim::bare(in, sk, *al, false, 0);
                    bool ok1 = false, ok2 = false;
                    try {
                        t1.run(i + 1, jf);
                        ok1 = t1.out.empty() && !t1.pendingActive && t1.st.size() == 1;
                        t2.run(tec, mj);
                        ok2 = t2.out.empty() && !t2.pendingActive && t2.st.size() == 1;
                    } catch (RenderBudgetExceeded&) {
                        ok1 = ok2 = false;
                    }
                    std::string cnd = backExpr(in, sk, i, *al);
                    if (ok1 && ok2 && !cnd.empty() && cnd.find("??") == std::string::npos) {
                        std::string av = rvText(t1.st.back(), *al);
                        std::string bv = rvText(t2.st.back(), *al);
                        if (av.find("??") == std::string::npos && bv.find("??") == std::string::npos) {
                            out.push_back(padIndent(ind) + "return " + av + " if " + cnd + " else " + bv);
                            for (int q = i; q <= ret; q++) sk[(size_t)q] = 1;
                            next = ret + 1;
                            return true;
                        }
                    }
                }
            }
        }
    }
    int te3 = T(o.target);
    if (te3 != -1 && te3 > i + 1) {
        int s3, e3;
        if (ternaryStmt(i, te3, end, s3, e3)) {
            StackSim r3 = StackSim(nullptr, in, sk, *al, ind, false, 0);
            r3.run(s3, e3);
            for (auto& l : r3.out) out.push_back(l);
            next = e3;
            return true;
        }
    }
    if (o.op == "POP_JUMP_IF_FALSE") {
        int ti = T(o.target);
        if (ti > i + 1 && ti < end && in[(size_t)ti].op == "POP_TOP") {
            int pj2 = -1;
            for (int q = i + 1; q < ti; q++) {
                if (sk[(size_t)q]) continue;
                if (in[(size_t)q].op == "POP_JUMP_IF_TRUE") { pj2 = q; break; }
                if (in[(size_t)q].op == "POP_JUMP_IF_FALSE" || in[(size_t)q].op == "FOR_ITER") break;
            }
            int after = T(in[(size_t)pj2].target);
            if (pj2 != -1 && after > ti && !loops.empty() && after < end
                    && (in[(size_t)after].op == "JUMP_BACKWARD" || in[(size_t)after].op == "JUMP_BACKWARD_NO_INTERRUPT")
                    && ct(in[(size_t)after].target) > o.off) {
                StackSim pre = StackSim::bare(in, sk, *al, false, 6);
                bool okC = true;
                try {
                    pre.run(i, i);
                } catch (RenderBudgetExceeded&) {
                    okC = false;
                }
                (void)okC;
                StackSim lhsSim = StackSim::bare(in, sk, *al, false, 6);
                int cs = condStart(in, sk, i);
                std::string lhs = cs != -1 ? backExpr(in, sk, i, *al) : "";
                (void)lhsSim;
                StackSim rhsSim = StackSim::bare(in, sk, *al, false, 6);
                std::vector<RVal> tmp;
                tmp.push_back(RVal::plain("\x02"));
                rhsSim.st = tmp;
                bool okR = true;
                try {
                    rhsSim.run(i + 1, pj2);
                } catch (RenderBudgetExceeded&) {
                    okR = false;
                }
                if (okR && rhsSim.out.empty() && !rhsSim.pendingActive && rhsSim.st.size() == 2) {
                    std::string rr = rvText(rhsSim.st.back(), *al);
                    if (rr.find("??") == std::string::npos && !lhs.empty() && lhs.find("??") == std::string::npos) {
                        out.push_back(padIndent(ind) + "if not (" + lhs + " and " + rr + "):");
                        out.push_back(padIndent(ind + 1) + "continue");
                        next = after;
                        return true;
                    }
                }
            }
        }
    }
    std::string cond = backExpr(in, sk, i, *al);
    if (o.op == "POP_JUMP_IF_FALSE") {
        std::vector<int> jumps;
        jumps.push_back(i);
        int k = i + 1;
        while (k < end) {
            const std::string& qo = in[(size_t)k].op;
            if (sk[(size_t)k] || qo == "EXTENDED_ARG" || qo == "NOT_TAKEN" || qo == "NOP"
                    || qo == "SWAP" || qo == "COPY" || qo == "COMPARE_OP" || startsWith(qo, "LOAD_")) {
                k++;
                continue;
            }
            if (qo == "POP_JUMP_IF_FALSE" && in[(size_t)k].target == o.target) {
                jumps.push_back(k);
                k++;
                continue;
            }
            break;
        }
        if (jumps.size() >= 2 && k < end && startsWith(in[(size_t)k].op, "POP_JUMP_IF")) {
            std::vector<int> cmps;
            bool cmpsOk = true;
            std::vector<int> all = jumps;
            if (in[(size_t)k].target != o.target) all.push_back(k);
            for (int j : all) {
                int q = j - 1;
                while (q > 0 && (sk[(size_t)q] || in[(size_t)q].op == "EXTENDED_ARG" || in[(size_t)q].op == "NOT_TAKEN"
                        || in[(size_t)q].op == "NOP" || in[(size_t)q].op == "SWAP" || in[(size_t)q].op == "COPY")) q--;
                if (q <= 0 || in[(size_t)q].op != "COMPARE_OP") { cmpsOk = false; break; }
                cmps.push_back(q);
            }
            if (cmpsOk) {
                auto operand = [&](int at) {
                    int q = at;
                    while (q > 0 && (sk[(size_t)q] || in[(size_t)q].op == "EXTENDED_ARG" || in[(size_t)q].op == "NOT_TAKEN"
                            || in[(size_t)q].op == "NOP" || in[(size_t)q].op == "SWAP" || in[(size_t)q].op == "COPY")) q--;
                    if (q < 0) return std::string();
                    return strStrip(backExpr(in, sk, q, *al));
                };
                std::string right;
                std::string merged;
                for (size_t n = 0; n < cmps.size(); n++) {
                    std::string cur = operand(cmps[n]);
                    if (cur.empty() || cur.find("??") != std::string::npos) { merged = "??"; break; }
                    std::string opn = in[(size_t)cmps[n]].argrepr;
                    if (n == 0) {
                        int r2 = cmps[0] - 1;
                        while (r2 > 0 && (sk[(size_t)r2] || in[(size_t)r2].op == "EXTENDED_ARG"
                                || in[(size_t)r2].op == "NOT_TAKEN" || in[(size_t)r2].op == "NOP"
                                || in[(size_t)r2].op == "SWAP" || in[(size_t)r2].op == "COPY")) r2--;
                        int l2 = r2 - 1;
                        while (l2 > 0 && (sk[(size_t)l2] || in[(size_t)l2].op == "EXTENDED_ARG"
                                || in[(size_t)l2].op == "NOT_TAKEN" || in[(size_t)l2].op == "NOP"
                                || in[(size_t)l2].op == "SWAP" || in[(size_t)l2].op == "COPY")) l2--;
                        std::string lhs = l2 > 0 ? strStrip(backExpr(in, sk, l2, *al)) : std::string();
                        if (lhs.empty() || lhs.find("??") != std::string::npos) { merged = "??"; break; }
                        merged = lhs + " " + opn + " " + cur;
                        right = cur;
                        continue;
                    }
                    merged += " " + opn + " " + cur;
                    right = cur;
                }
                (void)right;
                if (!merged.empty() && merged.find("??") == std::string::npos) {
                    int alt = T(in[(size_t)k].target);
                    int bs = k + 1;
                    while (bs < alt && (in[(size_t)bs].op == "EXTENDED_ARG" || in[(size_t)bs].op == "NOT_TAKEN"
                            || in[(size_t)bs].op == "NOP")) bs++;
                    int gf = bs;
                    while (gf < alt && (in[(size_t)gf].op == "EXTENDED_ARG" || in[(size_t)gf].op == "NOT_TAKEN"
                            || in[(size_t)gf].op == "NOP")) gf++;
                    if (gf < alt && in[(size_t)gf].op == "JUMP_FORWARD") {
                        int jt = T(in[(size_t)gf].target);
                        if (jt > gf && jt < alt) bs = jt;
                    }
                    out.push_back(padIndent(ind) + "if " + merged + ":");
                    size_t mark = out.size();
                    block(bs, alt, out, ind + 1);
                    if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
                    next = alt;
                    return true;
                }
            }
        }
    }
    long long t = o.target;
    int te = T(t);
    int jb = te != -1 ? te - 1 : -1;
    while (jb > i && (in[(size_t)jb].op == "EXTENDED_ARG" || in[(size_t)jb].op == "NOT_TAKEN" || in[(size_t)jb].op == "NOP")) jb--;
    int cs = condStart(in, sk, i);
    if (jb > i && (in[(size_t)jb].op == "JUMP_BACKWARD" || in[(size_t)jb].op == "JUMP_BACKWARD_NO_INTERRUPT")
            && te != -1) {
        int bodyStart = i + 1;
        while (bodyStart < jb && (in[(size_t)bodyStart].op == "NOT_TAKEN" || in[(size_t)bodyStart].op == "NOP"
                || in[(size_t)bodyStart].op == "EXTENDED_ARG")) bodyStart++;
        int tgt = T(in[(size_t)jb].target);
        bool toBody = tgt != -1 && tgt == bodyStart;
        bool toCond = cs != -1 && in[(size_t)jb].target == in[(size_t)cs].off;
        if (toBody || toCond) {
            int bodyEnd = jb;
            int cj = jb - 1;
            while (cj > i && (in[(size_t)cj].op == "EXTENDED_ARG" || in[(size_t)cj].op == "NOT_TAKEN"
                    || in[(size_t)cj].op == "NOP")) cj--;
            if (startsWith(in[(size_t)cj].op, "POP_JUMP_IF") && in[(size_t)cj].target == t) {
                int cs2 = condStart(in, sk, cj);
                if (cs2 > bodyStart && cs2 <= cj) bodyEnd = cs2;
            }
            if (bodyEnd > bodyStart) {
                out.push_back(padIndent(ind) + "while " + cond + ":");
                loops.push_back({in[(size_t)cs].off, t});
                size_t mark = out.size();
                block(bodyStart, bodyEnd, out, ind + 1);
                if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
                loops.pop_back();
                next = te;
                return true;
            }
        }
    }
    std::string merged = tryMergeChain(i, te);
    if (!merged.empty()) {
        out.push_back(padIndent(ind) + "if (not " + merged + "):");
        int bStart = te, bLim = -1;
        int pj2I0 = mergePj2(i, te);
        if (pj2I0 != -1 && in[(size_t)pj2I0].op == "POP_JUMP_IF_TRUE") {
            bStart = pj2I0 + 1;
            bLim = te;
        }
        size_t mark = out.size();
        if (bLim == -1) {
            int bEnd = jumpOnlyRun(te, end);
            if (bEnd > te) block(te, std::min(bEnd, te + 6), out, ind + 1);
        } else if (bLim > bStart) block(bStart, bLim, out, ind + 1);
        if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
        int pj2I = mergePj2(i, te);
        int kk;
        if (pj2I != -1) {
            int t2 = T(in[(size_t)pj2I].target);
            kk = std::max(jumpOnlyRun(te, end), t2 != -1 ? t2 : te);
        } else kk = jumpOnlyRun(te, end);
        next = jumpOnlyRun(kk, end);
        return true;
    }
    std::string kw = "if";
    if (o.op == "POP_JUMP_IF_TRUE") cond = "(not " + cond + ")";
    int wlim = te != -1 ? te : end;
    int wjb = -1;
    int wcs = condStart(in, sk, i);
    if (wcs != -1 && wcs <= i) {
        for (int wk = i + 1; wk < wlim; wk++) {
            const Ins& wo = in[(size_t)wk];
            if (wo.op == "JUMP_BACKWARD" && !sk[(size_t)wk] && T(wo.target) == wcs) { wjb = wk; break; }
        }
    }
    if (wjb != -1) {
        int cj = wjb - 1;
        while (cj > i && (in[(size_t)cj].op == "EXTENDED_ARG" || in[(size_t)cj].op == "NOT_TAKEN"
                          || in[(size_t)cj].op == "NOP")) cj--;
        int bodyEnd = wjb;
        long long headOff = ct(in[(size_t)wjb].target);
        int hs = cj;
        if (hs > i + 1 && startsWith(in[(size_t)hs].op, "POP_JUMP_IF")) {
            int cs2 = condStart(in, sk, hs);
            if (cs2 > i + 1 && cs2 <= hs) bodyEnd = cs2;
        }
        out.push_back(padIndent(ind) + "while " + cond + ":");
        loops.push_back({headOff, o.target});
        size_t mark = out.size();
        block(i + 1, bodyEnd, out, ind + 1);
        if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
        loops.pop_back();
        next = te != -1 ? te : wjb + 1;
        return true;
    }
    out.push_back(padIndent(ind) + kw + " " + cond + ":");
    int nxt = i + 1;
    while (nxt < end && (in[(size_t)nxt].op == "NOT_TAKEN" || in[(size_t)nxt].op == "NOP" || in[(size_t)nxt].op == "EXTENDED_ARG")) nxt++;
    size_t mark = out.size();
    if (te == -1) {
        block(nxt, end, out, ind + 1);
        if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
        next = end;
        return true;
    }
    block(nxt, te, out, ind + 1);
    if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
    int ee = -1;
    if (te < end && in[(size_t)te].op == "JUMP_FORWARD") {
        ee = T(in[(size_t)te].target);
        if (ee != -1 && te + 1 < ee) {
            std::vector<std::string> sub;
            block(te + 1, ee, sub, ind + 1);
            for (auto& l : elifFold(sub, ind)) out.push_back(l);
            next = ee;
            return true;
        }
        ee = -1;
    }
    if (ee == -1 && te < end) {
        int tt = te - 1;
        while (tt > nxt && (in[(size_t)tt].op == "EXTENDED_ARG" || in[(size_t)tt].op == "NOT_TAKEN" || in[(size_t)tt].op == "NOP")) tt--;
        if (tt >= nxt && in[(size_t)tt].op == "JUMP_FORWARD") {
            int e2 = T(in[(size_t)tt].target);
            if (e2 != -1 && te < e2 && !elseRegionExits(te, e2)) {
                std::vector<std::string> sub;
                block(te, e2, sub, ind + 1);
                for (auto& l : elifFold(sub, ind)) out.push_back(l);
                next = e2;
                return true;
            }
        }
    }
    next = te;
    return true;
}

}
