#include "stacksim.hpp"
#include <algorithm>
#include <cstdlib>

namespace unmeo {

static std::string argsText(const std::vector<RVal>& args, const AliasState& al) {
    std::string s;
    for (size_t k = 0; k < args.size(); k++) {
        if (k) s += ", ";
        RVal u = rvUnwrap(args[k], al);
        s += u.text;
    }
    return s;
}

int StackSim::handleCall(int i, int end) {
    const std::vector<Ins>& in = *ins;
    const Ins& o = in[(size_t)i];
    const std::string& op = o.op;
    if (op == "CALL") {
        int k = (int)o.arg;
        std::vector<RVal> args;
        for (int q = 0; q < k; q++) args.push_back(pop());
        std::reverse(args.begin(), args.end());
        RVal slot = st.empty() ? RVal::plain("??") : pop();
        RVal fn = st.empty() ? RVal::plain("??") : pop();
        if (isNullText(fn) && !isNullText(slot)) std::swap(fn, slot);
        std::vector<std::string> kwn;
        if (!kwNames.empty()) kwn = parseTupleRepr(kwNames);
        if (fn.isKind("LAM")) {
            push(RVal::of("LAM", fn.text));
        } else if (!kwn.empty() && (size_t)k > kwn.size()) {
            size_t npos = (size_t)k - kwn.size();
            std::string fne = rvText(fn, *al);
            std::string list;
            for (size_t q = 0; q < npos; q++) {
                if (q) list += ", ";
                list += rvText(args[q], *al);
            }
            for (size_t q = 0; q < kwn.size(); q++) {
                if (!list.empty()) list += ", ";
                list += kwn[q] + "=" + rvText(args[npos + q], *al);
            }
            push(RVal::of("CALL", fne + "(" + list + ")"));
        } else if (fn.isKind("CJK") || fn.isKind("EXC")) {
            std::string fnm = fn.text;
            auto it = al->materialized.find(fnm);
            if (it != al->materialized.end()) fnm = it->second;
            push(RVal::of("CALL", fnm + "(" + argsText(args, *al) + ")"));
        } else {
            std::string fne = rvText(fn, *al);
            push(RVal::of("CALL", fne + "(" + argsText(args, *al) + ")"));
        }
        kwNames.clear();
        return i + 1;
    }
    if (op == "CALL_KW") {
        int k = (int)o.arg;
        std::string kwsrc = kwNames;
        if (kwsrc.empty()) kwsrc = rvText(pop(), *al);
        std::vector<RVal> args;
        for (int q = 0; q < k; q++) args.push_back(pop());
        std::reverse(args.begin(), args.end());
        RVal slot = st.empty() ? RVal::plain("??") : pop();
        RVal fn = st.empty() ? RVal::plain("??") : pop();
        if (isNullText(fn) && !isNullText(slot)) std::swap(fn, slot);
        std::vector<std::string> kwn = parseTupleRepr(kwsrc);
        kwNames.clear();
        size_t npos = (size_t)k - kwn.size();
        std::vector<RVal> posArgs(args.begin(), args.begin() + (long)npos);
        std::vector<RVal> kwArgs(args.begin() + (long)npos, args.end());
        if (fn.isKind("LAM")) {
            push(RVal::of("LAM", fn.text));
        } else {
            std::string fne = rvText(fn, *al);
            std::vector<std::string> parts;
            for (auto& a : posArgs) parts.push_back(rvText(a, *al));
            for (size_t q = 0; q < kwn.size() && q < kwArgs.size(); q++) parts.push_back(kwn[q] + "=" + rvText(kwArgs[q], *al));
            std::string argss;
            for (size_t q = 0; q < parts.size(); q++) {
                if (q) argss += ", ";
                argss += parts[q];
            }
            push(RVal::of("CALL", fne + "(" + argss + ")"));
        }
        return i + 1;
    }
    if (op == "CALL_FUNCTION_EX") {
        RVal t1 = st.empty() ? RVal::plain("??") : pop();
        std::string t1u = rvText(t1, *al);
        std::string kwtxt;
        RVal posT, fn;
        if ((t1u.size() >= 2 && t1u.front() == '{' && t1u.back() == '}') || startsWith(t1u, "**")) {
            if (startsWith(t1u, "**")) kwtxt = t1u;
            else {
                std::string inner = strStrip(t1u.substr(1, t1u.size() - 2));
                kwtxt = startsWith(inner, "**") ? inner : "**" + t1u;
            }
            posT = st.empty() ? RVal::plain("??") : pop();
            fn = st.empty() ? RVal::plain("??") : pop();
        } else if (isNullText(t1)) {
            posT = st.empty() ? RVal::plain("??") : pop();
            fn = st.empty() ? RVal::plain("??") : pop();
        } else {
            posT = t1;
            fn = st.empty() ? RVal::plain("??") : pop();
        }
        if (isNullText(fn)) fn = st.empty() ? RVal::plain("??") : pop();
        if (!st.empty() && isNullText(st.back())) pop();
        RVal fne = rvUnwrap(fn, *al);
        std::string fnes = fne.text;
        if (fn.isKind("LAM")) fnes = fn.text;
        std::string pos = rvText(posT, *al);
        std::string argtxt;
        if (!pos.empty() && pos.front() == '(' && pos.back() == ')') {
            argtxt = pos.substr(1, pos.size() - 2);
            if (!strStrip(argtxt).empty()) {
                while (!argtxt.empty() && argtxt.back() == ',') argtxt.pop_back();
                argtxt += ", ";
            }
        } else if (!pos.empty() && pos != "None" && pos != kNullText && pos != "??" && pos != "{}") {
            argtxt = "*" + pos + ", ";
        }
        push(RVal::of("CALL", fnes + "(" + argtxt + kwtxt + ")"));
        return i + 1;
    }
    return i + 1;
}

}
