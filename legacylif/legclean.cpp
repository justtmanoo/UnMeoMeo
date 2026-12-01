#include "leglifter.hpp"
#include "legjunk.hpp"
#include "../rendereng/rencommon.hpp"
#include <algorithm>
#include <set>

namespace unmeo {

static bool isNoneConst(const LegValPtr& v) { return v && v->kind == "const" && v->val.tag == 0; }

static bool isPrintCall(const LegValPtr& v) {
    return v && v->kind == "call" && !v->parts.empty() && v->parts[0]->kind == "name" && v->parts[0]->val.s == "print";
}

static bool sameVal(const LegValPtr& a, const LegValPtr& b) {
    std::string x = a ? a->src() : "None", y = b ? b->src() : "None";
    return x == y;
}

std::vector<LegStmtPtr> cleanStmts(std::vector<LegStmtPtr> stmts) {
    std::vector<LegStmtPtr> out;
    for (auto& s : stmts) {
        if (s->kind == "if" || s->kind == "while" || s->kind == "for" || s->kind == "with" || s->kind == "try") {
            s->body = cleanStmts(s->body);
            if (!s->orelse.empty()) s->orelse = cleanStmts(s->orelse);
            if (s->kind == "if" && s->test && s->test->kind == "cmp" && s->test->op == "==" && s->test->parts.size() == 2) {
                LegValPtr l = s->test->parts[0], r = s->test->parts[1];
                if (l->kind == "const" && r->kind == "const" && l->val.tag == 4 && r->val.tag == 4
                        && ((l->val.s == "ngocuyen" && r->val.s == "deptrai") || (l->val.s == "deptrai" && r->val.s == "ngocuyen"))) continue;
            }
            if (s->kind == "if" && s->body.empty() && !s->orelse.empty()) {
                s->test = mkVal("not", std::string(), std::vector<LegValPtr>{s->test});
                s->body = s->orelse;
                s->orelse.clear();
            }
            if ((s->kind == "if" || s->kind == "while" || s->kind == "for") && s->body.empty()) continue;
            out.push_back(s);
            continue;
        }
        if (s->kind == "expr") {
            LegValPtr v = s->value;
            if (!v || isJunkExpr(v) || isDummyTuple(v)) continue;
            if (isNoneConst(v)) continue;
            if (v->kind == "name" && (looksJunkName(v->val.s) || v->val.s == "_iter" || v->val.s == "None")) continue;
            if (v->kind == "call" && v->parts.empty()) continue;
            if (v->kind == "call" && !v->parts.empty()) {
                LegValPtr f = v->parts[0];
                if (f->kind == "name" && (f->val.s == "None" || f->val.s == "eval" || f->val.s == kJunkExcName)) continue;
                if (isNoneConst(f)) continue;
            }
            if ((v->kind == "raw" || v->kind == "unop")) {
                std::string t = v->kind == "raw" ? v->val.s : v->op;
                if (t == "SWAP" || t == "COPY" || t == "POP_EXCEPT" || t == "RERAISE") continue;
            }
            if (v->kind == "raw" && (startsWith(v->val.s, "SWAP") || startsWith(v->val.s, "COPY"))) continue;
        }
        if (s->kind == "assign") {
            LegValPtr t = s->targets.empty() ? nullptr : s->targets[0];
            if (!t) continue;
            bool valIsNone = isNoneConst(s->value);
            bool prevIsFor = !out.empty() && out.back()->kind == "for";
            if (t->kind == "name" && valIsNone && prevIsFor) {
                bool shadow = false;
                for (auto& tt : out.back()->targets) if (tt->val.s == t->val.s) shadow = true;
                if (shadow) continue;
            }
            if (t->kind == "name" && valIsNone && prevIsFor) continue;
            if (t->kind == "name" && valIsNone && !out.empty() && out.back()->kind == "assign" && out.back()->value
                    && out.back()->value->kind == "listcomp" && out.back()->value->val.s.find("for " + t->val.s + " ") != std::string::npos) continue;
            if (t->kind == "name" && (t->val.s == "n" || t->val.s == "v" || t->val.s == "_iter") && s->value
                    && (isNoneConst(s->value) || (s->value->kind == "call" && s->value->parts.empty()))) continue;
            if (t->kind == "name" && s->value && !out.empty() && out.back()->kind == "assign" && !out.back()->targets.empty()
                    && out.back()->targets[0]->kind == "name" && out.back()->targets[0]->val.s == t->val.s) out.pop_back();
            if (t->kind == "name" && (looksJunkName(t->val.s) || isRuntimeDrop(t->val.s))) continue;
            if (t->kind == "name" && t->val.s == "c" && s->value && (isNoneConst(s->value) || (s->value->kind == "name" && s->value->val.s == "None"))) continue;
            if (t->kind == "attr" && looksJunkName(t->val.s)) continue;
            if (isJunkExpr(s->value) || isDummyTuple(s->value)) continue;
            if (s->value && s->value->kind == "name" && s->value->val.s == "_iter") continue;
            if (s->targets.size() > 1 && s->value && s->value->kind == "name" && s->targets[0]->val.s == s->value->val.s) continue;
            if (s->value && isNoneConst(s->value) && t->kind == "name" && t->val.s == "e") continue;
        }
        if (s->kind == "aug") {
            LegValPtr t = s->targets.empty() ? nullptr : s->targets[0];
            if (t && t->kind == "name" && looksJunkName(t->val.s)) continue;
        }
        if (s->kind == "raise") continue;
        if (s->kind == "while" && s->body.empty()) continue;
        if (s->kind == "return") {
            bool noneRet = !s->value || isNoneConst(s->value);
            if (noneRet && !out.empty() && out.back()->kind == "expr" && out.back()->value && !isJunkExpr(out.back()->value)) {
                LegValPtr pv = out.back()->value;
                if (!isPrintCall(pv)) {
                    s = mkReturn(pv);
                    out.pop_back();
                }
            }
            if ((!s->value || isNoneConst(s->value)) && out.empty()) continue;
        }
        if (s->kind == "return" && s->value && isJunkExpr(s->value)) continue;
        if (s->kind == "return" && !out.empty() && out.back()->kind == "return" && sameVal(s->value, out.back()->value)) continue;
        if (s->kind == "assign" && !s->targets.empty() && s->targets[0]->kind == "name" && s->targets[0]->val.s == "e" && s->value
                && s->value->kind == "name" && s->value->val.s == "Exception") continue;
        out.push_back(s);
    }
    size_t k = 0;
    while (k < out.size()) {
        LegStmtPtr s = out[k];
        if (s->kind == "if" && s->orelse.empty() && !s->body.empty()) {
            LegStmtPtr last = s->body.back();
            if (last->kind == "expr" && isPrintCall(last->value) && k + 1 < out.size() && out[k + 1]->kind == "return"
                    && (!out[k + 1]->value || isNoneConst(out[k + 1]->value))) {
                s->body.push_back(out[k + 1]);
                out.erase(out.begin() + (std::ptrdiff_t)(k + 1));
                continue;
            }
            if (last->kind == "return" && k + 1 < out.size() && out[k + 1]->kind == "return"
                    && (!out[k + 1]->value || isNoneConst(out[k + 1]->value)) && (!last->value || isNoneConst(last->value))) {
                out.erase(out.begin() + (std::ptrdiff_t)(k + 1));
                continue;
            }
        }
        if (s->kind == "if" && s->orelse.empty() && !s->body.empty() && s->body.back()->kind == "expr" && isPrintCall(s->body.back()->value)
                && k + 1 < out.size() && out[k + 1]->kind == "return" && (!out[k + 1]->value || isNoneConst(out[k + 1]->value))) {
            s->body.push_back(out[k + 1]);
            out.erase(out.begin() + (std::ptrdiff_t)(k + 1));
            continue;
        }
        if (s->kind == "if" && s->orelse.empty() && !s->body.empty() && s->body.back()->kind == "if" && s->body.back()->orelse.empty()
                && !s->body.back()->body.empty() && k + 1 < out.size()) {
            LegStmtPtr inner = s->body.back();
            size_t nneed = inner->body.size();
            if (k + nneed <= out.size()) {
                bool same = true;
                for (size_t q = 0; q < nneed; q++) {
                    LegStmtPtr x = inner->body[q], y = out[k + 1 + q];
                    std::string xv = x->value ? x->value->src() : std::string();
                    std::string yv = y->value ? y->value->src() : std::string();
                    if (x->kind != y->kind || xv != yv) { same = false; break; }
                }
                if (same) {
                    s->orelse.assign(out.begin() + (std::ptrdiff_t)(k + 1), out.begin() + (std::ptrdiff_t)(k + 1 + nneed));
                    out.erase(out.begin() + (std::ptrdiff_t)(k + 1), out.begin() + (std::ptrdiff_t)(k + 1 + nneed));
                    continue;
                }
            }
        }
        k++;
    }
    k = 0;
    while (k + 1 < out.size()) {
        LegStmtPtr a = out[k], b = out[k + 1];
        if (a->kind == "if" && b->kind == "if" && a->orelse.empty() && b->orelse.empty() && !a->body.empty() && !b->body.empty() && a->body.size() == b->body.size()) {
            bool same = true;
            for (size_t q = 0; q < a->body.size(); q++) {
                LegStmtPtr x = a->body[q], y = b->body[q];
                std::string ax = (x->kind == "expr" || x->kind == "return") && x->value ? x->value->src() : std::string();
                std::string by = (y->kind == "expr" || y->kind == "return") && y->value ? y->value->src() : std::string();
                if (x->kind != y->kind || ax != by) { same = false; break; }
            }
            if (same) {
                a->test = mkVal("boolop", std::string("or"), std::vector<LegValPtr>{a->test, b->test});
                out.erase(out.begin() + (std::ptrdiff_t)(k + 1));
                continue;
            }
        }
        k++;
    }
    while (out.size() >= 2 && out.back()->kind == "return" && out[out.size() - 2]->kind == "return") {
        LegStmtPtr l1 = out.back(), l2 = out[out.size() - 2];
        bool drop = (!l1->value || isNoneConst(l1->value)) || (l1->value && l2->value && l1->value->src() == l2->value->src());
        if (!drop) break;
        out.pop_back();
    }
    while (!out.empty() && out.back()->kind == "return" && (!out.back()->value || isNoneConst(out.back()->value))) {
        size_t sz = out.size();
        if (sz >= 2 && out[sz - 2]->kind == "if") break;
        if (sz >= 2 && out[sz - 2]->kind == "expr" && isPrintCall(out[sz - 2]->value)) break;
        if (sz >= 2 && out[sz - 2]->kind == "return" && out[sz - 2]->value && !isNoneConst(out[sz - 2]->value)) {
            out.pop_back();
            continue;
        }
        bool hasBranch = false;
        for (size_t q = 0; q + 1 < sz; q++) {
            if (out[q]->kind == "if" || out[q]->kind == "for" || out[q]->kind == "while" || out[q]->kind == "with" || out[q]->kind == "try") hasBranch = true;
        }
        if (hasBranch) break;
        out.pop_back();
    }
    size_t k2 = 0;
    while (k2 < out.size()) {
        if (out[k2]->kind == "return") {
            bool hasVal = out[k2]->value && !isNoneConst(out[k2]->value);
            if (hasVal || (k2 + 1 < out.size())) {
                bool prevIf = k2 > 0 && out[k2 - 1]->kind == "if";
                if (hasVal) {
                    out.resize(k2 + 1);
                    break;
                }
                if (!prevIf) {
                    out.resize(k2 + 1);
                    break;
                }
                bool prevPrint = k2 > 1 && out[k2 - 1]->kind == "expr" && out[k2 - 1]->value && out[k2 - 1]->value->kind == "call"
                        && !out[k2 - 1]->value->parts.empty() && out[k2 - 1]->value->parts[0]->val.s == "print";
                if (!prevPrint && !prevIf) {
                    out.resize(k2 + 1);
                    break;
                }
                break;
            }
        }
        k2++;
    }
    return out;
}

std::vector<LegStmtPtr> extractBody(const std::shared_ptr<PyCode>& code) {
    LegFn fn(code);
    if (fn.ops.empty()) return {};
    Lifter lf(&fn);
    std::vector<LegStmtPtr> stmts = lf.lift(0, lf.n);
    bool allPass = true;
    for (auto& s : stmts) if (s->kind != "pass") allPass = false;
    if ((stmts.empty() || allPass) && lf.whileDepth == 0) {
        std::pair<int, int> best(-1, -1);
        for (auto& e : fn.exctab) {
            int ti = fn.idx(e.target);
            if (ti < 0) continue;
            for (int m = ti; m < std::min(ti + 12, (int)fn.ops.size()); m++) {
                if (fn.ops[(size_t)m].opname == "POP_TOP") {
                    int bodyI = m + 1;
                    if (bodyI < (int)fn.ops.size() && fn.ops[(size_t)bodyI].opname == "POP_TOP") bodyI++;
                    if (bodyI >= (int)fn.ops.size()) break;
                    const LegOp& bo = fn.ops[(size_t)bodyI];
                    if ((bo.opname != "LOAD_GLOBAL" && bo.opname != "PUSH_NULL") || (bo.opname == "LOAD_GLOBAL" && bo.argval.s != "ZeroDivisionError")) {
                        if (best.first < 0 || e.end > best.first) best = {e.end, bodyI};
                    }
                    break;
                }
            }
        }
        if (best.second >= 0) {
            Lifter lf2(&fn);
            stmts = lf2.lift(best.second, (int)fn.ops.size());
        }
    }
    return cleanStmts(stmts);
}

}
