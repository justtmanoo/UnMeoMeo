#include "blockgen.hpp"
#include <cstdlib>

namespace unmeo {
static bool isTrivia(const Ins& q) {
    return q.op == "EXTENDED_ARG" || q.op == "NOT_TAKEN" || q.op == "NOP";
}

static bool isExitOp(const std::string& op) {
    return op == "RERAISE" || op == "RETURN_VALUE" || op == "RETURN_CONST" || startsWith(op, "JUMP_");
}

static int epilogueEnd(const std::vector<Ins>& in, const std::vector<char>& sk, int from, int lim) {
    int k = from;
    while (k < lim) {
        const Ins& q = in[(size_t)k];
        if (sk[(size_t)k] || isTrivia(q)) { k++; continue; }
        if (q.op == "SWAP" || q.op == "COPY" || q.op == "POP_EXCEPT" || q.op == "POP_TOP"
                || q.op == "CHECK_EXC_MATCH" || startsWith(q.op, "STORE_") || startsWith(q.op, "DELETE_")
                || (q.op == "LOAD_CONST" && q.constval.isNone())) { k++; continue; }
        if (q.op == "RETURN_VALUE" || q.op == "RETURN_CONST") return k + 1;
        break;
    }
    return from;
}

static int clauseEnd(const std::vector<Ins>& in, const std::vector<char>& sk, int from, int lim) {
    int k = from;
    int depth = 0;
    while (k < lim) {
        const Ins& q = in[(size_t)k];
        if (sk[(size_t)k] || isTrivia(q)) {
            k++;
            continue;
        }
        if (q.op == "PUSH_EXC_INFO") {
            depth++;
            k++;
            continue;
        }
        if (q.op == "POP_EXCEPT") {
            if (depth > 0) {
                depth--;
                k++;
                continue;
            }
            int ee = epilogueEnd(in, sk, k + 1, lim);
            return ee > k + 1 ? ee : k;
        }
        if (depth == 0 && isExitOp(q.op)) return k + 1;
        k++;
    }
    return lim;
}

static int handlerTail(const std::vector<Ins>& in, int from, int lim) {
    int k = from;
    int depth = 0;
    while (k < lim) {
        const Ins& q = in[(size_t)k];
        if (isTrivia(q)) {
            k++;
            continue;
        }
        if (q.op == "PUSH_EXC_INFO") {
            depth++;
            k++;
            continue;
        }
        if (q.op == "POP_EXCEPT") {
            if (depth > 0) depth--;
            k++;
            continue;
        }
        if (q.op == "RERAISE") return k + 1;
        k++;
    }
    return lim;
}

void BlockGen::renderExcept(int i, int end, std::vector<std::string>& out, int ind, int& next) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    HandlerInfo& h = (*handlers)[i];
    int lim = (int)in.size();
    int ce = clauseEnd(in, sk, h.body, lim);
    if (!h2try.count(i) || !emittedTries.count(i)) {
        if (ce > h.body) block(h.body, ce, out, ind);
        next = ce > h.body ? ce : h.body + 1;
        return;
    }
    std::string bind = h.bind.empty() ? "" : " as " + h.bind;
    out.push_back(padIndent(ind) + "except " + h.exc + bind + ":");
    size_t mark = out.size();
    if (ce > h.body) block(h.body, ce, out, ind + 1);
    if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
    next = ce > h.body ? ce : h.body + 1;
}

