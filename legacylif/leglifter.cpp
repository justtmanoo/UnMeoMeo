#include "leglifter.hpp"
#include "legjunk.hpp"
#include "../evalmini/lambdadecode.hpp"
#include <cmath>
#include <set>

namespace unmeo {

static const long long kFoldLimit = 256LL * 1024 * 1024;

static size_t seqLen(const Value& v) {
    if (v.tag == 4) return v.s.size();
    if (v.tag == 5) return v.raw.size();
    if (v.seq) return v.seq->items.size() * 16;
    return 16;
}

static std::string decimalAdd(const std::string& a, const std::string& b) {
    bool na = !a.empty() && a[0] == '-', nb = !b.empty() && b[0] == '-';
    std::string x = na ? a.substr(1) : a, y = nb ? b.substr(1) : b;
    std::string r;
    if (na == nb) {
        int c = 0;
        std::string t;
        int i2 = (int)x.size() - 1, j2 = (int)y.size() - 1;
        while (i2 >= 0 || j2 >= 0 || c) {
            int d = c;
            if (i2 >= 0) d += x[i2--] - '0';
            if (j2 >= 0) d += y[j2--] - '0';
            c = d / 10;
            t += (char)('0' + d % 10);
        }
        r.assign(t.rbegin(), t.rend());
        if (na && r != "0") r = "-" + r;
    } else {
        bool gt = decimalGreaterThan(x, y);
        const std::string& L = gt ? x : y;
        const std::string& S = gt ? y : x;
        int c = 0;
        std::string t;
        int i2 = (int)L.size() - 1, j2 = (int)S.size() - 1;
        while (i2 >= 0) {
            int d = L[i2--] - '0' - c;
            if (j2 >= 0) d -= S[j2--] - '0';
            if (d < 0) { d += 10; c = 1; } else c = 0;
            t += (char)('0' + d);
        }
        r.assign(t.rbegin(), t.rend());
        size_t z = r.find_first_not_of('0');
        r = z == std::string::npos ? "0" : r.substr(z);
        if (r != "0" && ((na && gt) || (nb && !gt))) r = "-" + r;
    }
    return r;
}

static bool isNum(const Value& v) { return v.tag == 1 || v.tag == 2 || v.tag == 3; }

static double asDouble(const Value& v) {
    if (v.tag == 3) return v.d;
    if (v.tag == 1) return v.b ? 1.0 : 0.0;
    if (v.tag == 2) return v.s.empty() ? (double)v.i : std::stod(v.s);
    return 0.0;
}

static long long asLL(const Value& v) {
    if (v.tag == 1) return v.b ? 1 : 0;
    if (v.tag == 2) return v.s.empty() ? v.i : std::stoll(v.s);
    if (v.tag == 3) return (long long)v.d;
    return 0;
}


static bool valEqRec(const Value& a, const Value& b) {
    bool na = a.tag == 0, nb = b.tag == 0;
    if (na || nb) return na && nb;
    if (isNum(a) && isNum(b)) {
        if (a.tag == 3 || b.tag == 3) return asDouble(a) == asDouble(b);
        if (!a.s.empty() || !b.s.empty()) return a.s == b.s;
        return asLL(a) == asLL(b);
    }
    if (a.tag != b.tag) return false;
    if (a.tag == 4 || a.tag == 5) return a.s == b.s && a.raw == b.raw;
    if (a.tag == 18) return a.s == b.s;
    if (a.tag == 6 || a.tag == 7) {
        if (!a.seq || !b.seq || a.seq->items.size() != b.seq->items.size()) return false;
        for (size_t q = 0; q < a.seq->items.size(); q++) if (!valEqRec(a.seq->items[q], b.seq->items[q])) return false;
        return true;
    }
    if (a.tag == 8) {
        if (!a.dict || !b.dict || a.dict->pairs.size() != b.dict->pairs.size()) return false;
        for (size_t q = 0; q < a.dict->pairs.size(); q++) {
            if (!valEqRec(a.dict->pairs[q].first, b.dict->pairs[q].first)) return false;
            if (!valEqRec(a.dict->pairs[q].second, b.dict->pairs[q].second)) return false;
        }
        return true;
    }
    return a.code == b.code;
}

bool valEqPython(const Value& a, const Value& b, bool& ok) {
    ok = true;
    return valEqRec(a, b);
}

static int seqCmp(const std::vector<Value>& x, const std::vector<Value>& y, bool& ok) {
    size_t m = x.size() < y.size() ? x.size() : y.size();
    for (size_t q = 0; q < m; q++) {
        if (!valEqRec(x[q], y[q])) {
            bool o2 = true;
            if (valLtPython(x[q], y[q], o2) && o2) return -1;
            bool o3 = true;
            if (valLtPython(y[q], x[q], o3) && o3) return 1;
            ok = false;
            return 0;
        }
    }
    if (x.size() == y.size()) return 0;
    return x.size() < y.size() ? -1 : 1;
}

bool valLtPython(const Value& a, const Value& b, bool& ok) {
    ok = true;
    if (isNum(a) && isNum(b)) {
        if (a.tag == 3 || b.tag == 3) return asDouble(a) < asDouble(b);
        if (!a.s.empty() || !b.s.empty()) {
            bool neg = !a.s.empty() && a.s[0] == '-';
            bool negb = !b.s.empty() && b.s[0] == '-';
            if (neg != negb) return neg;
            std::string x = neg ? a.s.substr(1) : a.s, y = neg ? b.s.substr(1) : b.s;
            if (x.size() != y.size()) return neg ? x.size() > y.size() : x.size() < y.size();
            return neg ? x > y : x < y;
        }
        return asLL(a) < asLL(b);
    }
    if (a.tag == 4 && b.tag == 4) { int c = a.s.compare(b.s); return c < 0; }
    if (a.tag == 5 && b.tag == 5) {
        size_t m = a.raw.size() < b.raw.size() ? a.raw.size() : b.raw.size();
        for (size_t q = 0; q < m; q++) if (a.raw[q] != b.raw[q]) return a.raw[q] < b.raw[q];
        return a.raw.size() < b.raw.size();
    }
    if ((a.tag == 6 || a.tag == 7) && a.tag == b.tag && a.seq && b.seq) return seqCmp(a.seq->items, b.seq->items, ok) < 0;
    ok = false;
    return false;
}

Value valArithPython(const std::string& op, const Value& a, const Value& b, bool& ok) {
    ok = true;
    if (op == "+") {
        if (isNum(a) && isNum(b)) {
            if (a.tag == 3 || b.tag == 3) return Value::makeFloat(asDouble(a) + asDouble(b));
            if (!a.s.empty() || !b.s.empty()) {
                std::string r = decimalAdd(a.s.empty() ? valueDecimal(a) : a.s, b.s.empty() ? valueDecimal(b) : b.s);
                if (r.size() > 18) { Value v; v.tag = 2; v.s = r; return v; }
                return Value::makeInt(std::stoll(r));
            }
            return Value::makeInt(asLL(a) + asLL(b));
        }
        if (a.tag == 4 && b.tag == 4) {
            if (a.s.size() + b.s.size() > kFoldLimit) { ok = false; return Value::none(); }
            return Value::makeStr(a.s + b.s);
        }
        if (a.tag == 5 && b.tag == 5) {
            std::vector<unsigned char> r = a.raw;
            r.insert(r.end(), b.raw.begin(), b.raw.end());
            return Value::makeBytes(r);
        }
        if ((a.tag == 6 || a.tag == 7) && a.tag == b.tag && a.seq && b.seq) {
            Value r = Value::makeSeq(a.tag);
            r.seq->items = a.seq->items;
            r.seq->items.insert(r.seq->items.end(), b.seq->items.begin(), b.seq->items.end());
            return r;
        }
        ok = false;
        return Value::none();
    }
    if (isNum(a) && isNum(b)) {
        if (op == "-") {
            if (a.tag == 3 || b.tag == 3) return Value::makeFloat(asDouble(a) - asDouble(b));
            return Value::makeInt(asLL(a) - asLL(b));
        }
        if (op == "*") {
            if (a.tag == 3 || b.tag == 3) return Value::makeFloat(asDouble(a) * asDouble(b));
            return Value::makeInt(asLL(a) * asLL(b));
        }
        if (op == "|") return Value::makeInt(asLL(a) | asLL(b));
        if (op == "&") return Value::makeInt(asLL(a) & asLL(b));
        if (op == "%") {
            if (!b.truth()) { ok = false; return Value::none(); }
            if (a.tag == 3 || b.tag == 3) return Value::makeFloat(std::fmod(asDouble(a), asDouble(b)));
            long long x = asLL(a), y = asLL(b), r = x % y;
            if (r != 0 && ((r < 0) != (y < 0))) r += y;
            return Value::makeInt(r);
        }
        if (op == "//") {
            if (!b.truth()) { ok = false; return Value::none(); }
            if (a.tag == 3 || b.tag == 3) return Value::makeFloat(std::floor(asDouble(a) / asDouble(b)));
            long long x = asLL(a), y = asLL(b), r = x / y;
            if ((x % y != 0) && ((x < 0) != (y < 0))) r--;
            return Value::makeInt(r);
        }
        if (op == "**") {
            if (a.tag == 3 || b.tag == 3 || asLL(b) < 0 || asLL(b) > 64) return Value::makeFloat(std::pow(asDouble(a), asDouble(b)));
            return Value::makeInt((long long)std::pow((double)asLL(a), (double)asLL(b)));
        }
    }
    if (op == "*") {
        long long rep = 0;
        const Value* seqv = nullptr;
        if (a.tag == 2 && (b.tag == 4 || b.tag == 5 || b.tag == 6 || b.tag == 7)) { rep = asLL(a); seqv = &b; }
        else if (b.tag == 2 && (a.tag == 4 || a.tag == 5 || a.tag == 6 || a.tag == 7)) { rep = asLL(b); seqv = &a; }
        if (seqv) {
            if (rep < 0 || (rep > 0 && (long long)seqLen(*seqv) > kFoldLimit / (rep ? rep : 1))) { ok = false; return Value::none(); }
            if (seqv->tag == 4) {
                std::string r;
                for (long long q = 0; q < rep; q++) r += seqv->s;
                return Value::makeStr(r);
            }
            if (seqv->tag == 5) {
                std::vector<unsigned char> r;
                for (long long q = 0; q < rep; q++) r.insert(r.end(), seqv->raw.begin(), seqv->raw.end());
                return Value::makeBytes(r);
            }
            Value r = Value::makeSeq(seqv->tag);
            for (long long q = 0; q < rep; q++) r.seq->items.insert(r.seq->items.end(), seqv->seq->items.begin(), seqv->seq->items.end());
            return r;
        }
    }
    ok = false;
    return Value::none();
}

Lifter::Lifter(LegFn* f)
    : fn(f), ops(&f->ops), n((int)f->ops.size()), inLoop(false), loopEnd(-1), whileDepth(0), liftDepth(0),
      unpackN(0), unpackLeft(0) {
    visited.assign((size_t)n + 1, 0);
    loopHeaders.assign((size_t)n + 1, 0);
    detectLoops();
}

void Lifter::detectLoops() {
    for (int i = 0; i < n; i++) {
        const LegOp& o = ops->at((size_t)i);
        if (o.opname == "JUMP_BACKWARD" || o.opname == "JUMP_BACKWARD_NO_INTERRUPT") {
            if (o.argval.tag != 2) continue;
            int t = fn->idx(o.argval.i);
            if (t >= 0 && t <= i) loopHeaders[(size_t)t] = 1;
        }
    }
}

int Lifter::findIdx(long long off) const { return fn->idx(off); }

LegValPtr Lifter::pop() {
    if (stack.empty()) return mkConst(Value::none());
    LegValPtr v = stack.back();
    stack.pop_back();
    return v;
}

void Lifter::push(LegValPtr v) {
    if (v->kind == "cmp" && v->parts.size() == 2) {
        LegValPtr l = v->parts[0], r = v->parts[1];
        if (l.get() != r.get() && l->kind == "const" && r->kind == "const") {
            const std::string& o = v->op;
            bool ok = true;
            bool res = false;
            if (o == "==") res = valEqPython(l->val, r->val, ok);
            else if (o == "!=") {
                res = !valEqPython(l->val, r->val, ok);
            } else if (o == "<") res = valLtPython(l->val, r->val, ok);
            else if (o == "<=") {
                bool o1 = true, o2 = true;
                bool lt = valLtPython(l->val, r->val, o1);
                bool eq = valEqPython(l->val, r->val, o2);
                ok = o1 && o2;
                res = lt || eq;
            } else if (o == ">") res = valLtPython(r->val, l->val, ok);
            else if (o == ">=") {
                bool o1 = true, o2 = true;
                bool lt = valLtPython(r->val, l->val, o1);
                bool eq = valEqPython(l->val, r->val, o2);
                ok = o1 && o2;
                res = lt || eq;
            } else ok = false;
            if (ok) v = mkConst(Value::makeBool(res));
        }
    }
    if (v->kind == "binop" && v->parts.size() == 2) {
        LegValPtr l = v->parts[0], r = v->parts[1];
        if (l->kind == "const" && r->kind == "const") {
            const std::string& o = v->op;
            if (o == "+" || o == "-" || o == "*" || o == "|" || o == "&" || o == "%" || o == "//" || o == "**") {
                bool ok = true;
                Value res = valArithPython(o, l->val, r->val, ok);
                if (ok) v = mkConst(res);
            }
        }
    }
    if (v->kind == "not" && !v->parts.empty() && v->parts[0]->kind == "const") v = mkConst(Value::makeBool(!v->parts[0]->val.truth()));
    if (v->kind == "not" && !v->parts.empty() && v->parts[0]->kind == "not") v = v->parts[0]->parts[0];
    stack.push_back(v);
}

LegValPtr Lifter::decodeOpConst(const LegOp& o) {
    const Value& v = o.argval;
    if (v.isCode()) {
        Value d = decodeLambdaLegacy(v.code);
        if (isJunkValue(d)) return mkVal("lambda_unknown");
        return mkConst(d);
    }
    if (v.tag == 5 && v.raw.size() >= 10) {
        static const char pre[] = "0xFFFFFFFF/";
        bool hp = true;
        for (int q = 0; q < 10; q++) if (v.raw[(size_t)q] != (unsigned char)pre[q]) hp = false;
        if (hp) return mkConst(jianBytesToInt(v.raw));
    }
    return mkConst(v);
}

std::vector<LegStmtPtr> Lifter::lift(int startI, int stopI, bool il, bool keepStack) {
    std::vector<LegValPtr> savedStack = stack;
    std::vector<LegStmtPtr> savedStmts = stmts;
    stack.clear();
    stmts.clear();
    int i = startI;
    int guard = 0;
    while (startI <= i && i < stopI) {
        guard++;
        if (guard > 200000) break;
        visited[(size_t)i] = 1;
        long long nxt = step(i, stopI, il);
        if (nxt < 0) break;
        if (nxt == i) break;
        i = (int)nxt;
    }
    std::vector<LegStmtPtr> out = stmts;
    if (keepStack) return out;
    stack = savedStack;
    stmts = savedStmts;
    return out;
}

}
