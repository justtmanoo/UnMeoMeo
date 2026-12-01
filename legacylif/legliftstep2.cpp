#include "leglifter.hpp"
#include "legjunk.hpp"
#include "../rendereng/rencommon.hpp"
#include "../evalmini/lambdadecode.hpp"
#include <algorithm>
#include <cstring>

namespace unmeo {

std::string renderFunctionLegacy(const std::shared_ptr<PyCode>& code, int isMethod);

static const LegOp* opAt(const std::vector<LegOp>& ops, int k) {
    return k >= 0 && k < (int)ops.size() ? &ops[(size_t)k] : nullptr;
}

static LegValPtr constNone() { return mkConst(Value::none()); }

long long Lifter::stepTail(int i, int stopI, bool il) {
    const LegOp& o = ops->at((size_t)i);
    const std::string& op = o.opname;

    if (op == "BINARY_OP") {
        const std::string& opn = o.argrepr;
        LegValPtr r = pop();
        LegValPtr l = pop();
        if (opn == "[]") {
            push(mkVal("sub", std::string(), std::vector<LegValPtr>{l, r}));
            return i + 1;
        }
        static const char* const inplaceOps[] = {"+=", "-=", "*=", "/=", "//=", "%=", "**=", "&=", "|=", "^=", nullptr};
        bool inpl = false;
        for (int q = 0; inplaceOps[q]; q++) if (opn == inplaceOps[q]) inpl = true;
        if (inpl) {
            LegValPtr v = mkVal("binop", opn, std::vector<LegValPtr>{l, r});
            v->inplace = true;
            push(v);
            return i + 1;
        }
        push(mkVal("binop", opn, std::vector<LegValPtr>{l, r}));
        return i + 1;
    }

    if (op == "COMPARE_OP") {
        const std::string& opn = o.argval.tag == 4 ? o.argval.s : o.argrepr;
        LegValPtr r = pop();
        LegValPtr l = pop();
        push(mkVal("cmp", opn, std::vector<LegValPtr>{l, r}));
        return i + 1;
    }

    if (op == "IS_OP") {
        LegValPtr r = pop();
        LegValPtr l = pop();
        push(mkVal("cmp", std::string(o.arg == 0 ? "is" : "is not"), std::vector<LegValPtr>{l, r}));
        return i + 1;
    }

    if (op == "CONTAINS_OP") {
        LegValPtr r = pop();
        LegValPtr l = pop();
        push(mkVal("cmp", std::string(o.arg == 0 ? "in" : "not in"), std::vector<LegValPtr>{l, r}));
        return i + 1;
    }

    if (op == "BINARY_SUBSCR") {
        LegValPtr idx = pop();
        LegValPtr obj = pop();
        push(mkVal("sub", std::string(), std::vector<LegValPtr>{obj, idx}));
        return i + 1;
    }

    if (op == "BINARY_SLICE") {
        LegValPtr end = pop();
        LegValPtr start = pop();
        LegValPtr obj = pop();
        auto srcOf = [](const LegValPtr& v) {
            if (!v) return std::string();
            if (v->kind != "const") return v->src();
            if (v->val.tag != 0) return v->src();
            return std::string();
        };
        LegValPtr v = mkVal("slice");
        v->val = Value::makeStr(srcOf(start) + ":" + srcOf(end));
        v->parts = {obj};
        push(v);
        return i + 1;
    }

    if (op == "BUILD_SLICE") {
        int nn = o.arg;
        std::vector<LegValPtr> els;
        for (int q = 0; q < nn; q++) els.push_back(pop());
        std::reverse(els.begin(), els.end());
        std::string s = nn == 2 ? els[0]->src() + ":" + els[1]->src() : els[0]->src() + ":" + els[1]->src() + ":" + els[2]->src();
        push(mkVal("raw", Value::makeStr(s)));
        return i + 1;
    }

    if (op == "BUILD_TUPLE") {
        std::vector<LegValPtr> els;
        for (int q = 0; q < o.arg; q++) els.push_back(pop());
        std::reverse(els.begin(), els.end());
        bool allClosure = !els.empty();
        for (auto& e : els) if (e->kind != "closure") allClosure = false;
        if (allClosure) {
            push(mkVal("closures", Value::makeStr(std::string())));
            return i + 1;
        }
        push(mkVal("tuple", std::string(), els));
        return i + 1;
    }

    if (op == "BUILD_LIST") {
        std::vector<LegValPtr> els;
        for (int q = 0; q < o.arg; q++) els.push_back(pop());
        std::reverse(els.begin(), els.end());
        push(mkVal("list", std::string(), els));
        return i + 1;
    }

    if (op == "BUILD_MAP") {
        std::vector<LegValPtr> items;
        for (int q = 0; q < o.arg; q++) {
            LegValPtr v = pop();
            LegValPtr k = pop();
            items.push_back(k);
            items.push_back(v);
        }
        std::vector<LegValPtr> keys, vals;
        for (int q = (int)items.size() - 2; q >= 0; q -= 2) {
            keys.push_back(items[(size_t)q]);
            vals.push_back(items[(size_t)q + 1]);
        }
        LegValPtr d = mkVal("dict");
        d->parts = keys;
        for (auto& v : vals) d->kws.push_back({"", v});
        push(d);
        return i + 1;
    }

    if (op == "LIST_APPEND") {
        LegValPtr v = pop();
        LegValPtr lst = pop();
        if (lst->kind == "list") {
            lst->parts.push_back(v);
            push(lst);
        } else {
            push(lst);
            push(v);
        }
        return i + 1;
    }

    if (op == "LIST_EXTEND") {
        LegValPtr v = pop();
        LegValPtr lst = pop();
        if (lst->kind == "list" && v->kind == "list") {
            lst->parts.insert(lst->parts.end(), v->parts.begin(), v->parts.end());
            push(lst);
        } else {
            push(lst);
            push(v);
        }
        return i + 1;
    }

    if (op == "DICT_UPDATE" || op == "DICT_MERGE") {
        LegValPtr v = pop();
        LegValPtr d = pop();
        push(d);
        push(v);
        return i + 1;
    }

    if (op == "UNPACK_SEQUENCE") {
        LegValPtr v = pop();
        int nn = o.arg;
        const LegOp* nxt = opAt(*ops, i + 1);
        if (nxt && (nxt->opname == "STORE_FAST" || nxt->opname == "STORE_DEREF" || nxt->opname == "STORE_NAME")) {
            unpackN = nn;
            unpackVal = v;
            unpackLeft = nn;
            unpackTargets.clear();
            return i + 1;
        }
        for (int k = nn; k > 0; k--) push(mkVal("sub", std::string(), std::vector<LegValPtr>{v, mkConst(Value::makeInt(k - 1))}));
        return i + 1;
    }

    if (op == "RETURN_VALUE") {
        LegValPtr v = pop();
        bool isNone = v->kind == "const" && v->val.tag == 0;
        if (isNone) stmts.push_back(mkStmt("return"));
        else if (!isJunkExpr(v)) stmts.push_back(mkReturn(v));
        if (stopI < n) return -1;
        if (isNone && stack.empty()) return i + 1;
        return -1;
    }

    if (op == "RETURN_CONST") {
        LegValPtr v = decodeOpConst(o);
        bool isNone = v->kind == "const" && v->val.tag == 0;
        if (isNone) stmts.push_back(mkStmt("return"));
        else if (!isJunkExpr(v)) stmts.push_back(mkReturn(v));
        if (stopI < n) return -1;
        if (isNone && stack.empty()) return i + 1;
        return -1;
    }

    if (op == "IMPORT_NAME") {
        if (!stack.empty()) pop();
        if (!stack.empty()) pop();
        push(mkName(o.argval.s));
        auto s = mkStmt("import");
        s->module = o.argval.s;
        stmts.push_back(s);
        return i + 1;
    }

    if (op == "IMPORT_FROM") {
        pop();
        push(mkName(o.argval.s));
        return i + 1;
    }

    if (op == "IMPORT_STAR") {
        pop();
        return i + 1;
    }

    if (op == "YIELD_VALUE") {
        LegValPtr v = pop();
        push(mkVal("raw", Value::makeStr("yield " + v->src())));
        return i + 1;
    }

    if (op == "UNARY_NOT") {
        LegValPtr v = pop();
        push(mkVal("not", std::string(), std::vector<LegValPtr>{v}));
        return i + 1;
    }

    if (op == "UNARY_NEG" || op == "UNARY_INVERT" || op == "UNARY_POS") {
        LegValPtr v = pop();
        std::string sym = op == "UNARY_NEG" ? "-" : (op == "UNARY_INVERT" ? "~" : "+");
        push(mkVal("unop", sym, std::vector<LegValPtr>{v}));
        return i + 1;
    }

    if (op == "FOR_ITER") {
        LegValPtr it = pop();
        push(it);
        push(mkName("_iter"));
        const LegOp* nxt = opAt(*ops, i + 1);
        if (nxt && (nxt->opname == "STORE_FAST" || nxt->opname == "STORE_DEREF" || nxt->opname == "STORE_NAME" || nxt->opname == "UNPACK_SEQUENCE")) {
            int endI = o.argval.tag == 2 ? fn->idx(o.argval.i) : -1;
            int bodyEnd = endI >= 0 ? endI - 1 : i + 2;
            int jb = -1;
            int searchHi = endI >= 0 ? endI : std::min(i + 80, n);
            for (int k = std::min(searchHi, n) - 1; k > i; k--) {
                const LegOp& ko = ops->at((size_t)k);
                if (ko.opname == "JUMP_BACKWARD" || ko.opname == "JUMP_BACKWARD_NO_INTERRUPT") {
                    int t = ko.argval.tag == 2 ? fn->idx(ko.argval.i) : -1;
                    if (t == i) { jb = k; break; }
                }
            }
            if (jb >= 0) bodyEnd = jb;
            pop();
            pop();
            bool compAcc = it->kind == "list" && it->parts.empty();
            LegValPtr joinV;
            if (compAcc) {
                if (!stack.empty() && stack.back()->kind == "list" && stack.back()->parts.empty()) stack.pop_back();
                if (!stack.empty()) it = stack.back();
                if (stack.size() >= 2 && stack[stack.size() - 2]->kind == "attr" && stack[stack.size() - 2]->val.s == "join") {
                    joinV = stack[stack.size() - 2];
                    stack.erase(stack.begin() + (std::ptrdiff_t)(stack.size() - 2));
                }
            } else if (!stack.empty()) {
                LegValPtr top = stack.back();
                if (top->kind == "attr" && top->val.s == "join") joinV = pop();
                else stack.pop_back();
            }
            return emitFor(i, o, *nxt, endI, jb, il, it, joinV);
        }
        return i + 1;
    }

    if (op == "GET_ITER") return i + 1;
    if (op == "END_FOR") return i + 1;
    if (op == "LOAD_FAST_AND_CLEAR") return i + 1;

    if (op == "SWAP") {
        int nn = o.arg ? o.arg : 2;
        const LegOp* prev = opAt(*ops, i - 1);
        const LegOp* nxt2 = opAt(*ops, i + 1);
        bool neutral = false;
        if (prev && prev->opname == "LOAD_FAST_AND_CLEAR") neutral = true;
        if (nxt2 && (nxt2->opname == "BUILD_LIST" || nxt2->opname == "BUILD_SET" || nxt2->opname == "BUILD_MAP") && nxt2->arg == 0) neutral = true;
        if (prev && (prev->opname == "BUILD_LIST" || prev->opname == "BUILD_SET" || prev->opname == "BUILD_MAP") && prev->arg == 0) neutral = true;
        if (neutral) return i + 1;
        if ((int)stack.size() >= nn) std::swap(stack[(size_t)stack.size() - 1], stack[(size_t)stack.size() - nn]);
        return i + 1;
    }

    if (op == "COPY") {
        int nn = o.arg ? o.arg : 1;
        if ((int)stack.size() >= nn) stack.push_back(stack[(size_t)stack.size() - nn]);
        else if (!stack.empty()) stack.push_back(stack.back());
        return i + 1;
    }

    if (op == "RAISE_VARARGS") {
        if (o.arg) pop();
        return i + 1;
    }

    if (op == "JUMP_FORWARD") {
        int tgt = o.argval.tag == 2 ? fn->idx(o.argval.i) : -1;
        if (tgt >= 0 && tgt > i) {
            bool junkRun = true;
            for (int m = i + 1; m < tgt; m++) {
                const LegOp& mo = ops->at((size_t)m);
                const std::string& nm = mo.opname;
                if (nm != "LOAD_GLOBAL" && nm != "PUSH_NULL" && nm != "LOAD_CONST" && nm != "MAKE_FUNCTION" && nm != "CALL"
                        && nm != "POP_TOP" && nm != "COPY" && nm != "SWAP" && nm != "JUMP_FORWARD") {
                    junkRun = false;
                    break;
                }
                if (nm == "LOAD_GLOBAL") {
                    std::string av = legacyDynName(mo.argval.s);
                    if (av != "str" && av != "eval") { junkRun = false; break; }
                }
            }
            if (junkRun) {
                int zb = followZd(o.offset);
                if (zb >= 0) {
                    if (ops->at((size_t)zb).opname == "POP_TOP") zb++;
                    return zb;
                }
            }
        }
        if (inLoop && loopEnd >= 0 && tgt >= 0 && tgt >= loopEnd) {
            if (tgt == loopEnd) return tgt;
            stmts.push_back(mkStmt("break"));
            return -1;
        }
        return tgt >= 0 ? tgt : i + 1;
    }

    if (op == "JUMP_BACKWARD" || op == "JUMP_BACKWARD_NO_INTERRUPT") return -1;

    if (op == "POP_JUMP_IF_FALSE" || op == "POP_JUMP_IF_TRUE" || op == "POP_JUMP_IF_NONE" || op == "POP_JUMP_IF_NOT_NONE")
        return handleJump(o, i, stopI, il);

    if (op == "MAKE_FUNCTION") {
        std::shared_ptr<PyCode> codeC;
        while (!stack.empty()) {
            LegValPtr v = pop();
            if (v->kind == "code" && v->val.isCode()) { codeC = v->val.code; break; }
        }
        if (!stack.empty() && stack.back()->kind == "closures") pop();
        if (!codeC) {
            push(mkVal("lambda_unknown"));
            return i + 1;
        }
        const std::string& cn = codeC->name;
        if (cn == "<genexpr>" || cn == "<listcomp>" || cn == "<setcomp>" || cn == "<dictcomp>") {
            push(mkVal("genexpr_pending", Value::makeCode(codeC)));
            return i + 1;
        }
        if (cn != "<lambda>") {
            int j = i + 1;
            while (j < n && (ops->at((size_t)j).opname == "SET_FUNCTION_ATTRIBUTE" || ops->at((size_t)j).opname == "NOP"
                             || ops->at((size_t)j).opname == "NOT_TAKEN" || ops->at((size_t)j).opname == "EXTENDED_ARG"))
                j++;
            if (j < n && (ops->at((size_t)j).opname == "STORE_FAST" || ops->at((size_t)j).opname == "STORE_DEREF"
                          || ops->at((size_t)j).opname == "STORE_NAME" || ops->at((size_t)j).opname == "STORE_GLOBAL")) {
                while (!stack.empty() && (stack.back()->kind == "closures" || stack.back()->kind == "tuple" || stack.back()->kind == "list"
                                          || stack.back()->kind == "const" || stack.back()->kind == "code"))
                    stack.pop_back();
                const std::string& target = ops->at((size_t)j).argval.s;
                std::string ftext = renderFunctionLegacy(codeC, -1);
                if (!ftext.empty()) {
                    if (target != cn) {
                        std::string key = "def " + cn + "(";
                        size_t p = ftext.find(key);
                        if (p != std::string::npos) ftext.replace(p, key.size(), "def " + target + "(");
                    }
                    auto s = mkStmt("nesteddef");
                    s->text = ftext;
                    stmts.push_back(s);
                    return j + 1;
                }
            }
        }
        if (codeC->minor >= 12 ? (int)codeC->bytecode.size() / 2 > 400 : (int)codeC->bytecode.size() > 400) {
            push(mkVal("lambda_unknown"));
            return i + 1;
        }
        Value d = decodeLambdaLegacy(codeC);
        if (isJunkValue(d)) push(mkVal("lambda_unknown"));
        else push(mkConst(d));
        return i + 1;
    }

    if (op == "LOAD_CLOSURE") {
        push(mkVal("closure", Value::makeStr(o.argval.s)));
        return i + 1;
    }

    if (op == "BEFORE_WITH") {
        const LegOp* nxt = opAt(*ops, i + 1);
        if (nxt && (nxt->opname == "STORE_FAST" || nxt->opname == "STORE_DEREF" || nxt->opname == "STORE_NAME")) {
            LegValPtr ctx = stack.empty() ? mkName("?ctx") : pop();
            int bodyEnd = -1;
            int wx = -1, lastEf = -1;
            for (int k = i + 2; k < std::min(i + 900, n); k++) {
                const std::string& nm = ops->at((size_t)k).opname;
                if (nm == "END_FOR") lastEf = k;
                else if (nm == "WITH_EXCEPT_START") { wx = k; break; }
            }
            if (lastEf >= 0) bodyEnd = lastEf;
            else if (wx >= 0) bodyEnd = std::max(i + 2, wx - 2);
            if (bodyEnd < 0) bodyEnd = i + 2;
            const std::string& name = nxt->argval.s;
            Lifter subw(fn);
            subw.whileDepth = whileDepth;
            subw.inLoop = inLoop;
            std::vector<LegStmtPtr> wbody = subw.lift(i + 2, bodyEnd);
            wbody = cleanStmts(wbody);
            auto s = mkStmt("with");
            s->value = ctx;
            s->body = wbody;
            if (!looksJunkName(name)) s->targets = {mkName(name)};
            stmts.push_back(s);
            int skip = bodyEnd;
            for (int k = bodyEnd; k < std::min(bodyEnd + 16, n); k++) {
                const LegOp& ko = ops->at((size_t)k);
                if (ko.opname == "JUMP_FORWARD") {
                    int jt = ko.argval.tag == 2 ? fn->idx(ko.argval.i) : -1;
                    if (jt > k) { skip = jt; break; }
                }
                if (ko.opname == "WITH_EXCEPT_START") { skip = k + 1; break; }
            }
            return skip;
        }
        return i + 1;
    }

    if (op == "WITH_EXCEPT_START") return i + 1;

    if (op == "JUMP_IF_FALSE_OR_POP" || op == "JUMP_IF_TRUE_OR_POP") {
        LegValPtr l = pop();
        int ti = o.argval.tag == 2 ? fn->idx(o.argval.i) : -1;
        if (ti < 0) ti = i + 1;
        Lifter sub(fn);
        sub.lift(i + 1, ti, false, true);
        LegValPtr r = sub.stack.empty() ? constNone() : sub.stack.back();
        push(mkVal("boolop", std::string(o.opname == "JUMP_IF_TRUE_OR_POP" ? "or" : "and"), std::vector<LegValPtr>{l, r}));
        return ti;
    }

    if (op == "STORE_SUBSCR") {
        LegValPtr v = pop();
        LegValPtr k = pop();
        LegValPtr obj = pop();
        stmts.push_back(mkAssign({mkVal("sub", std::string(), std::vector<LegValPtr>{obj, k})}, v));
        return i + 1;
    }

    if (op == "DELETE_SUBSCR") return i + 1;
    if (op == "CHECK_EPS" || op == "JUMP_NO_INTERRUPT") return i + 1;

    return i + 1;
}

}
