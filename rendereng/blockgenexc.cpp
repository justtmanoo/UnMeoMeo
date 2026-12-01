#include "blockgen.hpp"

static bool isLoopHead(const std::vector<unmeo::LoopRange>& loops, long long tv) {
    for (auto& lr : loops) if (lr.head == tv) return true;
    return false;
}

namespace unmeo {

static std::string pad(int ind) {
    std::string s;
    for (int k = 0; k < ind; k++) s += "    ";
    return s;
}

void BlockGen::renderExcept(int i, int end, std::vector<std::string>& out, int ind, int& next) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    HandlerInfo& h = (*handlers)[i];
    bool emitted = emittedTries.count(i) != 0;
    if (!h2try.count(i) || !emitted) {
        int k = h.body;
        int depth = 0;
        int clauseEnd = end;
        int kx = h.body;
        bool isWith = false;
        while (kx < end) {
            if (!sk[(size_t)kx] && in[(size_t)kx].op == "WITH_EXCEPT_START") {
                isWith = true;
                break;
            }
            kx++;
        }
        if (isWith) {
            kx = h.body;
            int dx = 0;
            int ce = end;
            while (kx < end) {
                const Ins& q = in[(size_t)kx];
                if (q.op == "PUSH_EXC_INFO") dx++;
                else if (q.op == "POP_EXCEPT") {
                    if (dx == 0) {
                        ce = kx;
                        break;
                    }
                    dx--;
                }
                kx++;
            }
            next = ce < end ? ce + 1 : end;
            return;
        }
        while (k < end) {
            const Ins& q = in[(size_t)k];
            if (q.op == "PUSH_EXC_INFO") depth++;
            else if (q.op == "POP_EXCEPT") {
                if (depth == 0) {
                    int k4 = k + 1;
                    int ret4 = -1;
                    while (k4 < end) {
                        const Ins& q4 = in[(size_t)k4];
                        if (sk[(size_t)k4] || q4.op == "EXTENDED_ARG" || q4.op == "NOT_TAKEN" || q4.op == "NOP"
                                || q4.op == "SWAP" || q4.op == "COPY" || q4.op == "POP_EXCEPT" || q4.op == "RERAISE" || q4.op == "POP_TOP") {
                            k4++;
                            continue;
                        }
                        if (q4.op == "RETURN_VALUE") ret4 = k4;
                        break;
                    }
                    clauseEnd = ret4 != -1 ? ret4 + 1 : k;
                    break;
                }
                depth--;
            }
            k++;
        }
        if (clauseEnd > h.body) block(h.body, clauseEnd, out, ind);
        next = clauseEnd + 1;
        return;
    }
    std::string bind = h.bind.empty() ? "" : " as " + h.bind;
    out.push_back(pad(ind) + "except " + h.exc + bind + ":");
    int k = h.body;
    int depth = 0;
    int clauseEnd = end;
    while (k < end) {
        const Ins& q = in[(size_t)k];
        if (q.op == "PUSH_EXC_INFO") depth++;
        else if (q.op == "POP_EXCEPT") {
            if (depth == 0) {
                clauseEnd = k;
                break;
            }
            depth--;
        }
        k++;
    }
    size_t mark = out.size();
    if (clauseEnd > h.body) block(h.body, clauseEnd, out, ind + 1);
    if (out.size() == mark) out.push_back(pad(ind + 1) + "pass");
    next = clauseEnd + 1;
}

bool BlockGen::renderTryHead(int i, int end, std::vector<std::string>& out, int ind, int& next) {
    const std::vector<Ins>& in = *ins;
    long long off = in[(size_t)i].off;
    auto it = tryHeads.find(off);
    if (it == tryHeads.end()) return false;
    int identity = it->second.handler;
    if (emittedTries.count(identity)) return false;
    emittedTries.insert(identity);
    TryHead info = it->second;
    out.push_back(pad(ind) + "try:");
    int hend = info.handler;
    int be = T(info.end);
    int be2;
    if (be != -1 || hend != -1) {
        if (be == -1) be2 = hend;
        else if (hend == -1) be2 = be;
        else be2 = std::min(be, hend);
    } else be2 = end;
    size_t mark = out.size();
    if (be2 > i) block(i, be2, out, ind + 1);
    if (out.size() == mark) out.push_back(pad(ind + 1) + "pass");
    if (info.finally) {
        int fEnd = be2 > i ? be2 : i;
        int k5 = be2;
        while (k5 < end) {
            const Ins& q5 = in[(size_t)k5];
            if (q5.op == "PUSH_EXC_INFO" || q5.op == "RETURN_VALUE" || q5.op == "RERAISE") {
                fEnd = k5;
                break;
            }
            if ((q5.op == "JUMP_BACKWARD" || q5.op == "JUMP_BACKWARD_NO_INTERRUPT") && isLoopHead(loops, q5.target)) {
                fEnd = k5;
                break;
            }
            k5++;
        }
        out.push_back(pad(ind) + "finally:");
        mark = out.size();
        if (fEnd > be2) block(be2, fEnd, out, ind + 1);
        if (out.size() == mark) out.push_back(pad(ind + 1) + "pass");
        next = hend;
        return true;
    }
    next = hend != -1 ? hend : be2;
    return true;
}

}
