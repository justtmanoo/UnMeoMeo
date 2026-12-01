#include "leglifter.hpp"
#include "legjunk.hpp"
#include <algorithm>
#include <cstring>

namespace unmeo {

static bool containsStr(const std::string& hay, const std::string& needle) {
    return !needle.empty() && hay.find(needle) != std::string::npos;
}

bool legStrConst100(const LegValPtr& v) {
    return v && v->kind == "call" && !v->parts.empty() && v->parts[0]->kind == "name" && v->parts[0]->valIsStr("str")
            && !v->args.empty() && v->args[0]->kind == "const" && v->args[0]->val.tag == 2 && v->args[0]->val.i == 100;
}

static LegValPtr unwrapCallHead(LegValPtr a) {
    while (a && a->kind == "call" && !a->parts.empty()) a = a->parts[0];
    return a;
}

static bool isNameVal(const LegValPtr& v, const std::string& s) {
    return v && v->kind == "name" && v->val.tag == 4 && v->val.s == s;
}

static bool isNoneConst(const LegValPtr& v) {
    return v && v->kind == "const" && v->val.tag == 0;
}

static bool isNoneName(const LegValPtr& v) {
    return isNameVal(v, "None");
}

long long Lifter::step(int i, int stopI, bool il) {
    const LegOp& o = ops->at((size_t)i);
    const std::string& op = o.opname;

    if (op == "PUSH_NULL") {
        if (i + 1 < n && ops->at((size_t)i + 1).opname == "LOAD_GLOBAL") return i + 1;
        push(mkVal("null"));
        return i + 1;
    }

    if (op == "POP_TOP") {
        LegValPtr v = pop();
        if (isJunkExpr(v) || isDummyTuple(v)) return i + 1;
        if (isNoneConst(v)) return i + 1;
        if (v->kind == "name" && looksJunkName(v->val.s)) return i + 1;
        if (v->kind == "call" && !v->parts.empty()) {
            LegValPtr f = v->parts[0];
            bool cls = f->kind == "name" && (containsStr(f->val.s, kJunkExcName)
                    || (legacyAliasState() && legacyAliasState()->classAliases.count(f->val.s)));
            if (cls) return i + 1;
        }
        stmts.push_back(mkExprStmt(v));
        return i + 1;
    }

    if (op == "LOAD_CONST") {
        if (o.argval.isCode()) {
            push(mkVal("code", o.argval));
        } else {
            push(decodeOpConst(o));
        }
        return i + 1;
    }

    if (op == "LOAD_FAST" || op == "LOAD_FAST_CHECK" || op == "LOAD_DEREF" || op == "LOAD_FAST_BORROW") {
        push(mkName(o.argval.s));
        return i + 1;
    }

    if (op == "STORE_FAST" || op == "STORE_DEREF") {
        const std::string& name = o.argval.s;
        LegValPtr v = pop();
        if (looksJunkName(name)) return i + 1;
        if (isJunkExpr(v)) return i + 1;
        if (unpackN && unpackLeft) {
            unpackTargets.push_back(mkName(name));
            unpackLeft--;
            if (unpackLeft == 0) {
                unpackN = 0;
                std::vector<LegValPtr> targets;
                for (auto& t : unpackTargets) targets.push_back(mkName(t->val.s));
                stmts.push_back(mkAssign(targets, unpackVal));
            }
            return i + 1;
        }
        if (v->kind == "binop" && v->inplace && !v->parts.empty() && v->parts[0]->kind == "name" && v->parts[0]->val.s == name) {
            auto s = mkStmt("aug");
            s->targets = {mkName(name)};
            s->value = v->parts[1];
            s->op = v->op;
            stmts.push_back(s);
            return i + 1;
        }
        stmts.push_back(mkAssign({mkName(name)}, v));
        return i + 1;
    }

    if (op == "DELETE_FAST") return i + 1;

    if (op == "STORE_ATTR") {
        LegValPtr obj = pop();
        LegValPtr v = pop();
        const std::string& attr = o.attr;
        if (looksJunkName(attr)) return i + 1;
        if (isJunkExpr(v) || isJunkExpr(obj)) return i + 1;
        stmts.push_back(mkAssign({mkVal("attr", Value::makeStr(attr), {obj})}, v));
        return i + 1;
    }

    if (op == "LOAD_ATTR") {
        LegValPtr obj = pop();
        push(mkVal("attr", Value::makeStr(o.attr), {obj}));
        return i + 1;
    }

    if (op == "LOAD_GLOBAL") {
        if (o.argrepr.find("NULL") != std::string::npos) push(mkVal("null"));
        push(mkName(legacyDynName(o.argval.s)));
        return i + 1;
    }

    if (op == "LOAD_NAME") {
        push(mkName(legacyDynName(o.argval.s)));
        return i + 1;
    }

    if (op == "STORE_NAME" || op == "STORE_GLOBAL") {
        const std::string& name = o.argval.s;
        LegValPtr v = pop();
        if (isRuntimeDrop(name) || looksJunkName(name)) return i + 1;
        if (isJunkExpr(v)) return i + 1;
        stmts.push_back(mkAssign({mkName(name)}, v));
        return i + 1;
    }

    if (op == "DELETE_NAME" || op == "DELETE_GLOBAL") return i + 1;

    if (op == "CALL") {
        int nn = o.arg;
        std::vector<std::pair<std::string, LegValPtr>> kws;
        for (auto& kv : kwDict) {
            kws.push_back(kv);
        }
        kwDict.clear();
        int nPos = nn - (int)kws.size();
        if (nPos < 0) nPos = 0;
        std::vector<LegValPtr> args;
        for (int q = 0; q < nPos; q++) args.push_back(pop());
        std::reverse(args.begin(), args.end());
        while (!stack.empty() && stack.back()->kind == "null") stack.pop_back();
        LegValPtr fnv = pop();
        if (fnv->kind == "null" && !stack.empty()) fnv = pop();
        if (!stack.empty() && stack.back()->kind == "null") pop();
        std::string fnName;
        if (fnv->kind == "name") fnName = fnv->val.s;
        if (!fnName.empty() && containsStr(fnName, kJunkExcName)) return i + 1;
        if (fnv->kind == "call" && !fnv->parts.empty()) {
            LegValPtr f = fnv->parts[0];
            if (f->kind == "name" && containsStr(f->val.s, kJunkExcName)) return i + 1;
        }
        if (args.size() == 1 && legStrConst100(args[0])) return i + 1;
        if (nn == 0 && fnv->kind == "const") {
            push(fnv);
            return i + 1;
        }
        if (fnName == "eval" || (!fnName.empty() && legacyAliasTarget(fnName) == "eval")) {
            LegValPtr arg0 = args.empty() ? nullptr : args[0];
            arg0 = unwrapCallHead(arg0);
            if (arg0 && arg0->kind == "const" && arg0->val.tag == 4 && arg0->val.s == "0/0") {
                int tgt = followZd(o.offset);
                if (tgt >= 0) {
                    if (tgt < n && ops->at((size_t)tgt).opname == "POP_TOP") tgt++;
                    return tgt;
                }
                return i + 1;
            }
        }
        if (nn == 0) {
            if (fnv->kind == "genexpr_pending") {
                LegValPtr it = stack.empty() ? mkName("?") : pop();
                push(renderGenexpr(fnv->val.code, it));
                return i + 1;
            }
            if (!stack.empty() && stack.back()->kind == "genexpr_pending") {
                LegValPtr it = fnv;
                LegValPtr gfn = pop();
                push(renderGenexpr(gfn->val.code, it));
                return i + 1;
            }
        }
        if (fnName == "str" && !args.empty() && args[0]->kind == "const" && args[0]->val.tag == 2 && args[0]->val.i == 100) return i + 1;
        bool isNoneFn = fnv->kind == "null" || isNoneConst(fnv) || isNoneName(fnv);
        if (isNoneFn) {
            while (!args.empty() && (args[0]->kind == "null" || isNoneConst(args[0]) || isNoneName(args[0]))) args.erase(args.begin());
            if (!args.empty()) {
                fnv = args[0];
                args.erase(args.begin());
                fnName = fnv->kind == "name" ? fnv->val.s : std::string();
            }
        }
        if (fnv->kind == "attr" && fnv->val.s == "join" && !args.empty() && args[0]->kind == "genexpr") {
            LegValPtr recv = fnv->parts.empty() ? mkVal("raw", Value::makeStr("''")) : fnv->parts[0];
            push(mkVal("call", std::string(), std::vector<LegValPtr>{mkVal("attr", Value::makeStr("join"), {recv})}));
            stack.back()->args = args;
            return i + 1;
        }
        if (!fnName.empty()) {
            std::string tgt = legacyAliasTarget(fnName);
            if (fnName == "__import__") tgt = "__import__";
            if (tgt == "print") fnv = mkName("print");
            else if (tgt == "input") fnv = mkName("input");
            else if (tgt == "len") fnv = mkName("len");
            else if (tgt == "bytearray") fnv = mkName("bytearray");
            else if (tgt == "__import__") {
                LegValPtr arg0 = args.empty() ? nullptr : args[0];
                arg0 = unwrapCallHead(arg0);
                if (arg0 && arg0->kind == "const" && arg0->val.tag == 4) {
                    push(mkName(arg0->val.s));
                    pendingKws.clear();
                    return i + 1;
                }
                fnv = mkName("__import__");
            } else if (!tgt.empty()) fnv = mkName(tgt);
            else if (legacyAliasState() && legacyAliasState()->materialized.count(fnName)) {
                std::string mt = legacyAliasState()->materialized.at(fnName);
                if (mt == "__import__") {
                    LegValPtr arg0 = args.empty() ? nullptr : args[0];
                    arg0 = unwrapCallHead(arg0);
                    if (arg0 && arg0->kind == "const" && arg0->val.tag == 4) {
                        push(mkName(arg0->val.s));
                        pendingKws.clear();
                        return i + 1;
                    }
                } else {
                    fnv = mkName(mt);
                }
            }
        }
        LegValPtr callv = mkVal("call", std::string(), std::vector<LegValPtr>{fnv});
        callv->args = args;
        callv->kws = kws;
        push(callv);
        pendingKws.clear();
        return i + 1;
    }

    if (op == "KW_NAMES") {
        std::vector<std::string> names;
        if (o.argval.isSeq() && o.argval.seq) for (auto& x : o.argval.seq->items) names.push_back(x.s);
        std::vector<LegValPtr> vals;
        for (size_t q = 0; q < names.size(); q++) vals.push_back(pop());
        std::reverse(vals.begin(), vals.end());
        for (size_t q = 0; q < names.size(); q++) {
            bool found = false;
            for (auto& kv : kwDict) if (kv.first == names[q]) { kv.second = vals[q]; found = true; }
            if (!found) kwDict.push_back({names[q], vals[q]});
        }
        return i + 1;
    }

    return stepTail(i, stopI, il);
}

}
