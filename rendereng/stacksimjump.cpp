#include "stacksim.hpp"
#include <algorithm>

namespace unmeo {


int StackSim::handleJump(int i, int end) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    const Ins& o = in[(size_t)i];
    const std::string& op = o.op;
    auto T = [&](long long off) { return offsetIndex(tg, off); };
    int ti = T(o.target);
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
        bool budgetThen = false;
        try {
            rThen.run(i + 1, ti);
        } catch (RenderBudgetExceeded&) {
            rThen.st.clear();
            rThen.out.assign(1, "x");
            budgetThen = true;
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
