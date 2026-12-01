#include "blockgen.hpp"
#include "../evalmini/lambdadecode.hpp"

namespace unmeo {

static std::string pad(int ind) {
    std::string s;
    for (int k = 0; k < ind; k++) s += "    ";
    return s;
}



static bool inList(const std::string& op, const char* const* lst, int cnt) {
    for (int k = 0; k < cnt; k++) if (op == lst[k]) return true;
    return false;
}

static const char* const kPureExpr[] = {
    "EXTENDED_ARG", "NOT_TAKEN", "NOP", "TO_BOOL", "MAKE_FUNCTION", "PUSH_NULL", "CALL", "LOAD_CONST",
    "LOAD_NAME", "LOAD_GLOBAL", "LOAD_FAST", "LOAD_FAST_BORROW", "LOAD_FAST_CHECK", "LOAD_FAST_LOAD_FAST",
    "LOAD_ATTR", "BINARY_OP", "COMPARE_OP", "BUILD_LIST", "BUILD_TUPLE", "BUILD_STRING", "BINARY_SUBSCR",
    "CONTAINS_OP", "IS_OP", "UNARY_NEGATIVE", "UNARY_NOT", "UNARY_INVERT", "COPY", "SWAP", "LIST_APPEND",
};
static const int kPureExprCnt = 28;

static bool pureExprOk(const Ins& o) {
    return inList(o.op, kPureExpr, kPureExprCnt) && (o.op != "LOAD_CONST" || !o.constval.isCode() || o.constval.code->name == "<lambda>");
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
        if (o.op == "CALL") {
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
        if (inList(o.op, kPureExpr, kPureExprCnt) && (o.op != "LOAD_CONST" || !o.constval.isCode())) {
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

bool BlockGen::renderIfWhile(int i, int end, std::vector<std::string>& out, int ind, int& next) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    const Ins& o = in[(size_t)i];
    if (!startsWith(o.op, "POP_JUMP_IF")) return false;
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
    std::string cond = backExpr(in, sk, i, *al);
    long long t = o.target;
    int te = T(t);
    int jb = te != -1 ? te - 1 : -1;
    while (jb > i && (in[(size_t)jb].op == "EXTENDED_ARG" || in[(size_t)jb].op == "NOT_TAKEN" || in[(size_t)jb].op == "NOP")) jb--;
    int cs = condStart(in, sk, i);
    if (jb > i && (in[(size_t)jb].op == "JUMP_BACKWARD" || in[(size_t)jb].op == "JUMP_BACKWARD_NO_INTERRUPT")
            && cs != -1 && in[(size_t)jb].target == in[(size_t)cs].off && te != -1) {
        out.push_back(pad(ind) + "while " + cond + ":");
        int nxt = i + 1;
        while (nxt < end && (in[(size_t)nxt].op == "NOT_TAKEN" || in[(size_t)nxt].op == "NOP" || in[(size_t)nxt].op == "EXTENDED_ARG")) nxt++;
        loops.push_back({in[(size_t)cs].off, t});
        size_t mark = out.size();
        block(nxt, jb, out, ind + 1);
        if (out.size() == mark) out.push_back(pad(ind + 1) + "pass");
        loops.pop_back();
        next = te;
        return true;
    }
    std::string merged = tryMergeChain(i, te);
    if (!merged.empty()) {
        out.push_back(pad(ind) + "if (not " + merged + "):");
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
        if (out.size() == mark) out.push_back(pad(ind + 1) + "pass");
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
    int csI = condStart(in, sk, i);
    int wjb = -1;
    long long csLo = csI != -1 ? in[(size_t)csI].off : o.off;
    int wlim = te != -1 ? te : end;
    for (int wk = i + 1; wk < wlim; wk++) {
        const Ins& wo = in[(size_t)wk];
        if (wo.op == "JUMP_BACKWARD" && !sk[(size_t)wk] && csLo <= ct(wo.target) && ct(wo.target) <= o.off) wjb = wk;
    }
    if (wjb != -1 && csI != -1) {
        out.push_back(pad(ind) + "while " + cond + ":");
        loops.push_back({in[(size_t)csI].off, o.target});
        size_t mark = out.size();
        block(i + 1, wjb, out, ind + 1);
        if (out.size() == mark) out.push_back(pad(ind + 1) + "pass");
        loops.pop_back();
        next = te != -1 ? te : wjb + 1;
        return true;
    }
    out.push_back(pad(ind) + kw + " " + cond + ":");
    int nxt = i + 1;
    while (nxt < end && (in[(size_t)nxt].op == "NOT_TAKEN" || in[(size_t)nxt].op == "NOP" || in[(size_t)nxt].op == "EXTENDED_ARG")) nxt++;
    size_t mark = out.size();
    if (te == -1) {
        block(nxt, end, out, ind + 1);
        if (out.size() == mark) out.push_back(pad(ind + 1) + "pass");
        next = end;
        return true;
    }
    block(nxt, te, out, ind + 1);
    if (out.size() == mark) out.push_back(pad(ind + 1) + "pass");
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
