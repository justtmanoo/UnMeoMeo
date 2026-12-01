#include "blockgen.hpp"
#include <cstdio>
#include <cstdlib>
#include <algorithm>

namespace unmeo {

StackSim::StackSim(BlockGen* g, const std::vector<Ins>& in, std::vector<char>& sk,
                   const AliasState& a, int indent, bool comprehension, int depth)
    : gen(g), ins(&in), skip(&sk), ind(indent), comp(comprehension), xd(depth),
      hasLast(false), pendingActive(false), pendingCount(0), retSeen(false), al(&a), ci(0) {
    for (size_t k = 0; k < in.size(); k++) tg[(long long)in[k].off] = (int)k;
}

StackSim StackSim::bare(const std::vector<Ins>& in, std::vector<char>& sk,
                        const AliasState& a, bool comprehension, int depth) {
    return StackSim(nullptr, in, sk, a, 0, comprehension, depth);
}

void StackSim::emit(const std::string& s) {
    std::string line;
    for (int k = 0; k < ind; k++) line += "    ";
    out.push_back(line + s);
}

RVal StackSim::pop() {
    if (st.empty()) return RVal::plain("??");
    RVal v = st.back();
    st.pop_back();
    return v;
}

void StackSim::push(const RVal& v) {
    RVal c = v;
    st.push_back(c);
    last = c;
    hasLast = true;
}

std::string StackSim::rn(const std::string& nm) const {
    if (gRenNames.active && nm == gRenNames.selfOrig) return "self";
    return nm;
}

}
