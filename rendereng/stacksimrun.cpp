#include "stacksim.hpp"
#include <cstdlib>
#include "blockgen.hpp"
#include <algorithm>

namespace unmeo {
int StackSim::unpackTargets(int i, int count, std::string& out) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    int n = (int)in.size();
    std::vector<std::string> parts;
    int k = i;
    while ((int)parts.size() < count && k < n) {
        if (sk[(size_t)k]) {
            k++;
            continue;
        }
        const Ins& q = in[(size_t)k];
        if (q.op == "EXTENDED_ARG" || q.op == "NOT_TAKEN" || q.op == "NOP") {
            k++;
            continue;
        }
        if (q.op == "UNPACK_SEQUENCE") {
            std::string sub;
            int ni = unpackTargets(k + 1, (int)q.arg, sub);
            if (sub.empty()) return i;
            parts.push_back("(" + sub + ")");
            k = ni;
            continue;
        }
        if (q.op == "STORE_FAST_STORE_FAST") {
            std::vector<std::string> tsplit;
            splitCommaTrim(q.argrepr, tsplit);
            for (auto& nm : tsplit) parts.push_back(nm);
            k++;
            continue;
        }
        if (q.op == "STORE_NAME" || q.op == "STORE_FAST" || q.op == "STORE_GLOBAL" || q.op == "STORE_DEREF") {
            parts.push_back(q.nameval);
            k++;
            continue;
        }
        return i;
    }
    if ((int)parts.size() != count) return i;
    out = joinNames(parts);
    return k;
}

static bool isLoopHead(const std::vector<LoopRange>* loops, long long tv) {
    if (!loops) return false;
    for (auto& lr : *loops) if (lr.head == tv) return true;
    return false;
}

static bool isLoopEnd(const std::vector<LoopRange>* loops, long long tv) {
    if (!loops) return false;
    for (auto& lr : *loops) if (lr.end == tv) return true;
    return false;
}

static bool isDeleteOp(const std::string& op) {
    return startsWith(op, "DELETE_");
}

static bool moreCode(const std::vector<Ins>& in, const std::vector<char>& sk, int from, int end) {
    for (int k = from; k < end; k++) {
        const Ins& q = in[(size_t)k];
        if (sk[(size_t)k] || q.op == "EXTENDED_ARG" || q.op == "NOT_TAKEN" || q.op == "NOP") continue;
        if (q.op == "POP_EXCEPT" || q.op == "SWAP" || q.op == "COPY" || q.op == "RERAISE"
                || q.op == "PUSH_EXC_INFO" || q.op == "POP_TOP" || q.op == "CHECK_EXC_MATCH"
                || q.op == "STORE_FAST" || q.op == "DELETE_FAST" || startsWith(q.op, "JUMP_")) continue;
        if (q.op == "LOAD_CONST" && q.constval.isNone()) continue;
        return true;
    }
    return false;
}

static RVal takeReturn(const std::vector<RVal>& st, bool hasLast, const RVal& last) {
    for (size_t k = st.size(); k-- > 0; ) {
        if (!isNullText(st[k])) return st[k];
    }
    if (hasLast && !isNullText(last)) return last;
    return RVal::plain("\x01");
}

