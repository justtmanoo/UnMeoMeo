#include "stacksim.hpp"
#include <algorithm>
#include <set>

namespace unmeo {
static bool isCompFiller(const std::string& op) {
    return op == "EXTENDED_ARG" || op == "NOT_TAKEN" || op == "NOP" || op == "SWAP";
}

int StackSim::handleComp(int i, int end) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    int n = (int)in.size();
    auto T = [&](long long off) { return offsetIndex(tg, off); };
    if (!comp) return i + 1;
    std::vector<std::string> clears;
    clears.push_back(in[(size_t)i].nameval);
    int j2 = i + 1;
    while (j2 < end && in[(size_t)j2].op == "LOAD_FAST_AND_CLEAR") {
        clears.push_back(in[(size_t)j2].nameval);
        j2++;
    }
    int b = j2;
    while (b < end && (in[(size_t)b].op == "SWAP" || isCompFiller(in[(size_t)b].op))) b++;
    char kind = 0;
    if (b < end && in[(size_t)b].op == "BUILD_LIST" && in[(size_t)b].arg == 0) kind = '[';
    else if (b < end && in[(size_t)b].op == "BUILD_SET" && in[(size_t)b].arg == 0) kind = 's';
    else if (b < end && in[(size_t)b].op == "BUILD_MAP" && in[(size_t)b].arg == 0) kind = 'm';
    if (!kind) return i + 1;
    int fi = b + 1;
    while (fi < end && (in[(size_t)fi].op == "SWAP" || isCompFiller(in[(size_t)fi].op))) fi++;
    if (!(fi < end && in[(size_t)fi].op == "FOR_ITER")) return i + 1;
    int fend = T(in[(size_t)fi].target);
    int gi = -1;
    for (int back = i; back >= (int)std::max(0, i - 10); back--) {
        if (in[(size_t)back].op == "GET_ITER") {
            gi = back;
            break;
        }
    }
    std::string itv = gi != -1 ? backExpr(in, sk, gi, *al) : "??";
    int stI = fi + 1;
    std::vector<std::string> varnames;
    int sflfIdx = -1;
    int lim = fend != -1 ? fend : end;
    while (stI < lim) {
        const Ins& q = in[(size_t)stI];
        if (q.op == "STORE_FAST" || q.op == "STORE_NAME") {
            varnames.push_back(q.nameval);
            stI++;
        } else if (q.op == "STORE_FAST_STORE_FAST") {
            splitCommaTrim(q.argrepr, varnames);
            stI++;
        } else if (q.op == "STORE_FAST_LOAD_FAST") {
            std::vector<std::string> nm;
            splitCommaTrim(q.argrepr, nm);
            if (!nm.empty()) varnames.push_back(nm[0]);
            sflfIdx = stI;
            stI++;
            break;
        } else if (q.op == "UNPACK_SEQUENCE") {
            stI++;
        } else if (q.op == "FOR_ITER" || q.op == "END_FOR" || q.op == "POP_ITER" || q.op == "JUMP_BACKWARD"
                   || q.op == "GET_ITER" || q.op == "SWAP" || q.op == "EXTENDED_ARG" || q.op == "NOT_TAKEN" || q.op == "NOP") {
            stI++;
        } else break;
    }
    const char* addOp = kind == '[' ? "LIST_APPEND" : (kind == 's' ? "SET_ADD" : "MAP_ADD");
    int la = -1;
    int endJ = -1;
    for (int k = stI; k < lim; k++) {
        if (in[(size_t)k].op == "JUMP_BACKWARD" && in[(size_t)k].target == in[(size_t)fi].off) endJ = k;
    }
    if (endJ != -1) {
        for (int k = stI; k < endJ; k++) if (in[(size_t)k].op == addOp) la = k;
    }
    if (la == -1) {
        for (int k = stI; k < lim; k++) if (in[(size_t)k].op == addOp) { la = k; break; }
    }
    if (la == -1 || varnames.empty()) return i + 1;
    std::vector<GenClause> clauses;
    GenClause c0;
    c0.vars = varnames;
    c0.iter = itv;
    c0.hasIter = true;
    clauses.push_back(c0);
    int pos = stI;
    while (pos < la) {
        int g = -1;
        for (int k = pos; k < la; k++) if (in[(size_t)k].op == "GET_ITER") { g = k; break; }
        if (g == -1) break;
        int k3 = g + 1;
        while (k3 < la && (in[(size_t)k3].op == "EXTENDED_ARG" || in[(size_t)k3].op == "NOT_TAKEN" || in[(size_t)k3].op == "NOP")) k3++;
        if (!(k3 < la && in[(size_t)k3].op == "FOR_ITER")) break;
        bool nested = false;
        for (int m = g; m < k3; m++) if (in[(size_t)m].op == "LOAD_FAST_AND_CLEAR") nested = true;
        if (nested) {
            int nj = -1;
            for (int k4 = k3 + 1; k4 < la; k4++) {
                if (in[(size_t)k4].op == "JUMP_BACKWARD" && in[(size_t)k4].target == in[(size_t)k3].off) {
                    nj = k4;
                    break;
                }
            }
            if (nj == -1) break;
            pos = nj + 1;
            continue;
        }
        std::string iter2 = backExpr(in, sk, g, *al);
        pos = k3 + 1;
        std::vector<std::string> vars2;
        while (pos < la) {
            const Ins& q = in[(size_t)pos];
            if (q.op == "STORE_FAST" || q.op == "STORE_NAME") {
                vars2.push_back(q.nameval);
                pos++;
            } else if (q.op == "STORE_FAST_STORE_FAST") {
                splitCommaTrim(q.argrepr, vars2);
                pos++;
            } else if (q.op == "STORE_FAST_LOAD_FAST") {
                std::vector<std::string> nm;
                splitCommaTrim(q.argrepr, nm);
                if (!nm.empty()) vars2.push_back(nm[0]);
                break;
            } else if (q.op == "UNPACK_SEQUENCE") {
            stI++;
        } else if (q.op == "FOR_ITER" || q.op == "END_FOR" || q.op == "POP_ITER" || q.op == "JUMP_BACKWARD"
                       || q.op == "GET_ITER" || q.op == "SWAP" || q.op == "EXTENDED_ARG" || q.op == "NOT_TAKEN" || q.op == "NOP") {
                pos++;
            } else break;
        }
        if (vars2.empty()) break;
        GenClause cl;
        cl.vars = vars2;
        cl.iter = iter2;
        cl.hasIter = true;
        clauses.push_back(cl);
    }
    int e0 = pos;
    if (sflfIdx != -1) e0 = sflfIdx;
    std::string condTxt;
    bool hasCond = false;
    if (clauses.size() == 1 && endJ != -1) {
        int pc = -1;
        bool neg = false;
        for (int k = e0; k < la; k++) {
            const Ins& q = in[(size_t)k];
            if ((q.op == "POP_JUMP_IF_NONE" || q.op == "POP_JUMP_IF_NOT_NONE") && !sk[(size_t)k]) {
                int tq = T(q.target);
                if (tq <= k) continue;
                bool skipSide = (tq == endJ || tq >= la);
                pc = k;
                std::string base = varnames[0] + " is not None";
                if (q.op == "POP_JUMP_IF_NOT_NONE") neg = skipSide;
                else neg = !skipSide;
                condTxt = neg ? "(not " + base + ")" : base;
                hasCond = true;
                break;
            }
            if ((q.op == "POP_JUMP_IF_FALSE" || q.op == "POP_JUMP_IF_TRUE") && !sk[(size_t)k]) {
                int tq = T(q.target);
                if (tq <= k) continue;
                bool skipSide = (tq == endJ || tq >= la);
                if (tq <= la) {
                    pc = k;
                    neg = (skipSide != (q.op == "POP_JUMP_IF_FALSE"));
                    break;
                }
            }
        }
        if (pc != -1) {
            if (!hasCond) {
                std::string ct = backExpr(in, sk, pc, *al);
                if (!ct.empty() && ct.find("??") == std::string::npos) {
                    if (neg) ct = "(not " + ct + ")";
                } else ct = "";
                if (!ct.empty()) {
                    condTxt = ct;
                    hasCond = true;
                }
            }
            if (hasCond) e0 = T(in[(size_t)pc].target);
        }
        else if (pc == -1) {
        }
    }
    StackSim r2 = StackSim::bare(in, sk, *al, comp, 0);
    try {
        r2.run(e0, la);
    } catch (RenderBudgetExceeded&) {
        r2.st.clear();
    }
    std::string expr;
    if (kind == 'm') {
        if (r2.st.size() >= 2) {
            expr = rvText(r2.st[r2.st.size() - 2], *al) + ": " + rvText(r2.st.back(), *al);
        } else expr = r2.hasLast ? rvText(r2.last, *al) : "??";
    } else {
        expr = r2.st.size() == 1 ? rvText(r2.st.back(), *al)
            : (r2.hasLast ? rvText(r2.last, *al) : "??");
    }
    std::string parts;
    for (auto& cl : clauses) parts += " for " + joinNames(cl.vars) + " in " + cl.iter;
    std::string compTxt = (kind == '[' ? "[" : "{") + expr + parts + (hasCond ? " if " + condTxt : "") + (kind == '[' ? "]" : "}");
    pop();
    int q2 = la + 1;
    std::set<std::string> remaining(clears.begin(), clears.end());
    int steps = 0;
    int firstReal = -1;
    while (q2 < n && steps < 48 && firstReal == -1) {
        const Ins& q = in[(size_t)q2];
        steps++;
        if (q.op == "STORE_FAST_STORE_FAST" || q.op == "STORE_FAST_LOAD_FAST") {
            std::vector<std::string> fnames;
            splitCommaTrim(q.argrepr, fnames);
            std::vector<std::string> hit;
            for (auto& f : fnames) if (remaining.count(f)) hit.push_back(f);
            if (!hit.empty()) {
                sk[(size_t)q2] = 1;
                for (auto& f : hit) remaining.erase(f);
                q2++;
                continue;
            }
        }
        if (startsWith(q.op, "STORE_") && (remaining.count(q.nameval) || std::find(clears.begin(), clears.end(), q.nameval) != clears.end())) {
            sk[(size_t)q2] = 1;
            remaining.erase(q.nameval);
            q2++;
            continue;
        }
        if (q.op == "JUMP_BACKWARD" || q.op == "END_FOR" || q.op == "POP_ITER" || q.op == "JUMP_FORWARD"
                || q.op == "EXTENDED_ARG" || q.op == "NOT_TAKEN" || q.op == "NOP" || q.op == "RERAISE" || q.op == "SWAP"
                || q.op == "COPY" || q.op == "POP_TOP" || q.op == "LOAD_FAST_AND_CLEAR") {
            sk[(size_t)q2] = 1;
            q2++;
            continue;
        }
        firstReal = q2;
    }
    if (firstReal != -1 && (in[(size_t)firstReal].op == "STORE_FAST" || in[(size_t)firstReal].op == "STORE_NAME"
            || in[(size_t)firstReal].op == "STORE_GLOBAL") && !isCjkText(in[(size_t)firstReal].nameval)
            && in[(size_t)firstReal].nameval != "_") {
        emit(in[(size_t)firstReal].nameval + " = " + compTxt);
        sk[(size_t)firstReal] = 1;
        int q3 = firstReal + 1;
        while (q3 < n && startsWith(in[(size_t)q3].op, "STORE_") && std::find(clears.begin(), clears.end(), in[(size_t)q3].nameval) != clears.end()) {
            sk[(size_t)q3] = 1;
            q3++;
        }
        return firstReal + 1;
    }
    push(RVal::of("VAL", compTxt));
    return (firstReal != -1 && remaining.empty()) ? firstReal : la + 1;
}

}
