#include "leglifter.hpp"
#include "legjunk.hpp"
#include "../modfilter/modfilter.hpp"
#include "../opcodemap/instrdecode.hpp"
#include <algorithm>
#include <set>

namespace unmeo {

static const LegOp* opAt(const std::vector<LegOp>& ops, int k) {
    return k >= 0 && k < (int)ops.size() ? &ops[(size_t)k] : nullptr;
}

static std::string joinNames(const std::vector<LegValPtr>& vals) {
    std::string s;
    for (size_t q = 0; q < vals.size(); q++) {
        if (q) s += ", ";
        s += vals[q]->val.s;
    }
    return s;
}

LegValPtr Lifter::renderGenexpr(const std::shared_ptr<PyCode>& code, LegValPtr iterV) {
    std::string target = "_";
    LegValPtr elem;
    std::vector<Ins> ins = decodeInsns(code, code->minor);
    for (auto& x : ins) {
        if ((x.op == "STORE_FAST" || x.op == "STORE_DEREF") && x.nameval != ".0") {
            target = x.nameval;
            break;
        }
    }
    LegFn sub(code);
    Lifter lif(&sub);
    int i = 0;
    int nn = (int)sub.ops.size();
    while (i < nn) {
        const LegOp& o = sub.ops[(size_t)i];
        if (o.opname == "YIELD_VALUE") {
            elem = lif.pop();
            break;
        }
        if (o.opname == "FOR_ITER" || o.opname == "JUMP_BACKWARD" || o.opname == "END_FOR" || o.opname == "RETURN_CONST" || o.opname == "RETURN_VALUE") {
            i++;
            continue;
        }
        lif.step(i, nn, false);
        i++;
    }
    if (!elem) elem = mkVal("raw", Value::makeStr("?"));
    if (looksJunkName(target)) target = "_";
    std::string iterSrc = iterV->src();
    if (iterSrc.size() >= 2 && iterSrc.compare(iterSrc.size() - 2, 2, "()") == 0) iterSrc = iterSrc.substr(0, iterSrc.size() - 2);
    return mkVal("genexpr", Value::makeStr(elem->src() + " for " + target + " in " + iterSrc));
}

static bool endsWithStr(const std::string& s, const std::string& suf) {
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}


long long Lifter::emitFor(int i, const LegOp& o, const LegOp& nxt, int endI, int jb, bool il, LegValPtr it, LegValPtr joinV) {
    bool isComp = false;
    for (int back = std::max(0, i - 4); back < i; back++) {
        if (ops->at((size_t)back).opname == "BUILD_LIST" && ops->at((size_t)back).arg == 0) {
            isComp = true;
            break;
        }
    }
    if (isComp) {
        int hi = endI >= 0 ? endI : std::min(i + 40, n);
        for (int k = i + 2; k < std::min(hi, n); k++) {
            if (ops->at((size_t)k).opname == "LIST_APPEND") { isComp = true; break; }
            isComp = false;
        }
        if (i + 2 >= std::min(hi, n)) isComp = false;
    }
    LegValPtr iterV;
    if (!isComp && !(nxt.opname == "STORE_FAST" || nxt.opname == "STORE_DEREF" || nxt.opname == "STORE_NAME")) {
        const LegOp* after = opAt(*ops, i + 1);
        if (after && (after->opname == "SWAP" || after->opname == "BUILD_LIST" || after->opname == "LIST_APPEND")) {
            int hi = jb ? std::min(jb, n) : std::min(i + 40, n);
            for (int k = i + 1; k < hi; k++) {
                if (ops->at((size_t)k).opname == "LIST_APPEND") { isComp = true; break; }
            }
        }
    }
    std::vector<LegValPtr> unpackTargets;
    if (nxt.opname == "UNPACK_SEQUENCE") {
        int nup = nxt.arg;
        int k = i + 2;
        while (k < n && (int)unpackTargets.size() < nup && (ops->at((size_t)k).opname == "STORE_FAST" || ops->at((size_t)k).opname == "STORE_DEREF"
                || ops->at((size_t)k).opname == "STORE_NAME")) {
            unpackTargets.push_back(mkName(ops->at((size_t)k).argval.s));
            k++;
        }
    }
    std::string target = "_";
    if (unpackTargets.empty() && (nxt.opname == "STORE_FAST" || nxt.opname == "STORE_DEREF" || nxt.opname == "STORE_NAME")) target = nxt.argval.s;
    stack.clear();
    if (it && it->kind != "null" && it->kind != "closures" && it->kind != "code" && it->kind != "lambda_unknown") iterV = it;
    if (!iterV) {
        int gi = i - 1;
        while (gi >= 0 && ops->at((size_t)gi).opname != "GET_ITER") gi--;
        iterV = mkName("?iter");
        if (gi > 0) {
            int w0 = std::max(0, gi - 24);
            Lifter sub(fn);
            sub.visited.clear();
            sub.whileDepth = whileDepth + 1;
            sub.liftDepth = liftDepth + 1;
            if (sub.liftDepth <= 16) {
                sub.lift(w0, gi + 1, false, true);
                if (!sub.stack.empty()) {
                    for (int q = (int)sub.stack.size() - 1; q >= 0; q--) {
                        LegValPtr v = sub.stack[(size_t)q];
                        if (v->kind != "null" && v->kind != "closures" && v->kind != "code") { iterV = v; break; }
                    }
                }
            }
        }
    }
    std::vector<LegStmtPtr> body;
    if (jb >= 0) {
        Lifter sub2(fn);
        sub2.whileDepth = whileDepth + 1;
        sub2.loopEnd = jb;
        sub2.inLoop = true;
        body = sub2.lift(i + 2, jb, false, true);
        std::vector<LegValPtr> leftover = sub2.stack;
        body = cleanStmts(body);
        if (isComp) {
            LegValPtr filt;
            for (auto& s : body) if (s->kind == "if" && s->test && s->body.empty()) filt = s->test;
            if (!filt) {
                int hi = jb >= 0 ? jb : i + 2;
                for (int k = i + 2; k < hi; k++) {
                    const std::string& nm = ops->at((size_t)k).opname;
                    if (nm != "POP_JUMP_IF_TRUE" && nm != "POP_JUMP_IF_FALSE") continue;
                    Lifter sub(fn);
                    sub.liftDepth = liftDepth + 1;
                    int lo = std::max(i + 2, k - 12);
                    sub.lift(lo, k, false, true);
                    if (!sub.stack.empty()) {
                        LegValPtr cand = sub.stack.back();
                        if (cand->kind == "cmp" || cand->kind == "call" || cand->kind == "attr" || cand->kind == "name" || cand->kind == "binop"
                                || cand->kind == "sub" || cand->kind == "subscr") {
                            filt = cand;
                            break;
                        }
                    }
                }
            }
            LegValPtr elem;
            for (int q = (int)leftover.size() - 1; q >= 0; q--) {
                LegValPtr cand = leftover[(size_t)q];
                if (cand->kind == "tuple" && cand->parts.size() == 2 && cand->parts[1]->kind == "binop") { elem = cand; break; }
                if (cand->kind != "null" && cand->kind != "closures" && cand->kind != "code" && cand->kind != "list" && cand->kind != "const") { elem = cand; break; }
            }
            if (!elem) {
                for (int q = (int)body.size() - 1; q >= 0; q--) {
                    LegStmtPtr s = body[(size_t)q];
                    if (s->kind == "expr" && s->value && !isJunkExpr(s->value)) { elem = s->value; break; }
                }
            }
            if (elem) {
                if (elem->kind == "call" && !elem->parts.empty() && elem->parts[0]->kind == "const" && elem->parts[0]->val.tag == 4
                        && elem->parts[0]->val.s.size() == 1 && !elem->args.empty() && elem->args[0]->kind == "listcomp"
                        && elem->args[0]->val.s.find("\xe8\x93\x92\xe9\xbb\xa0\xe7\xaa\xa7") != std::string::npos) {
                    elem = mkConst(elem->parts[0]->val);
                }
                std::string comp = "[" + elem->src() + " for " + target + " in " + iterV->src();
                if (filt) comp += " if " + filt->src();
                comp += "]";
                LegValPtr lc = mkVal("listcomp", Value::makeStr(comp));
                int scan = endI >= 0 ? endI : i + 1;
                std::vector<std::pair<int, std::string>> cands;
                int k = scan;
                while (k < std::min(scan + 16, n)) {
                    const std::string& kop = ops->at((size_t)k).opname;
                    if (kop == "JUMP_FORWARD" || kop == "SWAP" || kop == "POP_TOP" || kop == "COPY" || kop == "END_FOR" || kop == "JUMP_BACKWARD") { k++; continue; }
                    if (kop == "STORE_FAST" || kop == "STORE_DEREF" || kop == "STORE_NAME") {
                        const std::string& nm = ops->at((size_t)k).argval.s;
                        if (nm != target && !looksJunkName(nm)) cands.push_back({k, nm});
                        k++;
                        continue;
                    }
                    break;
                }
                std::pair<int, std::string> pick(-1, "");
                for (auto& c : cands) if (c.second.size() > 2) { pick = c; break; }
                bool nearJoin = false;
                for (int j = std::max(0, i - 25); j < i; j++) {
                    if (ops->at((size_t)j).opname == "LOAD_ATTR" && ops->at((size_t)j).argval.s == "join") { nearJoin = true; break; }
                }
                int callI = -1;
                int k2 = scan;
                while (k2 < std::min(scan + 20, n)) {
                    const std::string& nm2 = ops->at((size_t)k2).opname;
                    if (nm2 == "CALL") { callI = k2; break; }
                    if (nm2 == "STORE_FAST" || nm2 == "STORE_DEREF" || nm2 == "STORE_NAME" || nm2 == "SWAP" || nm2 == "POP_TOP" || nm2 == "COPY"
                            || nm2 == "JUMP_FORWARD" || nm2 == "END_FOR" || nm2 == "JUMP_BACKWARD") { k2++; continue; }
                    break;
                }
                bool shortOnly = !cands.empty();
                for (auto& c : cands) if (c.second.size() > 2) shortOnly = false;
                if (nearJoin || shortOnly) {
                    if (joinV && !joinV->parts.empty()) {
                        std::string varn = !unpackTargets.empty() ? joinNames(unpackTargets) : target;
                        std::string itSrc = iterV ? iterV->src() : std::string("?iter");
                        if (endsWithStr(itSrc, ".items")) itSrc += "()";
                        std::string inner = "[" + elem->src() + " for " + varn + " in " + itSrc;
                        if (filt) inner += " if " + filt->src();
                        inner += "]";
                        LegValPtr nv = mkVal("call", std::string(), std::vector<LegValPtr>{joinV});
                        nv->args = {mkVal("listcomp", Value::makeStr(inner))};
                        push(nv);
                        return callI >= 0 ? callI + 1 : (endI >= 0 ? endI : i + 1);
                    }
                    std::vector<std::string> g = regexGroups("\\[(.*) for _ in '(.*)'\\.join\\]", lc->val.s);
                    if (g.size() == 2) {
                        std::string elem2 = g[0], recv = g[1];
                        std::string varn = !unpackTargets.empty() ? joinNames(unpackTargets) : target;
                        LegValPtr realIt = iterV;
                        for (int back = i - 1; back >= std::max(0, i - 12); back--) {
                            if (ops->at((size_t)back).opname == "GET_ITER") {
                                Lifter subi(fn);
                                subi.liftDepth = liftDepth + 1;
                                subi.lift(std::max(0, back - 8), back, false, true);
                                if (!subi.stack.empty()) realIt = subi.stack.back();
                                break;
                            }
                        }
                        std::string itSrc = realIt ? realIt->src() : iterV->src();
                        if (endsWithStr(itSrc, "()")) itSrc = itSrc.substr(0, itSrc.size() - 2);
                        if (endsWithStr(itSrc, ".items")) itSrc += "()";
                        LegValPtr nv = mkVal("call", std::string(), std::vector<LegValPtr>{mkVal("attr", Value::makeStr("join"), std::vector<LegValPtr>{mkConst(Value::makeStr(recv))})});
                        nv->args = {mkVal("listcomp", Value::makeStr("[" + elem2 + " for " + varn + " in " + itSrc + "]"))};
                        push(nv);
                        return callI >= 0 ? callI + 1 : (endI >= 0 ? endI : i + 1);
                    }
                    push(lc);
                    return callI >= 0 ? callI : (endI >= 0 ? endI : i + 1);
                }
                if (pick.first >= 0) {
                    stmts.push_back(mkAssign({mkName(pick.second)}, lc));
                    return pick.first + 1;
                }
                push(lc);
                return endI >= 0 ? endI : i + 1;
            }
        }
    }
    if (looksJunkName(target)) target = "_";
    std::vector<LegValPtr> tgts = !unpackTargets.empty() ? unpackTargets : std::vector<LegValPtr>{mkName(target)};
    std::set<std::string> tgtNames;
    for (auto& t : tgts) tgtNames.insert(t->val.s);
    if (!body.empty()) {
        std::vector<LegStmtPtr> nb;
        for (auto& bs : body) {
            bool drop = bs->kind == "assign" && !bs->targets.empty() && bs->targets[0]->kind == "name" && tgtNames.count(bs->targets[0]->val.s)
                    && bs->value && bs->value->kind == "const" && bs->value->val.tag == 0;
            if (!drop) nb.push_back(bs);
        }
        body = nb;
    }
    auto s = mkStmt("for");
    s->targets = tgts;
    if (!iterV) iterV = mkName("?iter");
    s->iter = iterV;
    s->body = body;
    stmts.push_back(s);
    return endI >= 0 ? endI : i + 1;
}

}
