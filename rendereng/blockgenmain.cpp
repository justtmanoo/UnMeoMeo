#include "blockgen.hpp"
#include <cstdlib>
#include "../evalmini/lambdadecode.hpp"

namespace unmeo {
void BlockGen::block(int i, int end, std::vector<std::string>& out, int ind) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    while (i < end) {
        const Ins& o0 = in[(size_t)i];
        if (o0.op == "PUSH_EXC_INFO" && withDispatchAhead(in, sk, i, end)) {
            int wx = i + 1;
            while (wx < end) {
                const Ins& q0 = in[(size_t)wx];
                if (q0.op == "PUSH_EXC_INFO" || q0.op == "WITH_EXCEPT_START" || q0.op == "TO_BOOL"
                        || q0.op == "POP_JUMP_IF_TRUE" || q0.op == "POP_JUMP_IF_FALSE" || q0.op == "RERAISE"
                        || q0.op == "POP_EXCEPT" || q0.op == "POP_TOP" || q0.op == "COPY" || q0.op == "SWAP"
                        || q0.op == "NOT_TAKEN" || q0.op == "EXTENDED_ARG" || q0.op == "NOP" || q0.op == "INTERPRETER_EXIT") {
                    wx++;
                    continue;
                }
                break;
            }
            i = wx;
            continue;
        }
        auto ft = finTries.find(o0.off);
        if (ft != finTries.end()) {
            long long bend = std::get<0>(ft->second);
            int ridx = std::get<2>(ft->second);
            int bi = T(bend);
            if (bi > i) {
                int k = bi;
                int ret = -1;
                while (k < end) {
                    if (sk[(size_t)k] || in[(size_t)k].op == "EXTENDED_ARG" || in[(size_t)k].op == "NOT_TAKEN" || in[(size_t)k].op == "NOP") {
                        k++;
                        continue;
                    }
                    if (in[(size_t)k].op == "RETURN_VALUE") {
                        ret = k;
                        break;
                    }
                    if (in[(size_t)k].op == "RERAISE" || in[(size_t)k].op == "JUMP_FORWARD" || in[(size_t)k].op == "JUMP_BACKWARD"
                            || in[(size_t)k].op == "JUMP_BACKWARD_NO_INTERRUPT") break;
                    k++;
                }
                int fb = -1;
                if (ret != -1) {
                    fb = ret;
                    while (fb > bi) {
                        int k2 = fb - 1;
                        while (k2 >= bi && (sk[(size_t)k2] || in[(size_t)k2].op == "EXTENDED_ARG" || in[(size_t)k2].op == "NOT_TAKEN" || in[(size_t)k2].op == "NOP")) k2--;
                        if (k2 >= bi && (in[(size_t)k2].op == "SWAP" || in[(size_t)k2].op == "COPY" || in[(size_t)k2].op == "POP_EXCEPT"
                                || in[(size_t)k2].op == "POP_TOP" || in[(size_t)k2].op == "PUSH_EXC_INFO" || in[(size_t)k2].op == "RERAISE")) {
                            fb = k2;
                            continue;
                        }
                        break;
                    }
                }
                bool exprOnly = ret != -1 && fb > bi;
                int kk = i;
                while (exprOnly && kk < bi) {
                    if (sk[(size_t)kk] || in[(size_t)kk].op == "EXTENDED_ARG" || in[(size_t)kk].op == "NOT_TAKEN" || in[(size_t)kk].op == "NOP") {
                        kk++;
                        continue;
                    }
                    if (startsWith(in[(size_t)kk].op, "STORE_") || in[(size_t)kk].op == "POP_TOP" || in[(size_t)kk].op == "JUMP_FORWARD"
                            || in[(size_t)kk].op == "JUMP_BACKWARD" || in[(size_t)kk].op == "RETURN_VALUE"
                            || handlers->count(kk) || in[(size_t)kk].op == "PUSH_EXC_INFO" || in[(size_t)kk].op == "POP_EXCEPT") {
                        exprOnly = false;
                        break;
                    }
                    kk++;
                }
                if (ret != -1 && exprOnly) {
                    std::string val;
                    bool got = false;
                    try {
                        StackSim rr(this, in, sk, *al, ind + 1);
                        rr.run(i, bi);
                        if (!rr.st.empty()) {
                            val = rvText(rr.st.back(), *al);
                            got = true;
                        }
                        if (!rr.out.empty()) got = false;
                    } catch (...) {
                        got = false;
                    }
                    if (got && val.find("??") == std::string::npos) {
                        out.push_back(padIndent(ind) + "try:");
                        out.push_back(padIndent(ind + 1) + "return " + val);
                        out.push_back(padIndent(ind) + "finally:");
                        size_t mark = out.size();
                        block(bi, fb, out, ind + 1);
                        if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
                        int i2 = ridx + 1;
                        while (i2 < end) {
                            if (sk[(size_t)i2] || in[(size_t)i2].op == "EXTENDED_ARG" || in[(size_t)i2].op == "NOT_TAKEN" || in[(size_t)i2].op == "NOP"
                                    || in[(size_t)i2].op == "RERAISE" || in[(size_t)i2].op == "COPY" || in[(size_t)i2].op == "SWAP"
                                    || in[(size_t)i2].op == "POP_EXCEPT" || in[(size_t)i2].op == "POP_TOP" || in[(size_t)i2].op == "PUSH_EXC_INFO") {
                                i2++;
                                continue;
                            }
                            break;
                        }
                        if (i2 + 1 < end && in[(size_t)i2].op == "LOAD_CONST" && in[(size_t)i2].constval.isNone()
                                && (in[(size_t)i2 + 1].op == "RETURN_VALUE" || in[(size_t)i2 + 1].op == "RETURN_CONST")) i2 += 2;
                        i = i2;
                        continue;
                    }
                }
            }
        }
        if (handlers->count(i) && !(*handlers)[i].finally) {
            int next = i;
            renderExcept(i, end, out, ind, next);
            i = next;
            continue;
        }
        if (sk[(size_t)i]) {
            i++;
            continue;
        }
        const Ins& o = in[(size_t)i];
        const std::string& op = o.op;
        if (op == "GET_ITER") {
            int nx = i;
            if (renderFor(i, end, out, ind, nx)) {
                i = nx;
                continue;
            }
        }
        if (op == "JUMP_BACKWARD" && !loops.empty()) {
            bool isHead = false;
            for (auto& lr : loops) if (ct(o.target) == lr.head) isHead = true;
            if (isHead) {
                out.push_back(padIndent(ind) + "continue");
                i++;
                continue;
            }
        }
        if (op == "JUMP_FORWARD" && !loops.empty() && isLoopExit(o.target)) {
            out.push_back(padIndent(ind) + "break");
            i++;
            continue;
        }
        if (op == "POP_TOP" && !loops.empty()) {
            int q = i + 1;
            while (q < end && (in[(size_t)q].op == "EXTENDED_ARG" || in[(size_t)q].op == "NOT_TAKEN" || in[(size_t)q].op == "NOP")) q++;
            if (q < end && in[(size_t)q].op == "JUMP_FORWARD" && isLoopExit(in[(size_t)q].target)) {
                out.push_back(padIndent(ind) + "break");
                i = q + 1;
                continue;
            }
        }
        if (isSkipOp(op)) {
            i++;
            continue;
        }
        int next = i;
        if (renderTryHead(i, end, out, ind, next)) {
            i = next;
            continue;
        }
        if (handlers->count(i) && !(*handlers)[i].finally) {
            int nx = i;
            renderExcept(i, end, out, ind, nx);
            i = nx;
            continue;
        }
        int noneRet = 0;
        if (op == "LOAD_CONST" && o.constval.isNone() && i + 2 < end
                && (in[(size_t)i + 1].op == "RETURN_VALUE" || in[(size_t)i + 1].op == "RETURN_CONST")) noneRet = 2;
        else if (op == "RETURN_CONST" && o.constval.isNone() && i + 1 < end) noneRet = 1;
        if (noneRet) {
            int k9 = i + noneRet;
            while (k9 < end && (in[(size_t)k9].op == "EXTENDED_ARG" || in[(size_t)k9].op == "NOT_TAKEN" || in[(size_t)k9].op == "NOP")) k9++;
            if (k9 < end && in[(size_t)k9].op == "PUSH_EXC_INFO" && handlers->count(k9)) {
                bool em = h2try.count(k9) && emittedTries.count(k9);
                if (!em) {
                    i += noneRet;
                    continue;
                }
            }
        }
        if (renderDefSplice(i, end, out, ind, next)) {
            i = next;
            continue;
        }
        if (op == "LOAD_BUILD_CLASS") {
            std::shared_ptr<PyCode> bodyCo;
            std::string nm;
            std::vector<std::string> baseNames;
            bool sawNm = false;
            int j = i + 1;
            while (j < std::min(i + 24, end)) {
                const Ins& q = in[(size_t)j];
                if (q.op == "LOAD_CONST" && q.constval.isCode() && q.constval.code->name != "<lambda>") bodyCo = q.constval.code;
                else if (q.op == "LOAD_CONST" && q.constval.tag == 4 && !sawNm) sawNm = true;
                else if (sawNm && (q.op == "LOAD_NAME" || q.op == "LOAD_GLOBAL" || q.op == "LOAD_FAST")) {
                    baseNames.push_back(renName(q.nameval, *al));
                }
                else if (q.op == "CALL" && (q.arg == 2 || q.arg == 3)) {
                    j++;
                    while (j < end && in[(size_t)j].op == "EXTENDED_ARG") j++;
                    if (j < end && (in[(size_t)j].op == "STORE_NAME" || in[(size_t)j].op == "STORE_GLOBAL")) nm = in[(size_t)j].nameval;
                    break;
                }
                j++;
            }
            if (bodyCo && !nm.empty()) {
                if (isJunkNameText(nm)) {
                    i = j + 1;
                    continue;
                }
                std::vector<std::string> cls;
                std::string baseList;
                for (auto& b : baseNames) {
                    if (b == "object") continue;
                    if (!baseList.empty()) baseList += ", ";
                    baseList += b;
                }
                std::string txt = renderClassV2(bodyCo, nm, *al, baseList);
                size_t p = 0;
                while (p <= txt.size()) {
                    size_t c = txt.find('\n', p);
                    cls.push_back(c == std::string::npos ? txt.substr(p) : txt.substr(p, c - p));
                    if (c == std::string::npos) break;
                    p = c + 1;
                }
                for (auto& l : indentLines(cls, ind)) out.push_back(l);
                i = j + 1;
                continue;
            }
        }
        if (renderWhileTrue(i, end, out, ind, next)) {
            i = next;
            continue;
        }
        if (renderIfWhile(i, end, out, ind, next)) {
            i = next;
            continue;
        }
        i = linearSegment(i, end, out, ind);
    }
}

