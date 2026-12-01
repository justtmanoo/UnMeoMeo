#include "machdetect.hpp"
#include "../opcodemap/instrdecode.hpp"
#include <sstream>

namespace unmeo {

std::vector<OpcodeSequence> loadTracebackSequences() {
    std::vector<OpcodeSequence> out;
    std::string all(kTracebackSequences);
    size_t p = 0;
    while (p < all.size()) {
        size_t e = all.find('|', p);
        if (e == std::string::npos) break;
        std::string ent = all.substr(p, e - p);
        p = e + 1;
        size_t c = ent.find(':');
        if (c == std::string::npos) continue;
        OpcodeSequence os;
        os.name = ent.substr(0, c);
        std::istringstream ss(ent.substr(c + 1));
        std::string w;
        while (ss >> w) os.ops.push_back(w);
        out.push_back(os);
    }
    return out;
}

bool isSkippedSeqOp(const std::string& op) {
    return op == "RESUME" || op == "CACHE" || op == "NOP" || op == "NOT_TAKEN" || op == "EXTENDED_ARG";
}

std::vector<std::string> codeOpcodeSequence(const std::shared_ptr<PyCode>& c) {
    std::vector<std::string> s;
    for (auto& x : decodeInsns(c, c->minor)) {
        if (x.op != "CACHE" && !isSkippedSeqOp(x.op)) s.push_back(x.op);
    }
    return s;
}

double bestSequenceMatch(const std::vector<std::string>& s, const std::vector<OpcodeSequence>& std) {
    if (s.empty()) return 0.0;
    double b = 0.0;
    for (auto& ss : std) {
        size_t n = std::min(s.size(), ss.ops.size());
        if (!n) continue;
        size_t mm = 0;
        for (size_t k = 0; k < n; k++) if (s[k] == ss.ops[k]) mm++;
        double r = (double)mm / (double)std::max(s.size(), ss.ops.size());
        if (r > b) b = r;
    }
    return b;
}

std::set<std::string> findMachinerySeeds(const std::shared_ptr<PyCode>& module) {
    std::set<std::string> seeds;
    std::vector<OpcodeSequence> std = loadTracebackSequences();
    std::vector<std::pair<std::string, std::shared_ptr<PyCode>>> tops;
    std::set<std::string> seen;
    for (auto& k : module->consts) {
        if (!k.isCode()) continue;
        std::string qn = k.code->name;
        if (qn.find('.') != std::string::npos || qn.find('<') != std::string::npos) continue;
        if (seen.count(qn)) continue;
        seen.insert(qn);
        tops.push_back({qn, k.code});
    }
    for (auto& pr : tops) {
        if (bestSequenceMatch(codeOpcodeSequence(pr.second), std) >= 0.85) seeds.insert(pr.first);
    }
    return seeds;
}

}
