#include "blockgen.hpp"
#include <cstdlib>
#include <functional>
#include "../evalmini/lambdadecode.hpp"

namespace unmeo {
bool BlockGen::lambdaHeadsJump(int j, int end) {
    const std::vector<Ins>& in = *ins;
    static const char* const kMid[] = {"MAKE_FUNCTION", "PUSH_NULL", "CALL", "EXTENDED_ARG", "NOT_TAKEN", "NOP", "TO_BOOL", "COPY", "LOAD_CONST"};
    for (int q = j + 1; q < end; q++) {
        const std::string& op = in[(size_t)q].op;
        bool mid = false;
        for (const char* m : kMid) if (op == m) mid = true;
        if (startsWith(op, "POP_JUMP_IF") || op == "IS_OP") return true;
        if (mid) continue;
        return false;
    }
    return false;
}

int BlockGen::linearSegment(int i, int end, std::vector<std::string>& out, int ind) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    StackSim r(this, in, sk, *al, ind, true, 0);
    if (hasCarry) {
        r.st = neCarry;
        hasCarry = false;
    }
    int j = i;
    while (j < end) {
        if (sk[(size_t)j]) {
            j++;
            continue;
        }
        const Ins& o2 = in[(size_t)j];
        if (o2.op == "POP_JUMP_IF_FALSE") {
            int ti = T(o2.target);
            if (ti > j + 1 && ti <= end && ti < (int)in.size() && in[(size_t)ti].op == "POP_TOP") {
                int pj2 = -1, cont = -1, fwd = -1;
                for (int q = j + 1; q < ti; q++) {
                    if (sk[(size_t)q]) continue;
                    if (in[(size_t)q].op == "POP_JUMP_IF_TRUE" && pj2 == -1) { pj2 = q; continue; }
                    if (pj2 != -1 && in[(size_t)q].op == "JUMP_BACKWARD") { cont = q; break; }
                    if (pj2 != -1 && in[(size_t)q].op == "JUMP_FORWARD" && fwd == -1) { fwd = q; continue; }
                    if (in[(size_t)q].op == "POP_JUMP_IF_FALSE" || in[(size_t)q].op == "FOR_ITER") break;
                }
                if (cont == -1 && fwd != -1) {
                    int t2 = T(in[(size_t)fwd].target);
                    if (t2 != -1 && t2 < (int)in.size() && in[(size_t)t2].op == "JUMP_BACKWARD") cont = t2;
                }
                if (pj2 != -1 && cont != -1) {
                    int bodyAt = T(in[(size_t)pj2].target);
                    if (bodyAt != -1 && bodyAt < (int)in.size() && in[(size_t)bodyAt].op == "JUMP_FORWARD")
                        bodyAt = T(in[(size_t)bodyAt].target);
                    bool okB = bodyAt != -1 && bodyAt > ti;
                    int s0 = j > i ? i : backExprStart(in, sk, j, 4096);
                    if (okB && s0 != -1) {
                        StackSim first(this, in, sk, *al, ind, true, 0);
                        if (hasCarry) first.st = neCarry;
                        bool ok1 = true;
                        try {
                            first.run(s0, j);
                        } catch (RenderBudgetExceeded&) {
                            ok1 = false;
                        }
                        if (ok1 && first.out.empty() && !first.pendingActive && first.st.size() >= 2
                                && first.st.back().isKind("CMP") && first.st.back().extra.size() >= 3) {
                            RVal c1 = first.st.back();
                            first.st.pop_back();
                            StackSim second(this, in, sk, *al, ind, true, 0);
                            second.st = first.st;
                            bool ok2 = true;
                            try {
                                second.run(j + 1, pj2);
                            } catch (RenderBudgetExceeded&) {
                                ok2 = false;
                            }
                            if (ok2 && second.out.empty() && !second.pendingActive && !second.st.empty()
                                    && second.st.back().isKind("CMP") && second.st.back().extra.size() >= 3
                                    && second.st.back().extra[0] == c1.extra[2]) {
                                std::string whole = c1.extra[0] + " " + c1.extra[1] + " " + c1.extra[2]
                                        + " " + second.st.back().extra[1] + " " + second.st.back().extra[2];
                                if (whole.find("??") == std::string::npos) {
                                    out.push_back(padIndent(ind) + "if not (" + whole + "):");
                                    out.push_back(padIndent(ind + 1) + "continue");
                                    hasCarry = false;
                                    return bodyAt;
                                }
                            }
                        }
                    }
                }
            }
        }
        if (j > i && startsWith(o2.op, "POP_JUMP_IF")) {
            int csn = condStart(in, sk, j);
            bool nameGuard = false;
            for (int qn = csn != -1 ? csn : j - 1; qn < j && qn >= 0; qn++)
                if (in[(size_t)qn].nameval == "__name__") nameGuard = true;
            if (nameGuard) break;
            int t2 = T(o2.target);
            if (t2 != -1 && t2 < (int)in.size()) {
                const std::string& to2 = in[(size_t)t2].op;
                if (to2 == "POP_EXCEPT" || to2 == "RERAISE" || to2 == "PUSH_EXC_INFO" || to2 == "END_FOR"
                        || to2 == "POP_ITER" || to2 == "POP_TOP" || startsWith(to2, "RETURN_")) break;
            }
            int depth = 0;
            try {
                StackSim rd = StackSim::bare(in, sk, *al, true, 8);
                rd.st = r.st;
                rd.run(i, j);
                depth = (int)rd.st.size();
            } catch (RenderBudgetExceeded&) {
                depth = 0;
            }
            if (depth < 2) break;
        }
        if (j > i && o2.op == "GET_ITER") {
            int k2 = j + 1;
            while (k2 < end && (in[(size_t)k2].op == "EXTENDED_ARG" || in[(size_t)k2].op == "NOT_TAKEN" || in[(size_t)k2].op == "NOP")) k2++;
            if (k2 < end && in[(size_t)k2].op == "FOR_ITER") break;
        }
        if (j > i && o2.op == "LOAD_CONST" && o2.constval.isCode()) {
            if (o2.constval.code->name != "<lambda>") {
                if (o2.constval.code->name.compare(0, 1, "<") != 0) break;
            } else
            if (lambdaValueOf(o2.constval.code, *al).tag == 1 && lambdaValueOf(o2.constval.code, *al).b && lambdaHeadsJump(j, end)) break;
        }
        if (o2.op == "LOAD_BUILD_CLASS") break;
        if (j > i && o2.op == "RETURN_VALUE") {
            j++;
            break;
        }
        if (o2.op == "LOAD_CONST" && o2.constval.isNone() && j + 1 < end
                && (in[(size_t)j + 1].op == "RETURN_VALUE" || in[(size_t)j + 1].op == "RETURN_CONST")) {
            int k9 = j + 2;
            while (k9 < end && (in[(size_t)k9].op == "EXTENDED_ARG" || in[(size_t)k9].op == "NOT_TAKEN" || in[(size_t)k9].op == "NOP")) k9++;
            if (k9 < end && in[(size_t)k9].op == "PUSH_EXC_INFO" && handlers->count(k9)) {
                bool em = h2try.count(k9) && emittedTries.count(k9);
                if (!em) break;
            }
        }
        if (j > i && o2.op == "PUSH_EXC_INFO") break;
        if (j > i && tryHeads.count(o2.off)) break;
        if (j > i && finTries.count(o2.off)) break;
        bool isHead = false, isExit = false;
        for (auto& lr : loops) if (ct(o2.target) == lr.head) isHead = true;
        for (auto& lr : loops) if (ct(o2.target) == lr.end) isExit = true;
        if (j > i && o2.op == "JUMP_BACKWARD" && !loops.empty() && isHead) break;
        if (j > i && o2.op == "JUMP_FORWARD" && !loops.empty() && (isExit || isLoopExit(o2.target))) break;
        if (j > i && o2.op == "POP_TOP" && !loops.empty()) {
            int q = j + 1;
            while (q < end && (in[(size_t)q].op == "EXTENDED_ARG" || in[(size_t)q].op == "NOT_TAKEN" || in[(size_t)q].op == "NOP")) q++;
            if (q < end && in[(size_t)q].op == "JUMP_FORWARD" && isLoopExit(in[(size_t)q].target)) break;
        }
        j++;
    }
    int wi = withStatement(i, j, end, out, ind);
    if (wi != -1) return wi;
    int stop = r.run(i, j);
    if (j < end && in[(size_t)j].op == "POP_TOP" && j > i && !r.st.empty()) {
        r.run(j, j + 1);
        j++;
    }
    for (auto& l : r.out) out.push_back(l);
    {
        bool retEmitted = false;
        for (auto& l : r.out) {
            std::string t = strStrip(l);
            if (startsWith(t, "return")) retEmitted = true;
        }
        if (retEmitted) {
            bool onlyCleanup = true;
            for (int q = std::max(j, stop); q < end; q++) {
                const Ins& cq = in[(size_t)q];
                std::string op = cq.op;
                if (op == "SWAP" || op == "COPY" || op == "POP_TOP" || op == "POP_EXCEPT" || op == "RERAISE"
                        || op == "EXTENDED_ARG" || op == "NOT_TAKEN" || op == "NOP" || op == "PUSH_EXC_INFO"
                        || startsWith(op, "STORE_") || startsWith(op, "DELETE_") || op == "LOAD_CONST") continue;
                onlyCleanup = false;
                break;
            }
            if (onlyCleanup) return end;
        }
    }
    if (stop > j && !r.st.empty()) {
        neCarry = r.st;
        hasCarry = true;
    }
    return std::max(j, stop);
}