bool BlockGen::renderTryHead(int i, int end, std::vector<std::string>& out, int ind, int& next) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    int lim = (int)in.size();
    long long off = in[(size_t)i].off;
    auto it = tryHeads.find(off);
    if (it == tryHeads.end()) return false;
    int identity = it->second.handler;
    if (emittedTries.count(identity)) return false;
    emittedTries.insert(identity);
    TryHead info = it->second;
    int hend = info.handler;
    int be = T(info.end);
    int stop;
    if (be != -1 && hend != -1) stop = std::min(be, hend);
    else if (be != -1) stop = be;
    else if (hend != -1) stop = hend;
    else stop = lim;
    if (stop <= i) stop = i + 1;
    if (!(hend != -1 && stop == hend) && !handlers->count(stop)) {
        int ee = epilogueEnd(in, sk, stop, lim);
        if (ee > stop) stop = ee;
    }

    auto cleanupOnlyH = [&](int idx) {
        int k = idx;
        while (k < (int)in.size()) {
            const std::string& op = in[(size_t)k].op;
            if (op == "EXTENDED_ARG" || op == "NOT_TAKEN" || op == "NOP" || op == "SWAP"
                    || op == "POP_TOP" || op == "PUSH_EXC_INFO" || op == "COPY" || op == "POP_EXCEPT") {
                k++;
                continue;
            }
            return op == "RERAISE";
        }
        return false;
    };
    std::vector<int> chain;
    std::set<int> seenChain;
    int c = hend;
    while (c != -1 && !seenChain.count(c) && cleanupOnlyH(c)) {
        long long cov = -1;
        for (auto& e : exctab) {
            if (!((long long)e.start <= (long long)in[(size_t)c].off
                  && (long long)in[(size_t)c].off < (long long)e.end)) continue;
            int ti = T(e.target);
            if (ti < 0 || ti == c) continue;
            cov = ti;
        }
        int ni2 = cov == -1 ? -1 : (int)cov;
        if (ni2 == -1 || seenChain.count(ni2)) break;
        hend = ni2;
        c = ni2;
    }
    while (c != -1 && !seenChain.count(c)) {
        chain.push_back(c);
        seenChain.insert(c);
        long long nxOff = (*handlers)[c].nxt;
        int ni = T(nxOff);
        c = (ni != -1 && handlers->count(ni)) ? ni : -1;
    }
    int chainStop = !chain.empty() ? chain[0] : hend;
    int bodyStop = stop;
    std::vector<std::string> body;
    if (bodyStop > i) block(i, bodyStop, body, ind + 1);

    std::vector<std::string> tail;
    int tailFrom = bodyStop;
    int tailTo = (hend != -1) ? hend : bodyStop;

    std::vector<std::string> clauses;
    for (size_t q = 0; q < chain.size(); q++) {
        HandlerInfo& h = (*handlers)[chain[q]];
        int ce = clauseEnd(in, sk, h.body, lim);
        if (q + 1 < chain.size() && ce > chain[q + 1]) ce = chain[q + 1];
        std::string bind = h.bind.empty() ? "" : " as " + h.bind;
        clauses.push_back(padIndent(ind) + "except " + h.exc + bind + ":");
        size_t mark = clauses.size();
        if (ce > h.body) block(h.body, ce, clauses, ind + 1);
        if (clauses.size() == mark) clauses.push_back(padIndent(ind + 1) + "pass");
    }

    int after = hend != -1 ? handlerTail(in, hend, lim) : bodyStop;
    if (info.finally && tailTo > tailFrom) block(tailFrom, tailTo, tail, ind + 1);
    else if (!info.finally && tailTo > tailFrom) block(tailFrom, tailTo, tail, ind);

    if (body.empty() && clauses.empty() && tail.empty()) {
        emittedTries.erase(identity);
        next = after > bodyStop ? after : bodyStop;
        return true;
    }

    out.push_back(padIndent(ind) + "try:");
    size_t mark = out.size();
    for (auto& l : body) out.push_back(l);
    if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
    if (info.finally) {
        out.push_back(padIndent(ind) + "finally:");
        mark = out.size();
        for (auto& l : tail) out.push_back(l);
        if (out.size() == mark) out.push_back(padIndent(ind + 1) + "pass");
        next = after > bodyStop ? after : bodyStop;
        return true;
    }
    for (auto& l : clauses) out.push_back(l);
    for (auto& l : tail) out.push_back(l);
    next = after > bodyStop ? after : bodyStop;
    (void)chainStop;
    return true;
}

}
