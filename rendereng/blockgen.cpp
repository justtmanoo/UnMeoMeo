#include "blockgen.hpp"
#include <cstdlib>
#include "../evalmini/aliasfold.hpp"

namespace unmeo {

RenderNames gRenNames;

BlockGen::BlockGen(const std::vector<Ins>& in, std::vector<char>& sk,
                   std::unordered_map<int, HandlerInfo>& hd, std::vector<ExcEntry> ex,
                   const PyCode* c, const AliasState& a)
    : ins(&in), skip(&sk), handlers(&hd), exctab(std::move(ex)), co(c), hasCarry(false), al(&a) {
    for (size_t k = 0; k < in.size(); k++) tg[(long long)in[k].off] = (int)k;
    for (size_t k = 0; k < in.size(); k++) {
        if (in[k].op == "EXTENDED_ARG") {
            size_t j = k + 1;
            while (j < in.size() && in[j].op == "EXTENDED_ARG") j++;
            if (j < in.size()) canon[(long long)in[k].off] = (long long)in[j].off;
        }
    }
    std::set<int> chainHandlers;
    std::vector<long long> headOrder;
    for (auto& kv : hd) {
        int hIdx = kv.first;
        if (chainHandlers.count(hIdx)) continue;
        std::vector<int> chain;
        chain.push_back(hIdx);
        HandlerInfo* cur = &hd[hIdx];
        while (cur) {
            long long nxtOff = cur->nxt;
            int nxtIdx = T(nxtOff);
            if (nxtIdx != -1 && hd.count(nxtIdx) && std::find(chain.begin(), chain.end(), nxtIdx) == chain.end()) {
                chain.push_back(nxtIdx);
                cur = &hd[nxtIdx];
            } else break;
        }
        for (int c : chain) chainHandlers.insert(c);
        std::vector<ExcEntry> ents;
        for (auto& e : exctab) {
            for (int c : chain) if (in[(size_t)c].off == e.target) { ents.push_back(e); break; }
        }
        if (!ents.empty()) {
            int head = ents[0].start;
            for (auto& e : ents) head = std::min(head, e.start);
            int mx = ents[0].end;
            for (auto& e : ents) mx = std::max(mx, e.end);
            bool onlyCleanup = true;
            for (auto& e : exctab) {
                if ((long long)e.start < (long long)head || (long long)e.start >= (long long)mx) continue;
                if (T(e.target) == chain[0]) continue;
                onlyCleanup = false;
                break;
            }
            if (onlyCleanup && chain.size() == 1 && hd[chain[0]].finally) continue;
            TryHead info;
            info.end = mx;
            info.handler = chain[0];
            info.finally = false;
            for (int c : chain) if (hd[c].finally) info.finally = true;
            tryHeads[(long long)head] = info;
            headOrder.push_back((long long)head);
            int ha = T(head);
            if (ha != -1) {
                while (ha < (int)in.size() && in[(size_t)ha].op == "EXTENDED_ARG") ha++;
                if (ha < (int)in.size() && in[(size_t)ha].off != head && !tryHeads.count((long long)in[(size_t)ha].off)) {
                    tryHeads[(long long)in[(size_t)ha].off] = tryHeads[(long long)head];
                    headOrder.push_back((long long)in[(size_t)ha].off);
                }
            }
        }
    }
    {
        std::map<int, int> realH;
        auto isCleanup = [&](int t) {
            int k = t;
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
        for (auto& e : exctab) {
            int t = T(e.target);
            if (t < 0) continue;
            if (realH.count(t)) continue;
            int cur = t;
            (void)0;
            for (int guard = 0; guard < 16; guard++) {
                if (!isCleanup(cur)) break;
                int nxt = -1;
                for (auto& e2 : exctab) {
                    if (!((long long)e2.start <= (long long)in[(size_t)cur].off
                          && (long long)in[(size_t)cur].off < (long long)e2.end)) continue;
                    int ti = T(e2.target);
                    if (ti < 0 || ti == cur) continue;
                    nxt = ti;
                }
                if (nxt < 0) break;
                cur = nxt;
            }
            realH[t] = cur;
        }
        std::map<int, std::pair<long long, long long>> span;
        for (auto& e : exctab) {
            int t = T(e.target);
            if (t < 0) continue;
            int rh = realH.count(t) ? realH[t] : t;
            auto it2 = span.find(rh);
            if (it2 == span.end()) span[rh] = {(long long)e.start, (long long)e.end};
            else {
                if ((long long)e.start < it2->second.first) it2->second.first = e.start;
                if ((long long)e.end > it2->second.second) it2->second.second = e.end;
            }
        }
        for (auto it2 = tryHeads.begin(); it2 != tryHeads.end();) {
            bool drop = false;
            auto sp = span.find(it2->second.handler);
            if (sp != span.end() && it2->first > sp->second.first && it2->first < sp->second.second) drop = true;
            if (realH.count(it2->second.handler) && realH[it2->second.handler] != it2->second.handler) drop = true;
            if (drop) it2 = tryHeads.erase(it2);
            else ++it2;
        }
        for (auto& sp : span) {
            int rh = sp.first;
            if (!hd.count(rh)) continue;
            long long hs = sp.second.first;
            bool have = false;
            for (auto& kv : tryHeads) if (kv.second.handler == rh) have = true;
            if (have) continue;
            TryHead info;
            info.end = (int)sp.second.second;
            info.handler = rh;
            info.finally = hd[rh].finally;
            tryHeads[hs] = info;
            headOrder.push_back(hs);
        }
    }
    for (auto& kv : tryHeads) h2try[kv.second.handler] = kv.first;
    for (auto& e : exctab) {
        int t = T(e.target);
        if (t < 0 || hd.count(t)) continue;
        if (sk[(size_t)t] || in[(size_t)t].op != "PUSH_EXC_INFO") continue;
        int k = t + 1;
        int reraise = -1;
        bool hasStmt = false;
        bool ok = true;
        while (k < (int)in.size()) {
            if (sk[(size_t)k] || in[(size_t)k].op == "EXTENDED_ARG" || in[(size_t)k].op == "NOT_TAKEN" || in[(size_t)k].op == "NOP") {
                k++;
                continue;
            }
            std::string opn = in[(size_t)k].op;
            if (opn == "RERAISE") {
                reraise = k;
                break;
            }
            if (opn == "CHECK_EXC_MATCH") {
                ok = false;
                break;
            }
            if (opn == "WITH_EXCEPT_START") {
                ok = false;
                break;
            }
            if (opn != "COPY" && opn != "SWAP" && opn != "POP_EXCEPT" && opn != "POP_TOP" && opn != "PUSH_EXC_INFO") hasStmt = true;
            k++;
        }
        if (ok && hasStmt && reraise != -1) finTries[(long long)e.start] = std::make_tuple((long long)e.end, t, reraise);
    }
    (void)headOrder;
}

int BlockGen::T(long long off) const {
    auto it = tg.find(off);
    return it == tg.end() ? -1 : it->second;
}

long long BlockGen::ct(long long off) const {
    auto it = canon.find(off);
    return it == canon.end() ? off : it->second;
}

int BlockGen::jumpOnlyRun(int k, int end) const {
    const std::vector<Ins>& in = *ins;
    while (k < end) {
        const Ins& o = in[(size_t)k];
        if (o.op == "EXTENDED_ARG" || o.op == "NOT_TAKEN" || o.op == "NOP" || o.op == "POP_TOP"
                || o.op == "JUMP_FORWARD" || o.op == "JUMP_BACKWARD" || o.op == "RERAISE"
                || o.op == "COPY" || o.op == "POP_EXCEPT" || o.op == "RESUME" || o.op == "CACHE") {
            k++;
            continue;
        }
        if ((*skip)[(size_t)k]) {
            k++;
            continue;
        }
        return k;
    }
    return end;
}

bool BlockGen::isLoopExit(long long off) const {
    const std::vector<Ins>& in = *ins;
    long long to = ct(off);
    for (auto& lr : loops) {
        long long eo = ct(lr.end);
        if (to == eo) return true;
        if (to > eo) {
            int a = T(eo);
            int b = T(to);
            bool only = a != -1 && b > a;
            for (int q = a; only && q < b; q++) {
                const std::string& qo = in[(size_t)q].op;
                if (qo == "END_FOR" || qo == "POP_TOP" || qo == "POP_ITER" || qo == "NOP" || qo == "NOT_TAKEN"
                        || qo == "EXTENDED_ARG" || qo == "END_SEND") continue;
                only = false;
            }
            if (only) return true;
        }
    }
    return false;
}

std::vector<std::string> indentLines(const std::vector<std::string>& lines, int ind) {
    std::string pad;
    for (int k = 0; k < ind; k++) pad += "    ";
    std::vector<std::string> out;
    for (auto& ln : lines) {
        if (strStrip(ln).empty()) out.push_back(ln);
        else out.push_back(pad + ln);
    }
    return out;
}

std::vector<std::string> elifFold(const std::vector<std::string>& sub, int ind) {
    std::string pad;
    for (int k = 0; k < ind; k++) pad += "    ";
    std::string pad1 = pad + "    ";
    if (sub.empty()) return {pad + "else:", pad1 + "pass"};
    const std::string& first = sub[0];
    if (startsWith(first, (pad1 + "if ").c_str()) || startsWith(first, (pad1 + "elif ").c_str())) {
        std::string head = first.substr(pad1.size());
        std::vector<std::string> out;
        out.push_back(pad + "elif " + head.substr(3));
        for (size_t k = 1; k < sub.size(); k++) {
            const std::string& ln = sub[k];
            if (startsWith(ln, "    ")) out.push_back(ln.substr(4));
            else out.push_back(ln);
        }
        return out;
    }
    std::vector<std::string> out;
    out.push_back(pad + "else:");
    for (auto& l : sub) out.push_back(l);
    return out;
}

}
