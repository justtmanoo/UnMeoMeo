#include "stacksim.hpp"
#include "../evalmini/lambdadecode.hpp"
#include <cstdio>
#include <cstdlib>

namespace unmeo {

static Value lambdaVal(const std::shared_ptr<PyCode>& c, const AliasState& al) {
    Value v = decodeLambda(c, 0, const_cast<AliasState*>(&al));
    if (!isJunkValue(v)) return v;
    EvalEnv env;
    env.aliases = const_cast<AliasState*>(&al);
    for (auto& kv : al.globalValues) env.global()[kv.first] = kv.second;
    EvalResult r = evalStatic(c, {}, env);
    if (!r.ok) return makeJunk();
    return r.val;
}

static std::vector<std::string> splitNames(const std::string& ar) {
    std::vector<std::string> out;
    size_t p = 0;
    while (p <= ar.size()) {
        size_t c = ar.find(',', p);
        std::string piece = (c == std::string::npos) ? ar.substr(p) : ar.substr(p, c - p);
        size_t a = piece.find_first_not_of(' ');
        size_t b = piece.find_last_not_of(' ');
        if (a != std::string::npos) out.push_back(piece.substr(a, b - a + 1));
        if (c == std::string::npos) break;
        p = c + 1;
    }
    return out;
}

int StackSim::handleLoad(int i, int end) {
    const std::vector<Ins>& in = *ins;
    const Ins& o = in[(size_t)i];
    const std::string& op = o.op;
    const std::string& ar = o.argrepr;
    if (op == "LOAD_CONST") {
        const Value& av = o.constval;
        if (av.isCode() && av.code->name == "<lambda>") {
            Value v = lambdaVal(av.code, *al);
            std::string lit = isJunkValue(v) ? "None" : rvLit(v);
            push(RVal::of("LAM", lit));
            return i + 1;
        }
        if (av.isCode() && (av.code->name == "<genexpr>" || av.code->name == "<listcomp>" || av.code->name == "<setcomp>")) {
            int j3 = i + 1;
            while (j3 < end && (in[(size_t)j3].op == "MAKE_FUNCTION" || in[(size_t)j3].op == "EXTENDED_ARG"
                                || in[(size_t)j3].op == "NOT_TAKEN" || in[(size_t)j3].op == "NOP"
                                || in[(size_t)j3].op == "COPY_FREE_VARS")) j3++;
            int gi3 = -1;
            if (j3 < end && in[(size_t)j3].op == "GET_ITER") gi3 = j3;
            else {
                int g2 = j3;
                while (g2 < end && in[(size_t)g2].op != "GET_ITER") g2++;
                if (g2 < end) gi3 = g2;
            }
            std::string exprG;
            std::vector<GenClause> clausesG;
            bool okG = gi3 != -1 && renderGenexpr(av.code, *al, exprG, clausesG);
            if (gi3 != -1 && okG) {
                std::string itvG = backExpr(in, *skip, gi3, *al);
                std::string partsG;
                for (auto& cl : clausesG) {
                    partsG += " for " + joinNames(cl.vars) + " in " + (cl.hasIter ? cl.iter : itvG);
                }
                std::string genG = exprG + " " + strStrip(partsG);
                if (av.code->name == "<genexpr>") push(RVal::of("VAL", "(" + genG + ")"));
                else if (av.code->name == "<setcomp>") push(RVal::of("VAL", "{" + genG + "}"));
                else push(RVal::of("VAL", "[" + genG + "]"));
                int c3 = gi3 + 1;
                while (c3 < end && in[(size_t)c3].op != "CALL") c3++;
                return (c3 < end) ? c3 + 1 : gi3 + 1;
            }
            push(RVal::of("VAL", "??" + av.code->name));
            return i + 1;
        }
        if (av.tag == 4) {
            push(RVal::plain(pyReprStr(av.s)));
            return i + 1;
        }
        std::string lit = rvLit(av);
        push(RVal::plain(lit.empty() ? "None" : lit));
        return i + 1;
    }
    if (op == "LOAD_FAST_LOAD_FAST") {
        for (auto& nmm : splitNames(ar)) {
            std::string nm = rn(nmm);
            if (isCjkText(nm)) push(RVal::of("CJK", nm));
            else push(RVal::plain(nm));
        }
        return i + 1;
    }
    if (op == "LOAD_FAST_BORROW_LOAD_FAST_BORROW") {
        for (auto& nmm : splitNames(ar)) push(RVal::plain(rn(nmm)));
        return i + 1;
    }
    std::string nm = rn(o.nameval);
    if (isCjkText(nm)) {
        if (al->classAliases.count(nm)) push(RVal::of("EXC", nm));
        else push(RVal::of("CJK", nm));
    } else {
        auto it = al->materialized.find(nm);
        push(RVal::plain(it != al->materialized.end() ? it->second : nm));
    }
    if ((op == "LOAD_GLOBAL") && !ar.empty() && ar.find("NULL") != std::string::npos && ar.find("self") == std::string::npos) {
        push(RVal::plain(kNullText));
    }
    return i + 1;
}

}