int StackSim::run(int i, int end) {
    const std::vector<Ins>& in = *ins;
    std::vector<char>& sk = *skip;
    int n = (int)in.size();
    const std::vector<LoopRange>* loops = gen ? &gen->loops : nullptr;
    long steps = 0;
    while (i < end) {
        steps++;
        if (xd && steps > 20000) throw RenderBudgetExceeded();
        if (sk[(size_t)i]) {
            i++;
            continue;
        }
        const Ins& o = in[(size_t)i];
        ci = i;
        const std::string& op = o.op;
        const std::string& ar = o.argrepr;        if (isSkipOp(op)) {
            i++;
            continue;
        }
        if (op == "SWAP") {
            int dist = (int)o.arg;
            if (dist == 0) dist = 2;
            if ((int)st.size() >= dist && dist >= 2) std::swap(st[(size_t)st.size() - 1], st[(size_t)st.size() - dist]);
            i++;
            continue;
        }
        if (op == "COPY") {
            int dist = (int)o.arg;
            if (dist == 0) dist = 1;
            int k2 = i + 1;
            while (k2 < n && (in[(size_t)k2].op == "EXTENDED_ARG" || in[(size_t)k2].op == "NOT_TAKEN" || in[(size_t)k2].op == "NOP")) k2++;
            if (k2 < n && (in[(size_t)k2].op == "RERAISE" || in[(size_t)k2].op == "POP_EXCEPT")) {
                i++;
                continue;
            }
            if ((int)st.size() >= dist && dist >= 1) {
                RVal cp = st[(size_t)st.size() - dist];
                if (cp.isPlain() && cp.text != kNullText) {
                    RVal mk = RVal::of("CP", cp.text);
                    mk.extra.push_back(std::to_string(dist));
                    push(mk);
                    i++;
                    continue;
                }
                push(cp);
            }
            i++;
            continue;
        }
        if (op == "JUMP_BACKWARD" || op == "JUMP_BACKWARD_NO_INTERRUPT") {
            if (isLoopHead(loops, o.target)) return i;
            i++;
            continue;
        }
        if (op == "JUMP_FORWARD") {
            if (isLoopEnd(loops, o.target)) return i;
            i++;
            continue;
        }
        if (op == "FOR_ITER") {
            push(RVal::plain("<item>"));
            i++;
            continue;
        }
        if (op == "LOAD_COMMON_CONSTANT") {
            std::string nm2 = ar.empty() ? "None" : ar;
            push(RVal::plain(nm2));
            i++;
            continue;
        }
        if (op == "LOAD_SMALL_INT") {
            push(RVal::plain(std::to_string(o.arg)));
            i++;
            continue;
        }
        if (op == "LOAD_CONST" || op == "LOAD_NAME" || op == "LOAD_GLOBAL" || op == "LOAD_FAST"
                || op == "LOAD_DEREF" || op == "LOAD_FAST_BORROW" || op == "LOAD_CLOSURE"
                || op == "LOAD_FROM_DICT_OR_GLOBALS" || op == "LOAD_FAST_CHECK"
                || op == "LOAD_FAST_LOAD_FAST" || op == "LOAD_FAST_BORROW_LOAD_FAST_BORROW") {
            int r = handleLoad(i, end);
            i = r;
            continue;
        }
        if (op == "UNPACK_EX" || op == "STORE_FAST_LOAD_FAST" || op == "STORE_FAST_STORE_FAST" || op == "STORE_NAME"
                || op == "STORE_GLOBAL" || op == "STORE_FAST" || op == "STORE_DEREF" || op == "STORE_ATTR"
                || op == "STORE_SUBSCR" || op == "STORE_SLICE") {
            int r = handleStore(i, end);
            i = r;
            continue;
        }
        if (op == "LIST_EXTEND" || op == "LIST_APPEND") {
            RVal item = pop();
            for (int q = (int)st.size() - 1; q >= 0; q--) {
                if (st[(size_t)q].isKind("LIST")) {
                    std::string it = rvText(item, *al);
                    if (it.size() >= 2 && it.front() == '(' && it.back() == ')') {
                        std::string inner = it.substr(1, it.size() - 2);
                        size_t p = 0;
                        while (true) {
                            size_t c = inner.find(", ", p);
                            std::string piece = c == std::string::npos ? inner.substr(p) : inner.substr(p, c - p);
                            size_t a = piece.find_first_not_of(" \t\n\r");
                            size_t b = piece.find_last_not_of(" \t\n\r");
                            if (a != std::string::npos) st[(size_t)q].items.push_back(piece.substr(a, b - a + 1));
                            if (c == std::string::npos) break;
                            p = c + 2;
                        }
                    } else {
                        st[(size_t)q].items.push_back(it);
                    }
                    break;
                }
            }
            i++;
            continue;
        }
        if (op == "LOAD_FAST_AND_CLEAR") {
            int r = handleComp(i, end);
            i = r;
            continue;
        }
        if (op == "DELETE_SUBSCR") {
            pop();
            pop();
            i++;
            continue;
        }
        if (isDeleteOp(op)) {
            i++;
            continue;
        }
        if (op == "PUSH_NULL") {
            push(RVal::plain(kNullText));
            i++;
            continue;
        }
        if (op == "CALL" || op == "CALL_KW" || op == "CALL_FUNCTION_EX") {
            int r = handleCall(i, end);
            i = r;
            continue;
        }
        if (op == "CALL_INTRINSIC_1") {
            RVal v = pop();
            if (ar.find("LIST_TO_TUPLE") != std::string::npos) push(RVal::of("VAL", "tuple(" + rvText(v, *al) + ")"));
            else push(v);
            i++;
            continue;
        }
        if (op == "IMPORT_NAME") {
            std::string frm;
            if (!st.empty()) {
                RVal tu = rvUnwrap(st.back(), *al);
                if (tu.isPlain() && tu.text.size() >= 2 && tu.text.front() == '(' && tu.text.back() == ')') frm = tu.text;
            }
            if (!st.empty()) pop();
            if (!st.empty()) pop();
            RVal v = RVal::of("IMPORT", o.nameval);
            v.extra.push_back(frm);
            push(v);
            i++;
            continue;
        }
        if (op == "IMPORT_FROM") {
            RVal mtop = st.empty() ? RVal::plain("??") : st.back();
            std::string modNm;
            if (mtop.isKind("IMPORT")) modNm = mtop.text;
            else modNm = rvText(mtop, *al);
            RVal v = RVal::of("IMPORTFROM", o.nameval);
            v.extra.push_back(modNm);
            push(v);
            i++;
            continue;
        }
        if (op == "LOAD_ATTR") {
            RVal obj = rvUnwrap(pop(), *al);
            bool meth = !ar.empty() && (ar.find("NULL") != std::string::npos || ar.find("self") != std::string::npos);
            if (meth) push(RVal::plain(kNullText));
            push(RVal::plain(obj.text + "." + o.nameval));
            i++;
            continue;
        }
        if (op == "LOAD_SUPER_ATTR") {
            rvUnwrap(pop(), *al);
            rvUnwrap(pop(), *al);
            RVal sup = rvUnwrap(pop(), *al);
            push(RVal::plain(kNullText));
            push(RVal::plain((sup.isPlain() && sup.text == "super" ? "super" : sup.text) + "()." + o.nameval));
            i++;
            continue;
        }
        if (op == "KW_NAMES") {
            kwNames = rvLit(o.constval);
            i++;
            continue;
        }
        if (op == "YIELD_VALUE") {
            RVal v = rvUnwrap(pop(), *al);
            emit("yield " + v.text);
            i++;
            continue;
        }
        if (op == "FORMAT_SIMPLE") {
            RVal v = pop();
            push(RVal::of("VAL", rvText(v, *al)));
            i++;
            continue;
        }
        if (op == "FORMAT_VALUE") {
            bool hasSpec = (o.argint & 0x04) != 0;
            RVal spec = hasSpec ? pop() : RVal::plain("");
            RVal v = pop();
            int conv = (int)(o.argint & 0x03);
            std::string vu = rvText(v, *al);
            if (conv == 1) vu = "str(" + vu + ")";
            else if (conv == 2) vu = "repr(" + vu + ")";
            else if (conv == 3) vu = "ascii(" + vu + ")";
            std::string sp = hasSpec ? rvText(spec, *al) : "None";
            if (hasSpec && sp != "None" && !sp.empty()) push(RVal::of("VAL", "format(" + vu + ", " + sp + ")"));
            else if (conv == 0) push(RVal::of("VAL", "str(" + vu + ")"));
            else push(RVal::of("VAL", vu));
            i++;
            continue;
        }
        if (op == "CONVERT_VALUE") {
            RVal v = rvUnwrap(pop(), *al);
            int conv = (int)o.argint;
            if (conv == 1) push(RVal::of("VAL", "str(" + v.text + ")"));
            else if (conv == 2) push(RVal::of("VAL", "repr(" + v.text + ")"));
            else if (conv == 3) push(RVal::plain("ascii(" + v.text + ")"));
            else push(RVal::of("VAL", v.text));
            i++;
            continue;
        }
        if (op == "BUILD_STRING") {
            int k = (int)o.arg;
            std::vector<RVal> parts;
            for (int q = 0; q < k; q++) parts.push_back(pop());
            std::reverse(parts.begin(), parts.end());
            std::string s;
            for (size_t q = 0; q < parts.size(); q++) {
                std::string p = rvText(parts[q], *al);
                if (q) s += " + ";
                s += p;
            }
            push(RVal::of("VAL", s));
            i++;
            continue;
        }
        if (op == "MATCH_CLASS") {
            rvUnwrap(pop(), *al);
            pop();
            std::string subj = st.empty() ? "??" : rvText(st.back(), *al);
            if (!st.empty()) st.back() = RVal::of("VAL", subj);
            else push(RVal::of("VAL", "??"));
            i++;
            continue;
        }
        if (op == "BUILD_MAP") {
            int k = (int)o.arg;
            std::vector<std::string> items;
            for (int q = 0; q < k; q++) {
                std::string v = rvText(pop(), *al);
                std::string kk = rvText(pop(), *al);
                items.push_back(kk + ": " + v);
            }
            std::reverse(items.begin(), items.end());
            std::string s = "{";
            for (size_t q = 0; q < items.size(); q++) {
                if (q) s += ", ";
                s += items[q];
            }
            s += "}";
            push(RVal::of("VAL", s));
            i++;
            continue;
        }
        if (op == "DICT_MERGE") {
            std::string m2 = rvText(pop(), *al);
            if (!st.empty()) {
                RVal mt = rvUnwrap(st.back(), *al);
                if (mt.isPlain() && mt.text.size() >= 2 && mt.text.front() == '{' && mt.text.back() == '}') {
                    std::string inner = strStrip(mt.text.substr(1, mt.text.size() - 2));
                    std::string add = (m2.size() >= 2 && m2.front() == '{' && m2.back() == '}') ? strStrip(m2.substr(1, m2.size() - 2)) : "**" + m2;
                    std::string merged = "{" + (inner.empty() ? "" : inner + ", ") + add + "}";
                    if (st.back().isPlain()) st.back() = RVal::plain(merged);
                    else st.back() = RVal::of("VAL", merged);
                }
            }
            i++;
            continue;
        }
        if (op == "BINARY_SLICE") {
            std::string c = rvText(pop(), *al);
            std::string b = rvText(pop(), *al);
            std::string a = rvText(pop(), *al);
            if (b == "None") b = "";
            if (c == "None") c = "";
            push(RVal::of("VAL", a + "[" + b + ":" + c + "]"));
            i++;
            continue;
        }
        if (op == "BINARY_OP") {
            std::string b = rvText(pop(), *al);
            std::string a = rvText(pop(), *al);
            if (ar == "[]") push(RVal::of("VAL", a + "[" + b + "]"));
            else if (!ar.empty() && ar.size() > 1 && ar.back() == '=' && ar != "==" && ar != "!=" && ar != "<=" && ar != ">=") {
                RVal v = RVal::of("AUG", a);
                v.extra.push_back(ar.substr(0, ar.size() - 1));
                v.extra.push_back(b);
                push(v);
            } else push(RVal::of("VAL", "(" + a + " " + ar + " " + b + ")"));
            i++;
            continue;
        }
        if (op == "COMPARE_OP" || op == "IS_OP" || op == "CONTAINS_OP") {
            RVal rb = pop();
            RVal ra = pop();
            std::string b = rvText(rb, *al);
            bool chained = ra.isKind("CMP") && ra.extra.size() == 3;
            if (chained && ra.isKind("CMP") && ra.extra.size() == 3) {
                std::string whole = ra.extra[0] + " " + ra.extra[1] + " " + ra.extra[2] + " " + ar + " " + b;
                RVal r = RVal::of("CMP", "(" + whole + ")");
                r.extra = {ra.extra[0], ra.extra[1], ra.extra[2] + " " + ar + " " + b};
                push(r);
                i++;
                continue;
            }
            std::string a = ra.isKind("CP") ? ra.text : rvText(ra, *al);
            RVal r = RVal::of("CMP", "(" + a + " " + ar + " " + b + ")");
            r.extra = {a, ar, b};
            push(r);
            i++;
            continue;
        }
        if (op == "POP_TOP") {
            RVal v = pop();
            if (rvIsCall(v)) emit(rvText(v, *al));
            i++;
            continue;
        }
        if (op == "RETURN_VALUE") {
            RVal v = takeReturn(st, hasLast, last);
            st.clear();
            std::string val = isNullText(v) ? "None" : rvText(v, *al);
            bool bare = (val == "\x01" || val == "None");
            if (bare && moreCode(in, sk, i + 1, end)) {
                i++;
                continue;
            }
            if (val == "\x01") {
                emit("return None");
            } else if (val != "None") {
                emit("return " + val);
            } else if (gen && gen->funcScope) {
                emit("return");
            }
            retSeen = true;
            i++;
            continue;
        }
        if (op == "RETURN_CONST") {
            std::string val = rvLit(o.constval);
            if (val.empty()) val = "None";
            bool bare = (val == "None");
            if (bare && moreCode(in, sk, i + 1, end)) {
                i++;
                continue;
            }
            if (val != "None") {
                emit("return " + val);
            } else if (gen && gen->funcScope) {
                emit("return");
            }
            retSeen = true;
            i++;
            continue;
        }
        if (op == "RAISE_VARARGS") {
            std::string cause;
            if ((int)o.arg >= 2) cause = rvText(pop(), *al);
            if ((int)o.arg >= 1) {
                std::string ex = rvText(pop(), *al);
                if (!ex.empty() && ex != "??" && ex != kNullText) {
                    std::string txt = "raise " + ex;
                    if ((int)o.arg >= 2 && !cause.empty()) txt += " from " + cause;
                    emit(txt);
                }
            } else {
                emit("raise");
            }
            i++;
            continue;
        }
        if (op == "POP_EXCEPT") {
            for (int q = (int)st.size() - 1; q >= 0; q--) {
                if (st[(size_t)q].isPlain() && st[(size_t)q].text == "EXC") {
                    st.erase(st.begin() + q);
                    break;
                }
            }
            i++;
            continue;
        }
        if (op == "PUSH_EXC_INFO") {
            push(RVal::plain("EXC"));
            i++;
            continue;
        }
        if (op == "UNPACK_SEQUENCE" && !pendingActive) {
            std::string tgt;
            int ni = unpackTargets(i + 1, (int)o.arg, tgt);
            if (ni > i + 1 && !tgt.empty()) {
                std::string v = rvText(pop(), *al);
                emit(tgt + " = " + v);
                i = ni;
                continue;
            }
        }
        if (op == "UNPACK_SEQUENCE") {
            std::string v = rvText(pop(), *al);
            pendingActive = true;
            pendingStar = -1;
            pendingCount = (int)o.arg;
            pendingExpr = v;
            pendingTargets.clear();
            i++;
            continue;
        }
        if (op == "BUILD_LIST") {
            int k = (int)o.arg;
            RVal v = RVal::of("LIST", "");
            for (int q = 0; q < k; q++) v.items.push_back(rvText(pop(), *al));
            std::reverse(v.items.begin(), v.items.end());
            push(v);
            i++;
            continue;
        }
        if (op == "BUILD_CONST_KEY_MAP") {
            int k = (int)o.arg;
            RVal keysRv = pop();
            std::vector<std::string> vals;
            for (int q = 0; q < k; q++) vals.insert(vals.begin(), rvText(pop(), *al));
            std::vector<std::string> keys;
            if (keysRv.items.size() == (size_t)k) {
                for (auto& it : keysRv.items) keys.push_back(it);
            } else {
                std::string t = keysRv.text;
                if (t.size() >= 2 && t.front() == '(' && t.back() == ')') t = t.substr(1, t.size() - 2);
                size_t p = 0;
                while (p < t.size() && (int)keys.size() < k) {
                    size_t c = t.find(',', p);
                    std::string piece = strStrip(c == std::string::npos ? t.substr(p) : t.substr(p, c - p));
                    if (!piece.empty()) keys.push_back(piece);
                    if (c == std::string::npos) break;
                    p = c + 1;
                }
            }
            std::string s = "{";
            for (size_t q = 0; q < vals.size(); q++) {
                if (q) s += ", ";
                s += (q < keys.size() ? keys[q] : std::string("??")) + ": " + (vals[q].empty() ? std::string("None") : vals[q]);
            }
            s += "}";
            push(RVal::of("DICT", s));
            i++;
            continue;
        }
        if (op == "BUILD_TUPLE") {
            int k = (int)o.arg;
            std::vector<std::string> items;
            std::vector<std::string> kinds;
            for (int q = 0; q < k; q++) { RVal z = pop(); items.push_back(rvText(z, *al)); kinds.push_back(z.kind + "|" + z.text); }
            std::reverse(items.begin(), items.end());
            std::string s = "(";
            for (size_t q = 0; q < items.size(); q++) {
                if (q) s += ", ";
                s += items[q].empty() ? "??" : items[q];
            }
            s += ")";
            push(RVal::of("VAL", s));
            i++;
            continue;
        }
        if (op == "BUILD_SLICE") {
            int k = (int)o.arg;
            if (k == 0) k = 2;
            std::vector<std::string> items;
            for (int q = 0; q < k; q++) items.push_back(rvText(pop(), *al));
            std::reverse(items.begin(), items.end());
            bool anyNone = false;
            for (auto& it : items) if (it == "None") anyNone = true;
            if (anyNone) for (auto& it : items) if (it == "None") it = "";
            std::string s;
            for (size_t q = 0; q < items.size(); q++) {
                if (q) s += ":";
                s += items[q];
            }
            push(RVal::of("VAL", s));
            i++;
            continue;
        }
        if (op == "UNARY_NEGATIVE") {
            std::string a = rvText(pop(), *al);
            push(RVal::of("VAL", "(-" + a + ")"));
            i++;
            continue;
        }
        if (op == "UNARY_NOT") {
            std::string a = rvText(pop(), *al);
            push(RVal::of("VAL", "(not " + a + ")"));
            i++;
            continue;
        }
        if (op == "UNARY_INVERT") {
            std::string a = rvText(pop(), *al);
            push(RVal::of("VAL", "(~" + a + ")"));
            i++;
            continue;
        }
        if (startsWith(op, "BINARY_SUBSCR")) {
            std::string b = rvText(pop(), *al);
            std::string a = rvText(pop(), *al);
            push(RVal::of("VAL", a + "[" + b + "]"));
            i++;
            continue;
        }
        if (startsWith(op, "POP_JUMP_IF")) {
            int r = handleJump(i, end);
            i = r;
            continue;
        }
        emit("?? " + op + " " + ar);
        i++;
    }
    return i;
}

}
