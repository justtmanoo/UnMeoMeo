#include "blockgen.hpp"
#include "../evalmini/lambdadecode.hpp"

namespace unmeo {

static std::string pad(int ind) {
    std::string s;
    for (int k = 0; k < ind; k++) s += "    ";
    return s;
}

static Value lambdaValOf(const std::shared_ptr<PyCode>& c, const AliasState& al) {
    Value v = decodeLambda(c, 0, const_cast<AliasState*>(&al));
    if (!isJunkValue(v)) return v;
    EvalEnv env;
    env.aliases = const_cast<AliasState*>(&al);
    for (auto& kv : al.globalValues) env.global()[kv.first] = kv.second;
    EvalResult r = evalStatic(c, {}, env);
    if (!r.ok) return makeJunk();
    return r.val;
}

int BlockGen::linearSegment(int i, int end, std::vector<std::string>& out, int ind) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    StackSim r(this, in, sk, *al, ind, true, 0);
    if (hasCarry) {
        r.st = neCarry;
        hasCarry = false;
    }
    int j = i;
    while (j < end) {
        if (sk[(size_t)j]) {
            j++;
            continue;
        }
        const Ins& o2 = in[(size_t)j];
        if (j > i && startsWith(o2.op, "POP_JUMP_IF")) break;
        if (j > i && o2.op == "GET_ITER") {
            int k2 = j + 1;
            while (k2 < end && (in[(size_t)k2].op == "EXTENDED_ARG" || in[(size_t)k2].op == "NOT_TAKEN" || in[(size_t)k2].op == "NOP")) k2++;
            if (k2 < end && in[(size_t)k2].op == "FOR_ITER") break;
        }
        if (j > i && o2.op == "LOAD_CONST" && o2.constval.isCode()) {
            if (o2.constval.code->name != "<lambda>") break;
            if (lambdaValOf(o2.constval.code, *al).tag == 1 && lambdaValOf(o2.constval.code, *al).b) break;
        }
        if (o2.op == "LOAD_BUILD_CLASS") break;
        if (j > i && o2.op == "RETURN_VALUE") {
            j++;
            break;
        }
        if (o2.op == "LOAD_CONST" && o2.constval.isNone() && j + 1 < end
                && (in[(size_t)j + 1].op == "RETURN_VALUE" || in[(size_t)j + 1].op == "RETURN_CONST")) {
            int k9 = j + 2;
            while (k9 < end && (in[(size_t)k9].op == "EXTENDED_ARG" || in[(size_t)k9].op == "NOT_TAKEN" || in[(size_t)k9].op == "NOP")) k9++;
            if (k9 < end && in[(size_t)k9].op == "PUSH_EXC_INFO" && handlers->count(k9)) {
                bool em = h2try.count(k9) && emittedTries.count(k9);
                if (!em) break;
            }
        }
        if (j > i && o2.op == "PUSH_EXC_INFO") break;
        if (j > i && finTries.count(o2.off)) break;
        bool isHead = false, isExit = false;
        for (auto& lr : loops) if (ct(o2.target) == lr.head) isHead = true;
        for (auto& lr : loops) if (ct(o2.target) == lr.end) isExit = true;
        if (j > i && o2.op == "JUMP_BACKWARD" && !loops.empty() && isHead) break;
        if (j > i && o2.op == "JUMP_FORWARD" && !loops.empty() && isExit) break;
        j++;
    }
    int wi = withStatement(i, j, end, out, ind);
    if (wi != -1) return wi;
    int stop = r.run(i, j);
    for (auto& l : r.out) out.push_back(l);
    if (stop > j && !r.st.empty()) {
        neCarry = r.st;
        hasCarry = true;
    }
    return std::max(j, stop);
}

