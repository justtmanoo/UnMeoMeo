#include "leglifter.hpp"
#include "legjunk.hpp"
#include "../rendereng/rencommon.hpp"
#include <algorithm>

namespace unmeo {

long long Lifter::emitWhileTrue(const LegOp& o, int i, int ti) {
    if (whileDepth > 8) return ti;
    int bodyEnd = ti;
    int jbI = -1;
    int hdrOff = ops->at((size_t)i).offset;
    for (int k = i + 1; k < std::min(n, i + 400); k++) {
        const LegOp& ko = ops->at((size_t)k);
        if (ko.opname == "JUMP_BACKWARD" || ko.opname == "JUMP_BACKWARD_NO_INTERRUPT") {
            int t = ko.argval.tag == 2 ? fn->idx(ko.argval.i) : -1;
            if (t >= 0 && ops->at((size_t)t).offset == hdrOff) { jbI = k; break; }
        }
    }
    if (jbI >= 0) bodyEnd = jbI;

    std::vector<int> zdStarts;
    int searchEnd = jbI >= 0 ? bodyEnd : ti;
    for (int k = i + 1; k < std::min(searchEnd, n); k++) {
        if (ops->at((size_t)k).opname != "CALL") continue;
        bool isEval = false;
        for (int m = std::max(0, k - 6); m < k; m++) {
            if (ops->at((size_t)m).opname == "LOAD_GLOBAL" && legacyDynName(ops->at((size_t)m).argval.s) == "eval") isEval = true;
        }
        if (!isEval) continue;
        int zb = followZd(ops->at((size_t)k).offset);
        if (zb >= 0) {
            if (ops->at((size_t)zb).opname == "POP_TOP") zb++;
            if (std::find(zdStarts.begin(), zdStarts.end(), zb) == zdStarts.end()) zdStarts.push_back(zb);
        }
    }

    LegValPtr test = stack.empty() ? nullptr : stack.back();
    bool alwaysTrue = test && (isTrueTest(test) || isArgsGate(test));

    if (!zdStarts.empty()) {
        int savedLe = loopEnd, savedWd = whileDepth;
        bool savedIl = inLoop;
        loopEnd = bodyEnd;
        inLoop = true;
        whileDepth++;
        std::vector<LegStmtPtr> body;
        for (size_t q = 0; q < zdStarts.size(); q++) {
            int stop = q + 1 < zdStarts.size() ? zdStarts[q + 1] : bodyEnd;
            Lifter sub(fn);
            sub.loopEnd = bodyEnd;
            sub.inLoop = true;
            sub.whileDepth = whileDepth;
            std::vector<LegStmtPtr> part = sub.lift(zdStarts[q], stop, true);
            body.insert(body.end(), part.begin(), part.end());
        }
        loopEnd = savedLe;
        inLoop = savedIl;
        whileDepth = savedWd;
        body = cleanStmts(body);
        if (alwaysTrue) {
            stmts.insert(stmts.end(), body.begin(), body.end());
        } else if (!body.empty()) {
            auto s = mkStmt("while");
            s->test = mkConst(Value::makeBool(true));
            s->body = body;
            stmts.push_back(s);
        }
        return ti;
    }

    int bodyStart = i + 1;
    int savedLe = loopEnd, savedWd = whileDepth;
    bool savedIl = inLoop;
    loopEnd = bodyEnd;
    inLoop = true;
    whileDepth++;
    Lifter sub(fn);
    sub.loopEnd = bodyEnd;
    sub.inLoop = true;
    sub.whileDepth = whileDepth;
    std::vector<LegStmtPtr> body = sub.lift(bodyStart, bodyEnd, true);
    loopEnd = savedLe;
    inLoop = savedIl;
    whileDepth = savedWd;
    body = cleanStmts(body);
    if (!body.empty()) {
        auto s = mkStmt("while");
        s->test = mkConst(Value::makeBool(true));
        s->body = body;
        stmts.push_back(s);
    }
    return ti;
}

LegValPtr Lifter::tryIfexp(const LegOp& o, int i, int ti, LegValPtr test) {
    if (ti <= i + 1 || ti > n) return nullptr;
    if (ops->at((size_t)ti - 1).opname != "JUMP_FORWARD") return nullptr;
    const LegOp& jf = ops->at((size_t)ti - 1);
    int meet = jf.argval.tag == 2 ? fn->idx(jf.argval.i) : -1;
    if (meet <= ti) return nullptr;
    Lifter subT(fn);
    subT.lift(i + 1, ti - 1, false, true);
    LegValPtr thenV = subT.stack.empty() ? nullptr : subT.stack.back();
    if (!thenV || thenV->kind == "null" || thenV->kind == "closures") return nullptr;
    Lifter subE(fn);
    subE.lift(ti, meet, false, true);
    LegValPtr elseV = subE.stack.empty() ? nullptr : subE.stack.back();
    if (!elseV || elseV->kind == "null" || elseV->kind == "closures") return nullptr;
    LegValPtr v = mkVal("ifexp", std::string(), std::vector<LegValPtr>{thenV, test, elseV});
    v->nextI = meet;
    return v;
}

long long Lifter::emitIf(const LegOp& o, int i, int ti, LegValPtr test, bool negate, int stopI) {
    if (liftDepth > 24) return ti;
    int bodyEnd = ti;
    int elseStart = -1;
    bool breakAfterThen = false;
    if (ti > 0 && ti <= n && ops->at((size_t)ti - 1).opname == "JUMP_FORWARD") {
        const LegOp& jf = ops->at((size_t)ti - 1);
        int jtI = jf.argval.tag == 2 ? fn->idx(jf.argval.i) : -1;
        if (inLoop && loopEnd >= 0 && jtI >= 0 && jtI >= loopEnd) {
            breakAfterThen = true;
            bodyEnd = ti - 1;
        } else {
            elseStart = ti;
            bodyEnd = ti - 1;
        }
    }
    if (ti > 0 && ti <= n && (ops->at((size_t)ti - 1).opname == "RETURN_VALUE" || ops->at((size_t)ti - 1).opname == "RETURN_CONST") && !breakAfterThen) bodyEnd = ti;
    liftDepth++;
    std::vector<LegStmtPtr> body = lift(i + 1, bodyEnd);
    liftDepth--;
    std::vector<LegStmtPtr> orelse;
    int nxt = ti;
    if (breakAfterThen) {
        if (!body.empty() && body.back()->kind != "break") body.push_back(mkStmt("break"));
        else if (body.empty()) body.push_back(mkStmt("break"));
        orelse = lift(ti, loopEnd >= 0 ? loopEnd : ti);
        nxt = loopEnd >= 0 ? loopEnd : ti;
    } else if (elseStart >= 0) {
        const LegOp& jf = ops->at((size_t)ti - 1);
        int jtI = jf.argval.tag == 2 ? fn->idx(jf.argval.i) : -1;
        liftDepth++;
        orelse = lift(ti, jtI >= 0 ? jtI : stopI);
        liftDepth--;
        nxt = jtI >= 0 ? jtI : stopI;
    }
    if (negate) test = mkVal("not", std::string(), std::vector<LegValPtr>{test});
    body = cleanStmts(body);
    orelse = cleanStmts(orelse);
    if (!body.empty() || !orelse.empty()) {
        auto s = mkStmt("if");
        s->test = test;
        s->body = body;
        s->orelse = orelse;
        stmts.push_back(s);
    }
    return nxt;
}

}
