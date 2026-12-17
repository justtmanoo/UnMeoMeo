#include "blockgen.hpp"
#include <cstdlib>
#include "../evalmini/lambdadecode.hpp"

namespace unmeo {
static bool holderIsh(const std::shared_ptr<PyCode>& co) {
    return isDecodeHolderDef(co) || isJunkNameText(co->name) || startsWith(co->name, "__");
}

bool BlockGen::renderDefSplice(int i, int end, std::vector<std::string>& out, int ind, int& next) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    const Ins& o = in[(size_t)i];
    if (!(o.op == "LOAD_CONST" && o.constval.isCode() && o.constval.code->name != "<lambda>")) return false;
    std::shared_ptr<PyCode> co = o.constval.code;
    int j = i + 1;
    while (j < end && (in[(size_t)j].op == "EXTENDED_ARG" || in[(size_t)j].op == "NOT_TAKEN" || in[(size_t)j].op == "NOP"
                       || in[(size_t)j].op == "MAKE_FUNCTION" || in[(size_t)j].op == "SET_FUNCTION_ATTRIBUTE"
                       || in[(size_t)j].op == "COPY_FREE_VARS")) j++;
    if (j < end && (in[(size_t)j].op == "STORE_NAME" || in[(size_t)j].op == "STORE_GLOBAL" || in[(size_t)j].op == "STORE_FAST")) {
        std::string nm = in[(size_t)j].nameval;
        if (!holderIsh(co) && !isCjkText(nm) && nm != "_") {
            for (auto& l : indentLines(splitLinesOf(renderFunctionV2(co, nm, false, *al)), ind)) out.push_back(l);
        }
        next = j + 1;
        return true;
    }
    if (j < end && in[(size_t)j].op == "CALL" && in[(size_t)j].arg == 0) {
        int k = j + 1;
        while (k < end && in[(size_t)k].op == "EXTENDED_ARG") k++;
        if (k < end && (in[(size_t)k].op == "STORE_NAME" || in[(size_t)k].op == "STORE_GLOBAL" || in[(size_t)k].op == "STORE_FAST")) {
            std::string nm = in[(size_t)k].nameval;
            if (!holderIsh(co) && !isCjkText(nm) && nm != "_") {
                std::string dec;
                static const char* const kBound[] = {
                    "STORE_NAME", "STORE_GLOBAL", "STORE_FAST", "STORE_DEREF", "DELETE_NAME", "DELETE_FAST", "DELETE_GLOBAL",
                    "POP_TOP", "RETURN_VALUE", "RETURN_CONST", "RAISE_VARARGS", "RERAISE", "POP_JUMP_IF_FALSE", "POP_JUMP_IF_TRUE",
                    "JUMP_FORWARD", "JUMP_BACKWARD", "JUMP_BACKWARD_NO_INTERRUPT", "FOR_ITER", "GET_ITER", "PUSH_EXC_INFO",
                    "IMPORT_NAME", "LOAD_BUILD_CLASS", "POP_EXCEPT",
                };
                static const char* const kValOps[] = {
                    "LOAD_GLOBAL", "LOAD_NAME", "LOAD_ATTR", "LOAD_DEREF", "LOAD_FAST", "LOAD_FAST_BORROW", "LOAD_CONST",
                    "LOAD_SMALL_INT", "PUSH_NULL", "CALL", "CALL_KW", "BUILD_TUPLE", "BUILD_LIST", "BUILD_MAP", "BUILD_STRING",
                    "FORMAT_SIMPLE", "FORMAT_VALUE", "BINARY_OP", "BINARY_SLICE", "BINARY_SUBSCR", "MAKE_FUNCTION",
                    "SET_FUNCTION_ATTRIBUTE", "COPY_FREE_VARS", "EXTENDED_ARG", "NOT_TAKEN", "NOP", "COPY", "SWAP", "TO_BOOL",
                };
                int q = i - 1;
                while (q >= 0) {
                    const std::string& opn = in[(size_t)q].op;
                    if (sk[(size_t)q]) {
                        if (opInList(opn, kBound, 23)) break;
                        q--;
                        continue;
                    }
                    if (opInList(opn, kValOps, 29)) {
                        q--;
                        continue;
                    }
                    break;
                }
                q++;
                if (q < i) {
                    std::vector<std::string> rrOut;
                    std::vector<RVal> rrSt;
                    try {
                        StackSim rr(this, in, sk, *al, ind);
                        rr.run(q, i);
                        rrSt = rr.st;
                        rrOut = rr.out;
                    } catch (...) {
                        rrOut.assign(1, "x");
                    }
                    int nSfa = 0;
                    for (int z = i; z < j; z++) if (in[(size_t)z].op == "SET_FUNCTION_ATTRIBUTE") nSfa++;
                    if (nSfa && (int)rrSt.size() >= nSfa) rrSt.resize(rrSt.size() - nSfa);
                    else if (nSfa) rrSt.clear();
                    if (rrOut.empty() && !rrSt.empty()) {
                        std::string stLast = rvText(rrSt.back(), *al);
                        if (stLast.find("??") == std::string::npos) dec = stLast;
                    }
                }
                for (auto& l : indentLines(splitLinesOf(renderFunctionV2(co, nm, false, *al)), ind)) out.push_back(l);
                if (!dec.empty()) out.push_back(padIndent(ind) + nm + " = " + dec + "(" + nm + ")");
                else out.push_back(padIndent(ind) + nm + " = " + nm + "()");
            }
            next = k + 1;
            return true;
        }
    }
    return false;
}