int BlockGen::withStatement(int i, int j, int end, std::vector<std::string>& out, int ind) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    int wpt = -1, wcp = -1;
    int kk = i;
    while (kk < j) {
        if (sk[(size_t)kk] || in[(size_t)kk].op == "EXTENDED_ARG" || in[(size_t)kk].op == "NOT_TAKEN" || in[(size_t)kk].op == "NOP") {
            kk++;
            continue;
        }
        const Ins& o3 = in[(size_t)kk];
        if (o3.op == "COPY" && o3.arg == 1) {
            int k4 = kk + 1;
            int sls = 0;
            int c0 = -1, pt = -1;
            while (k4 < j && k4 < kk + 24) {
                const Ins& q3 = in[(size_t)k4];
                if (sk[(size_t)k4] || q3.op == "EXTENDED_ARG" || q3.op == "NOT_TAKEN" || q3.op == "NOP" || q3.op == "SWAP" || q3.op == "COPY") {
                    k4++;
                    continue;
                }
                if (q3.op == "LOAD_SPECIAL") {
                    sls++;
                    k4++;
                    continue;
                }
                if (q3.op == "CALL" && q3.arg == 0 && sls >= 1) {
                    int k5 = k4 + 1;
                    while (k5 < j && (sk[(size_t)k5] || in[(size_t)k5].op == "EXTENDED_ARG" || in[(size_t)k5].op == "NOT_TAKEN" || in[(size_t)k5].op == "NOP")) k5++;
                    if (k5 < j && in[(size_t)k5].op == "POP_TOP") {
                        c0 = k4;
                        pt = k5;
                    }
                    break;
                }
                break;
            }
            if (pt != -1) {
                wcp = kk;
                wpt = pt;
                break;
            }
        }
        kk++;
    }
    if (wpt == -1) return -1;
    long long hdrOff = in[(size_t)wcp].off;
    bool tabOk = false;
    for (auto& et : exctab) {
        if (!(et.start <= hdrOff && hdrOff < et.end)) continue;
        int kx = T(et.target);
        if (kx != -1) {
            int k0 = kx;
            while (k0 > 0 && in[(size_t)k0].off > et.target - 120) k0--;
            while (k0 < (int)in.size() && in[(size_t)k0].off < et.target + 400) {
                if (in[(size_t)k0].op == "WITH_EXCEPT_START") {
                    tabOk = true;
                    break;
                }
                k0++;
            }
        }
        break;
    }
    int ex = -1, exs = -1;
    if (tabOk) {
        int k4 = wpt + 1;
        int nex = 0;
        int nst = -1;
        while (k4 < end) {
            const Ins& q3 = in[(size_t)k4];
            if (sk[(size_t)k4] || q3.op == "EXTENDED_ARG" || q3.op == "NOT_TAKEN" || q3.op == "NOP") {
                k4++;
                continue;
            }
            if (q3.op == "LOAD_CONST" && q3.constval.isNone()) {
                if (nex == 0) nst = k4;
                nex++;
                k4++;
                continue;
            }
            if (q3.op == "CALL" && q3.arg == 3 && nex >= 3) {
                int k5 = k4 + 1;
                while (k5 < end && (sk[(size_t)k5] || in[(size_t)k5].op == "EXTENDED_ARG" || in[(size_t)k5].op == "NOT_TAKEN" || in[(size_t)k5].op == "NOP")) k5++;
                if (k5 < end && in[(size_t)k5].op == "POP_TOP") {
                    ex = k5;
                    exs = nst;
                }
                break;
            }
            nex = 0;
            nst = -1;
            k4++;
        }
    }
    if (ex == -1) return -1;
    int cmStart = condStart(in, sk, wcp);
    if (cmStart == -1 || !(i <= cmStart && cmStart <= wcp)) cmStart = i;
    if (cmStart > i) block(i, cmStart, out, ind);
    std::string cm = "??";
    try {
        StackSim rr(this, in, sk, *al, ind);
        rr.run(cmStart, wcp);
        if (!rr.st.empty()) cm = rvText(rr.st.back(), *al);
    } catch (...) {
        cm = "??";
    }
    out.push_back(pad(ind) + "with " + cm + ":");
    size_t mark = out.size();
    block(wpt + 1, exs, out, ind + 1);
    if (out.size() == mark) out.push_back(pad(ind + 1) + "pass");
    return ex + 1;
}

}