bool BlockGen::renderWhileTrue(int i, int end, std::vector<std::string>& out, int ind, int& next) {
    const std::vector<Ins>& in = *ins;
    const Ins& o = in[(size_t)i];
    if (!(o.op == "LOAD_CONST" && o.constval.isCode())) return false;
    Value v = lambdaValueOf(o.constval.code, *al);
    int j = i + 1;
    while (j < end && (in[(size_t)j].op == "MAKE_FUNCTION" || in[(size_t)j].op == "PUSH_NULL" || in[(size_t)j].op == "EXTENDED_ARG"
                       || in[(size_t)j].op == "NOP" || in[(size_t)j].op == "NOT_TAKEN")) j++;
    if (!(j < end && in[(size_t)j].op == "CALL")) return false;
    j++;
    while (j < end && (in[(size_t)j].op == "TO_BOOL" || in[(size_t)j].op == "EXTENDED_ARG" || in[(size_t)j].op == "NOT_TAKEN")) j++;
    if (!(j < end && startsWith(in[(size_t)j].op, "POP_JUMP_IF") && v.tag == 1 && v.b)) return false;
    long long head = o.off;
    int hp = i - 1;
    long long headExt = o.off;
    if (hp >= 0 && in[(size_t)hp].op == "EXTENDED_ARG") {
        while (hp > 0 && in[(size_t)hp].op == "EXTENDED_ARG") hp--;
        headExt = in[(size_t)hp + 1].off;
    }
    long long exitT = in[(size_t)j].target;
    int k = j + 1;
    int jb = -1;
    while (k < end && in[(size_t)k].off < exitT) {
        if (in[(size_t)k].op == "JUMP_BACKWARD" && (in[(size_t)k].target == head || in[(size_t)k].target == headExt)) {
            jb = k;
            break;
        }
        k++;
    }
    if (jb == -1) return false;
    out.push_back(padIndent(ind) + "while True:");
    loops.push_back({headExt, exitT});
    size_t mark = out.size();
    block(j + 1, jb, out, ind + 1);
    if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
    loops.pop_back();
    next = T(exitT);
    if (next == -1) next = end;
    return true;
}

}
