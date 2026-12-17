#include "stacksim.hpp"
#include <cstdlib>
#include "../evalmini/lambdadecode.hpp"

namespace unmeo {
int StackSim::handleLoad(int i, int end) {
    const std::vector<Ins>& in = *ins;
    const Ins& o = in[(size_t)i];
    const std::string& op = o.op;
    const std::string& ar = o.argrepr;
    if (op == "LOAD_CONST") {
        const Value& av = o.constval;
        if (av.isCode() && av.code->name == "<lambda>") {
            Value v = lambdaValueOf(av.code, *al);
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
        std::vector<std::string> nsplit;
        splitCommaTrim(ar, nsplit);
        for (auto& nmm : nsplit) {
            std::string nm = rn(nmm);
            if (isCjkText(nm)) push(RVal::of("CJK", nm));
            else push(RVal::plain(nm));
        }
        return i + 1;
    }
    if (op == "LOAD_FAST_BORROW_LOAD_FAST_BORROW") {
        std::vector<std::string> nsplit2;
        splitCommaTrim(ar, nsplit2);
        for (auto& nmm : nsplit2) push(RVal::plain(rn(nmm)));
        return i + 1;
    }
    std::string nm = rn(o.nameval);
    bool pushNull = (op == "LOAD_GLOBAL") && !ar.empty() && ar.find("NULL") != std::string::npos && ar.find("self") == std::string::npos;
    if (pushNull) push(RVal::plain(kNullText));
    auto mit = al->materialized.find(nm);
    if (mit != al->materialized.end() && !isCjkText(mit->second)) {
        push(RVal::plain(mit->second));
        return i + 1;
    }
    if (isCjkText(nm)) {
        if (al->classAliases.count(nm)) push(RVal::of("EXC", nm));
        else push(RVal::of("CJK", nm));
    } else {
        push(RVal::plain(nm));
    }
    return i + 1;
}

}
