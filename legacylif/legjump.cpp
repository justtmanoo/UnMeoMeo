#include "leglifter.hpp"
#include "legjunk.hpp"
#include <algorithm>

#include "../rendereng/rencommon.hpp"
namespace unmeo {

int Lifter::zdBody(int off) {
    std::pair<int, int> best(-1, -1);
    for (auto& e : fn->exctab) {
        if (!(e.start <= off && off <= e.end)) continue;
        int ti = fn->idx(e.target);
        if (ti < 0) {
            for (auto& o : fn->ops) {
                if (o.offset >= e.target) { ti = fn->idx(o.offset); break; }
            }
        }
        if (ti < 0) continue;
        int k = ti;
        while (k < std::min(ti + 15, n) && (ops->at((size_t)k).opname == "COPY" || ops->at((size_t)k).opname == "PUSH_EXC_INFO" || ops->at((size_t)k).opname == "SWAP")) k++;
        for (int k2 = k; k2 < std::min(k + 20, n); k2++) {
            const std::string& nm = ops->at((size_t)k).argval.s;
            if (nm == "ZeroDivisionError") {
                for (int m = k; m < std::min(k + 15, n); m++) {
                    if (ops->at((size_t)m).opname == "POP_TOP") {
                        int cand = m + 1;
                        if (cand < n && ops->at((size_t)cand).opname == "POP_TOP") cand++;
                        if (best.first < 0 || e.end < best.first) best = {e.end, cand};
                        break;
                    }
                }
                break;
            }
            if (nm == kJunkExcName || nm.find(kJunkExcName) != std::string::npos) break;
        }
    }
    return best.second;
}

static bool cmpParts2(const LegValPtr& t) { return t && t->kind == "cmp" && t->parts.size() == 2; }

bool Lifter::isJunkIf(LegValPtr test) {
    if (!cmpParts2(test) || test->op != "==") return false;
    LegValPtr l = test->parts[0], r = test->parts[1];
    if (l->kind == "const" && r->kind == "const" && l->val.tag == 4 && r->val.tag == 4) {
        return (l->val.s == "ngocuyen" && r->val.s == "deptrai") || (l->val.s == "deptrai" && r->val.s == "ngocuyen");
    }
    return false;
}

bool Lifter::isArgsGate(LegValPtr test) {
    if (!cmpParts2(test) || test->op != "==") return false;
    for (auto& side : test->parts) {
        if (side->kind == "attr" && side->val.s == "args") return true;
        if (side->kind == "sub" && !side->parts.empty() && side->parts[0]->kind == "attr" && side->parts[0]->val.s == "args") return true;
    }
    return false;
}

bool Lifter::isTrueTest(LegValPtr test) {
    if (!test) return false;
    if (test->kind == "const" && test->val.tag == 1 && test->val.b) return true;
    if (cmpParts2(test) && test->op == "==") {
        LegValPtr l = test->parts[0], r = test->parts[1];
        if (l->kind == "const" && r->kind == "const") {
            bool ok = true;
            if (valEqPython(l->val, r->val, ok) && ok) return true;
        }
        if (isArgsGate(test)) return false;
    }
    if (test->kind == "call" && !test->parts.empty()) {
        LegValPtr f = test->parts[0];
        if (f->kind == "name" && f->val.s.find(kJunkExcName) != std::string::npos) return false;
    }
    return false;
}

int Lifter::followZd(int off) {
    int cur = off;
    std::vector<int> seen;
    for (int q = 0; q < 24; q++) {
        if (std::find(seen.begin(), seen.end(), cur) != seen.end()) return -1;
        seen.push_back(cur);
        int zb = zdBody(cur);
        if (zb < 0) return -1;
        const LegOp& o = ops->at((size_t)zb);
        if (o.opname == "LOAD_GLOBAL") {
            std::string nm = legacyDynName(o.argval.s);
            if (nm == "eval") { cur = o.offset; continue; }
        }
        return zb;
    }
    return -1;
}

bool Lifter::isJunkPj(int idx) {
    const LegOp* nxt = idx + 1 < n ? &ops->at((size_t)idx + 1) : nullptr;
    if (!nxt || nxt->opname != "LOAD_GLOBAL") return false;
    const std::string& nm = nxt->argval.s;
    std::string dn = legacyDynName(nm);
    if (dn == "print" || dn == "input" || dn == "try\xe1\x85\xa0" || dn == "except\xe1\x85\xa0") return false;
    return looksJunkName(nm);
}

long long Lifter::emitBoolIf(LegValPtr test, int bodyStart, int bodyEnd) {
    if (liftDepth > 24) return bodyEnd;
    int bodyEndEff = bodyEnd;
    std::vector<LegStmtPtr> orelse;
    int nxt = bodyEnd;
    if (bodyEnd > 0 && bodyEnd <= n && ops->at((size_t)bodyEnd - 1).opname == "JUMP_FORWARD") {
        const LegOp& jop = ops->at((size_t)bodyEnd - 1);
        int jt = jop.argval.tag == 2 ? fn->idx(jop.argval.i) : -1;
        if (jt > bodyEnd) {
            liftDepth++;
            orelse = lift(bodyEnd, jt);
            liftDepth--;
            orelse = cleanStmts(orelse);
            bodyEndEff = bodyEnd - 1;
            nxt = jt;
        }
    }
    liftDepth++;
    std::vector<LegStmtPtr> body = lift(bodyStart, bodyEndEff);
    liftDepth--;
    body = cleanStmts(body);
    if (!body.empty() || !orelse.empty()) {
        auto s = mkStmt("if");
        s->test = test;
        s->body = body;
        s->orelse = orelse;
        stmts.push_back(s);
    }
    return nxt;
}

long long Lifter::tryChainCmp(const LegOp& o, int i, int ti, LegValPtr test) {
    if (ti <= i + 1) return -1;
    for (int k = i + 1; k < std::min(ti, i + 16); k++) {
        const std::string& nm = ops->at((size_t)k).opname;
        if (nm == "COMPARE_OP" && ops->at((size_t)k).argval.s == test->op) {
            Lifter sub(fn);
            sub.liftDepth = liftDepth + 1;
            sub.lift(i + 1, k, false, true);
            LegValPtr rhs = sub.stack.empty() ? nullptr : sub.stack.back();
            if (!rhs || rhs->kind == "null" || rhs->kind == "closures" || rhs->kind == "code") return -1;
            int tj = -1;
            for (int m = k + 1; m < std::min(k + 4, n); m++) {
                if (startsWith(ops->at((size_t)m).opname, "POP_JUMP")) { tj = m; break; }
            }
            if (tj < 0) return -1;
            const LegOp& tjop = ops->at((size_t)tj);
            int tjt = tjop.argval.tag == 2 ? fn->idx(tjop.argval.i) : -1;
            if (tjt < 0) return -1;
            LegValPtr merged = mkVal("cmp", test->op, std::vector<LegValPtr>{test, rhs});
            int bodyStart = tjt;
            if (ops->at((size_t)tjt).opname == "JUMP_FORWARD") {
                const LegOp& jf = ops->at((size_t)tjt);
                int x = jf.argval.tag == 2 ? fn->idx(jf.argval.i) : -1;
                if (x >= 0) bodyStart = x;
            }
            int bodyEnd = bodyStart;
            for (int m = bodyStart; m < std::min(bodyStart + 80, n); m++) {
                const std::string& opn = ops->at((size_t)m).opname;
                if (opn == "RETURN_VALUE" || opn == "RETURN_CONST") { bodyEnd = m + 1; break; }
                if (opn == "JUMP_BACKWARD" || opn == "JUMP_BACKWARD_NO_INTERRUPT" || opn == "FOR_ITER") { bodyEnd = m; break; }
            }
            if (liftDepth > 24) return ti;
            liftDepth++;
            std::vector<LegStmtPtr> body = lift(bodyStart, bodyEnd);
            liftDepth--;
            body = cleanStmts(body);
            if (!body.empty()) {
                auto s = mkStmt("if");
                s->test = merged;
                s->body = body;
                stmts.push_back(s);
            }
            return bodyEnd;
        }
        if (nm != "LOAD_FAST" && nm != "LOAD_FAST_CHECK" && nm != "LOAD_DEREF" && nm != "LOAD_GLOBAL" && nm != "LOAD_CONST" && nm != "PUSH_NULL"
                && nm != "CALL" && nm != "BINARY_OP" && nm != "SWAP" && nm != "COPY" && nm != "MAKE_FUNCTION") return -1;
    }
    return -1;
}

long long Lifter::handleJump(const LegOp& o, int i, int stopI, bool il) {
    const std::string& op = o.opname;
    LegValPtr test = pop();
    int ti = o.argval.tag == 2 ? fn->idx(o.argval.i) : -1;
    if (ti < 0) ti = stopI;

    if (isJunkIf(test)) return ti;

    if (isArgsGate(test)) return i + 1;

    if (op == "POP_JUMP_IF_FALSE" && test->kind == "cmp" && (test->op == "<" || test->op == "<=" || test->op == ">" || test->op == ">=")) {
        long long chained = tryChainCmp(o, i, ti, test);
        if (chained >= 0) return chained;
    }

    if ((op == "POP_JUMP_IF_FALSE" || op == "POP_JUMP_IF_TRUE") && ti > i + 1) {
        int k = -1;
        for (int kk = i + 2; kk < std::min(std::min(ti + 1, i + 24), n); kk++) {
            const std::string& nm = ops->at((size_t)kk).opname;
            if (nm == "POP_JUMP_IF_FALSE" || nm == "POP_JUMP_IF_TRUE") {
                if (isJunkPj(kk)) continue;
                k = kk;
                break;
            }
            if (nm != "LOAD_FAST" && nm != "LOAD_FAST_CHECK" && nm != "LOAD_DEREF" && nm != "LOAD_GLOBAL" && nm != "LOAD_ATTR" && nm != "LOAD_CONST"
                    && nm != "PUSH_NULL" && nm != "CALL" && nm != "COMPARE_OP" && nm != "CONTAINS_OP" && nm != "BINARY_OP" && nm != "BINARY_SUBSCR"
                    && nm != "SWAP" && nm != "COPY" && nm != "MAKE_FUNCTION" && nm != "UNPACK_SEQUENCE" && nm != "IS_OP") break;
        }
        if (k >= 0) {
            const std::string& kOp = ops->at((size_t)k).opname;
            const LegOp& kop = ops->at((size_t)k);
            int kT = kop.argval.tag == 2 ? fn->idx(kop.argval.i) : -1;
            Lifter sub(fn);
            sub.liftDepth = liftDepth + 1;
            sub.lift(i + 1, k, false, true);
            LegValPtr rhs = sub.stack.empty() ? nullptr : sub.stack.back();
            if (rhs && rhs->kind != "null" && rhs->kind != "closures" && rhs->kind != "code") {
                if (op == "POP_JUMP_IF_FALSE" && kOp == "POP_JUMP_IF_FALSE" && kT == ti)
                    return emitBoolIf(mkVal("boolop", std::string("and"), std::vector<LegValPtr>{test, rhs}), k + 1, ti);
                if (op == "POP_JUMP_IF_TRUE" && kOp == "POP_JUMP_IF_FALSE" && kT > ti)
                    return emitBoolIf(mkVal("boolop", std::string("or"), std::vector<LegValPtr>{test, rhs}), ti, kT);
                if (op == "POP_JUMP_IF_TRUE" && kOp == "POP_JUMP_IF_FALSE" && kT == ti)
                    return emitBoolIf(mkVal("boolop", std::string("or"), std::vector<LegValPtr>{test, rhs}), ti, ti);
            }
        }
    }

    if (test->kind == "cmp" && (test->op == "!=" || test->op == "==")) {
        for (auto& side : test->parts) {
            if (side->kind == "call" && !side->parts.empty()) {
                LegValPtr f = side->parts[0];
                if (f->kind == "name" && (f->val.s == "input" || f->val.s == "except\xe1\x85\xa0")) {
                    if (test->op == "!=") return i + 1;
                    return ti;
                }
            }
        }
    }

    if (op == "POP_JUMP_IF_FALSE" && isTrueTest(test)) return emitWhileTrue(o, i, ti);

    if (op == "POP_JUMP_IF_FALSE" && inLoop && whileDepth <= 8) {
        for (int k = i + 1; k < std::min(n, i + 250); k++) {
            const LegOp& ko = ops->at((size_t)k);
            if (ko.opname == "JUMP_BACKWARD" || ko.opname == "JUMP_BACKWARD_NO_INTERRUPT") {
                int bt = ko.argval.tag == 2 ? fn->idx(ko.argval.i) : -1;
                if (bt == i) return emitWhileTrue(o, i, ti);
                break;
            }
        }
    }

    if (op == "POP_JUMP_IF_FALSE") {
        if (test->kind == "const") {
            if (test->val.tag == 1 && test->val.b) return i + 1;
            if (test->val.tag == 1 && !test->val.b) return ti;
        }
        LegValPtr ie = tryIfexp(o, i, ti, test);
        if (ie) {
            push(ie);
            return ie->nextI;
        }
        return emitIf(o, i, ti, test, false, stopI);
    }

    if (op == "POP_JUMP_IF_TRUE") return emitIf(o, i, ti, test, true, stopI);

    if (op == "POP_JUMP_IF_NONE") return emitIf(o, i, ti, mkVal("cmp", std::string("is not"), std::vector<LegValPtr>{test, mkConst(Value::none())}), false, stopI);

    if (op == "POP_JUMP_IF_NOT_NONE") return emitIf(o, i, ti, mkVal("cmp", std::string("is"), std::vector<LegValPtr>{test, mkConst(Value::none())}), false, stopI);

    return i + 1;
}

}