static int withAsTarget(const std::vector<Ins>& in, int from, int lim) {
    int k = from + 1;
    while (k < lim) {
        const Ins& q = in[(size_t)k];
        if (q.op == "EXTENDED_ARG" || q.op == "NOT_TAKEN" || q.op == "NOP") { k++; continue; }
        if (q.op == "STORE_FAST" || q.op == "STORE_NAME" || q.op == "STORE_DEREF") return k;
        return -1;
    }
    return -1;
}

static int withCleanup(const std::vector<Ins>& in, int from, int lim) {
    for (int k = from; k + 1 < lim; k++) {
        if (in[(size_t)k].op != "SWAP") continue;
        int c = k + 1;
        int nones = 0;
        while (c < lim && nones < 3) {
            const Ins& q = in[(size_t)c];
            if (q.op == "EXTENDED_ARG" || q.op == "NOT_TAKEN" || q.op == "NOP") { c++; continue; }
            if (q.op == "LOAD_CONST" && q.constval.isNone()) { nones++; c++; continue; }
            break;
        }
        if (nones < 3) continue;
        if (c < lim && in[(size_t)c].op == "CALL" && in[(size_t)c].arg == 2) return k;
    }
    return -1;
}

int BlockGen::withStatement(int i, int j, int end, std::vector<std::string>& out, int ind) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    {
        int wb = -1;
        for (int k = i; k < j; k++) {
            if (sk[(size_t)k] || in[(size_t)k].op != "BEFORE_WITH") continue;
            wb = k;
            break;
        }
        if (wb != -1) {
            int at = withAsTarget(in, wb, j);
            int bodyFrom = at == -1 ? wb + 1 : at + 1;
            int cln = withCleanup(in, bodyFrom, j);
            if (cln != -1) {
                std::string ctx;
                try {
                    StackSim rr(this, in, sk, *al, ind);
                    rr.run(i, wb);
                    if (!rr.st.empty()) ctx = rvText(rr.st.back(), *al);
                } catch (...) {
                    ctx = "??";
                }
                std::string tgt = at == -1 ? "" : " as " + renName(in[(size_t)at].nameval, *al);
                out.push_back(padIndent(ind) + "with " + ctx + tgt + ":");
                size_t mark = out.size();
                std::vector<std::string> body;
                std::vector<std::string> bstmt;
                block(bodyFrom, cln, bstmt, ind + 1);
                for (auto& l : bstmt) body.push_back(l);
                if (body.empty()) {
                    StackSim rw(this, in, sk, *al, ind + 1);
                    rw.run(bodyFrom, cln);
                    for (auto& l : rw.out) body.push_back(l);
                }
                RVal carry;
                bool hasCarry2 = false;
                {
                    StackSim rr2(this, in, sk, *al, ind + 1);
                    rr2.run(bodyFrom, cln);
                    for (auto& l : rr2.out) body.push_back(l);
                    for (int q = (int)rr2.st.size() - 1; q >= 0; q--) {
                        if (isNullText(rr2.st[(size_t)q])) continue;
                        carry = rr2.st[(size_t)q];
                        hasCarry2 = true;
                        break;
                    }
                }
                int after = cln;
                int c = cln + 1;
                int seen2 = 0;
                while (c < end && seen2 < 8) {
                    const Ins& q = in[(size_t)c];
                    if (q.op == "EXTENDED_ARG" || q.op == "NOT_TAKEN" || q.op == "NOP"
                            || q.op == "LOAD_CONST" || q.op == "SWAP" || q.op == "COPY") { c++; seen2++; continue; }
                    if (q.op == "CALL" && (int)q.arg == 2) { after = c; break; }
                    break;
                }
                while (after + 1 < end && in[(size_t)after + 1].op == "POP_TOP") after++;
                int rv = after + 1;
                int guard = 0;
                while (rv < end && guard < 60) {
                    const Ins& sq = in[(size_t)rv];
                    const std::string& so = sq.op;
                    if (so == "RETURN_VALUE") break;
                    if (so == "EXTENDED_ARG" || so == "NOT_TAKEN" || so == "NOP" || so == "POP_EXCEPT"
                            || so == "SWAP" || so == "COPY" || so == "POP_TOP" || so == "PUSH_NULL"
                            || so == "MAKE_FUNCTION" || so == "CALL" || so == "LOAD_CONST"
                            || startsWith(so, "STORE_") || startsWith(so, "DELETE_")) {
                        rv++;
                        guard++;
                        continue;
                    }
                    if ((so == "LOAD_GLOBAL" || so == "LOAD_NAME") && (renName(sq.nameval, *al) == "str"
                            || isCjkText(sq.nameval))) {
                        rv++;
                        guard++;
                        continue;
                    }
                    break;
                }
                if (rv < end && in[(size_t)rv].op == "RETURN_VALUE" && hasCarry2) {
                    std::string cv = rvText(carry, *al);
                    if (cv != "??" && cv != kNullText) body.push_back(padIndent(ind + 1) + "return " + cv);
                    after = rv;
                }
                for (auto& l : body) out.push_back(l);
                if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
                return after + 1;
            }
        }
    }
    int wpt = -1, wcp = -1;
    int kk = i;
    while (kk < j) {
        if (sk[(size_t)kk] || in[(size_t)kk].op == "EXTENDED_ARG" || in[(size_t)kk].op == "NOT_TAKEN" || in[(size_t)kk].op == "NOP") {
            kk++;
            continue;
        }
        const Ins& o3 = in[(size_t)kk];
        if (o3.op == "COPY" && o3.arg == 1) {
            int k4 = kk + 1;
            int sls = 0;
            int pt = -1;
            while (k4 < j && k4 < kk + 24) {
                const Ins& q3 = in[(size_t)k4];
                if (sk[(size_t)k4] || q3.op == "EXTENDED_ARG" || q3.op == "NOT_TAKEN" || q3.op == "NOP" || q3.op == "SWAP" || q3.op == "COPY") {
                    k4++;
                    continue;
                }
                if (q3.op == "LOAD_SPECIAL") {
                    sls++;
                    k4++;
                    continue;
                }
                if (q3.op == "CALL" && q3.arg == 0 && sls >= 1) {
                    int k5 = k4 + 1;
                    while (k5 < j && (sk[(size_t)k5] || in[(size_t)k5].op == "EXTENDED_ARG" || in[(size_t)k5].op == "NOT_TAKEN" || in[(size_t)k5].op == "NOP")) k5++;
                    if (k5 < j && in[(size_t)k5].op == "POP_TOP") {
                        pt = k5;
                    }
                    break;
                }
                break;
            }
            if (pt != -1) {
                wcp = kk;
                wpt = pt;
                break;
            }
        }
        kk++;
    }
    if (wpt == -1) return -1;
    long long hdrOff = in[(size_t)wcp].off;
    bool tabOk = false;
    for (auto& et : exctab) {
        if (!(et.start <= hdrOff && hdrOff < et.end)) continue;
        int kx = T(et.target);
        if (kx != -1) {
            int k0 = kx;
            while (k0 > 0 && in[(size_t)k0].off > et.target - 120) k0--;
            while (k0 < (int)in.size() && in[(size_t)k0].off < et.target + 400) {
                if (in[(size_t)k0].op == "WITH_EXCEPT_START") {
                    tabOk = true;
                    break;
                }
                k0++;
            }
        }
        break;
    }
    int ex = -1, exs = -1;
    if (tabOk) {
        int k4 = wpt + 1;
        int nex = 0;
        int nst = -1;
        while (k4 < end) {
            const Ins& q3 = in[(size_t)k4];
            if (sk[(size_t)k4] || q3.op == "EXTENDED_ARG" || q3.op == "NOT_TAKEN" || q3.op == "NOP") {
                k4++;
                continue;
            }
            if (q3.op == "LOAD_CONST" && q3.constval.isNone()) {
                if (nex == 0) nst = k4;
                nex++;
                k4++;
                continue;
            }
            if (q3.op == "CALL" && q3.arg == 3 && nex >= 3) {
                int k5 = k4 + 1;
                while (k5 < end && (sk[(size_t)k5] || in[(size_t)k5].op == "EXTENDED_ARG" || in[(size_t)k5].op == "NOT_TAKEN" || in[(size_t)k5].op == "NOP")) k5++;
                if (k5 < end && in[(size_t)k5].op == "POP_TOP") {
                    ex = k5;
                    exs = nst;
                }
                break;
            }
            nex = 0;
            nst = -1;
            k4++;
        }
    }
    if (ex == -1) return -1;
    int cmStart = condStart(in, sk, wcp);
    if (cmStart == -1 || !(i <= cmStart && cmStart <= wcp)) cmStart = i;
    if (cmStart > i) block(i, cmStart, out, ind);
    std::string cm = "??";
    try {
        StackSim rr(this, in, sk, *al, ind);
        rr.run(cmStart, wcp);
        if (!rr.st.empty()) cm = rvText(rr.st.back(), *al);
    } catch (...) {
        cm = "??";
    }
    out.push_back(padIndent(ind) + "with " + cm + ":");
    size_t mark = out.size();
    block(wpt + 1, exs, out, ind + 1);
    if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
    return ex + 1;
}

}