bool BlockGen::renderFor(int i, int end, std::vector<std::string>& out, int ind, int& next) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    int j = i + 1;
    while (j < end && (in[(size_t)j].op == "EXTENDED_ARG" || in[(size_t)j].op == "NOT_TAKEN" || in[(size_t)j].op == "NOP")) j++;
    if (!(j < end && in[(size_t)j].op == "FOR_ITER")) return false;
    int c2 = j;
    while (c2 < end && (in[(size_t)c2].op == "SWAP" || in[(size_t)c2].op == "LOAD_FAST_AND_CLEAR"
                        || in[(size_t)c2].op == "EXTENDED_ARG" || in[(size_t)c2].op == "NOT_TAKEN" || in[(size_t)c2].op == "NOP")) c2++;
    if (c2 < end && in[(size_t)c2].op == "BUILD_LIST" && in[(size_t)c2].arg == 0) {
        next = i + 1;
        return true;
    }
    int fend = T(in[(size_t)j].target);
    int store = j + 1;
    while (store < end && (in[(size_t)store].op == "EXTENDED_ARG" || in[(size_t)store].op == "NOT_TAKEN" || in[(size_t)store].op == "NOP")) store++;
    const Ins& so = in[(size_t)store];
    std::string var;
    int nst;
    if (so.op == "STORE_FAST_STORE_FAST" || so.op == "STORE_FAST_LOAD_FAST" || so.op == "LOAD_FAST_LOAD_FAST") {
        var = so.argrepr;
        nst = store + 1;
    } else if (so.op == "UNPACK_SEQUENCE") {
        nst = store + 1;
        std::vector<std::string> tnames;
        while (nst < fend) {
            const Ins& q = in[(size_t)nst];
            if (q.op == "STORE_NAME" || q.op == "STORE_FAST") tnames.push_back(q.nameval);
            else if (q.op == "STORE_FAST_STORE_FAST") {
                std::vector<std::string> parts;
                size_t c = 0;
                std::string ar = q.argrepr;
                while (c <= ar.size()) {
                    size_t d = ar.find(',', c);
                    std::string piece = d == std::string::npos ? ar.substr(c) : ar.substr(c, d - c);
                    size_t a = piece.find_first_not_of(' ');
                    size_t b = piece.find_last_not_of(' ');
                    if (a != std::string::npos) parts.push_back(piece.substr(a, b - a + 1));
                    if (d == std::string::npos) break;
                    c = d + 1;
                }
                for (auto& p : parts) tnames.push_back(p);
            } else if (q.op == "EXTENDED_ARG" || q.op == "NOT_TAKEN" || q.op == "NOP") {}
            else break;
            nst++;
        }
        var = joinNames(tnames);
        store = nst - 1;
    } else {
        var = startsWith(so.op, "STORE_") ? so.nameval : "?";
        nst = store + 1;
    }
    std::string itv = backExpr(in, sk, i, *al);
    int bodyFrom = nst;
    int bodyTo = fend != -1 ? fend : end;
    long long brk = -1;
    for (int q = bodyFrom; q < bodyTo; q++) {
        if (sk[(size_t)q]) continue;
        const Ins& bq = in[(size_t)q];
        if ((bq.op == "JUMP_FORWARD" || bq.op == "JUMP_ABSOLUTE") && bq.hasTarget
                && fend != -1 && ct(bq.target) > ct(in[(size_t)fend].off)) {
            if (brk == -1 || ct(bq.target) < brk) brk = ct(bq.target);
        }
    }
    long long loopEnd = fend != -1 ? in[(size_t)fend].target : -1;
    if (brk != -1) loopEnd = brk;
    out.push_back(padIndent(ind) + "for " + var + " in " + itv + ":");
    loops.push_back({in[(size_t)j].off, loopEnd});
    size_t mark = out.size();
    if (fend != -1) {
        int lend = fend;
        int kk2 = fend - 1;
        long long fh = in[(size_t)j].off;
        while (kk2 >= nst && (in[(size_t)kk2].op == "EXTENDED_ARG" || in[(size_t)kk2].op == "NOT_TAKEN" || in[(size_t)kk2].op == "NOP")) kk2--;
        if (kk2 >= nst && (in[(size_t)kk2].op == "JUMP_BACKWARD" || in[(size_t)kk2].op == "JUMP_BACKWARD_NO_INTERRUPT")
                && ct(in[(size_t)kk2].target) == fh) {
            lend = kk2;
        }
        block(nst, lend, out, ind + 1);
        loops.pop_back();
        if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
        next = fend + 1;
        if (brk != -1) {
            int ee = T(brk);
            int es = fend + 1;
            while (es < ee && (in[(size_t)es].op == "END_FOR" || in[(size_t)es].op == "POP_ITER")) es++;
            if (ee > es) {
                out.push_back(padIndent(ind) + "else:");
                size_t em = out.size();
                block(es, ee, out, ind + 1);
                if (out.size() == em) out.push_back(padIndent(ind + 1) + "pass");
            }
            next = ee;
            return true;
        }
        if (next < end && in[(size_t)next].op == "POP_TOP") next++;
    } else {
        block(nst, end, out, ind + 1);
        loops.pop_back();
        if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
        next = end;
    }
    return true;
}

}
