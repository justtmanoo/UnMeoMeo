#include "blockgen.hpp"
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
