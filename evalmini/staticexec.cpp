#include "staticexec.hpp"
#include "safebuiltins.hpp"
#include "strops.hpp"
#include "lambdadecode.hpp"
#include "aliasfold.hpp"
#include <algorithm>
#include <cstring>
#include <cstdio>

namespace unmeo {

static const int kMaxDepth = 32;
static const long kMaxSteps = 200000;
enum { kTagNull = 13, kTagBound = 14, kTagSlice = 15, kTagFn = 16, kTagIter = 17, kTagJunk = 19 };

static std::string kKy = "309485009821345068724781055";
static std::string kHuge = "3333333333333333333333333333333333333333333333333333333333242422222222222222222722222233";

EvalEnv::EvalEnv() : local(nullptr), aliases(nullptr), depth(0) {}

std::unordered_map<std::string, Value>& EvalEnv::global() {
    if (!globalRef) globalRef = std::make_shared<std::unordered_map<std::string, Value>>();
    return *globalRef;
}
EvalResult::EvalResult() : ok(false) {}

EvalResult callValue(const Value& fn, std::vector<Value> argv, EvalEnv& env);
bool callRole(const std::string& nm, const std::vector<Value>& argv, const AliasState& al, Value& out);

namespace {

struct Frame {
    std::shared_ptr<PyCode> co;
    std::vector<Ins> ins;
    std::unordered_map<std::string, Value> vars;
    std::unordered_map<int, int> offIdx;
    std::vector<Value> stack;
    EvalEnv* env;
    bool failed;

    Frame(const std::shared_ptr<PyCode>& c, EvalEnv& e)
        : co(c), ins(decodeInsns(c, c->minor)), env(&e), failed(false) {
        for (size_t k = 0; k < ins.size(); k++) offIdx[ins[k].off] = (int)k;
    }

    int idxOf(long long off) {
        auto it = offIdx.find((int)off);
        return it == offIdx.end() ? -1 : it->second;
    }

    Value pop() {
        if (stack.empty()) {
            failed = true;
            return Value::none();
        }
        Value v = stack.back();
        stack.pop_back();
        return v;
    }

    Value* lookup(const std::string& n) {
        auto it = vars.find(n);
        if (it != vars.end()) return &it->second;
        if (env->local) {
            auto lt = env->local->find(n);
            if (lt != env->local->end()) return &lt->second;
        }
        auto gt = env->global().find(n);
        if (gt != env->global().end()) return &gt->second;
        if (env->aliases && env->aliases->sharedGlobals) {
            for (auto& pr : env->aliases->sharedGlobals->pairs) {
                if (pr.first.isStr() && pr.first.s == n) return &pr.second;
            }
        }
        return nullptr;
    }
};

Value makeNull() { Value v; v.tag = kTagNull; return v; }
Value makeFn(const std::shared_ptr<PyCode>& c) { Value v; v.tag = kTagFn; v.code = c; return v; }

Value makeBound(const std::string& meth, const Value& self) {
    Value v;
    v.tag = kTagBound;
    v.nameval = meth;
    v.recv = std::make_shared<Value>(self);
    return v;
}

Value makeSlice(const Value& a, const Value& b, const Value& c) {
    Value v;
    v.tag = kTagSlice;
    v.s = (a.isNone() ? "" : std::to_string(a.asInt())) + ":"
        + (b.isNone() ? "" : std::to_string(b.asInt())) + ":"
        + (c.isNone() ? "" : std::to_string(c.asInt()));
    return v;
}

void parseSlice(const std::string& s, Value& a, Value& b, Value& c) {
    size_t p1 = s.find(':');
    size_t p2 = s.find(':', p1 + 1);
    std::string sa = s.substr(0, p1);
    std::string sb = s.substr(p1 + 1, p2 - p1 - 1);
    std::string sc = s.substr(p2 + 1);
    a = sa.empty() ? Value::none() : Value::makeInt(std::stoll(sa));
    b = sb.empty() ? Value::none() : Value::makeInt(std::stoll(sb));
    c = sc.empty() ? Value::none() : Value::makeInt(std::stoll(sc));
}


static bool leafSum(const std::shared_ptr<PyCode>& c, bool ky, long long& out, int depth) {
    if (depth > 8) return false;
    static const std::string pre = "0xFFFFFFFF/";
    for (auto& x : decodeInsns(c, c->minor)) {
        if (x.op != "LOAD_CONST" || x.constval.tag != 5) continue;
        const std::vector<unsigned char>& b = x.constval.raw;
        if (b.size() < pre.size() || memcmp(b.data(), pre.data(), pre.size()) != 0) continue;
        std::string dec = bytesToDecimal(b, pre.size());
        std::string adj = dec;
        if (ky) {
            std::string d = decimalSub(dec, kKy);
            if (!d.empty() && d[0] != '-') adj = d;
        }
        if (decimalGreaterThan(adj, "2147483647")) return false;
        long long n = 0;
        for (char ch : adj) n = n * 10 + (ch - '0');
        out += n;
    }
    for (auto& k : c->consts) if (k.isCode() && !leafSum(k.code, ky, out, depth + 1)) return false;
    return true;
}

static bool hasRole(const std::shared_ptr<PyCode>& c, const AliasState* al, const char* role, int depth) {
    if (depth > 8) return false;
    for (auto& n : c->names) {
        if (al) {
            auto it = al->primRoles.find(n);
            if (it != al->primRoles.end() && it->second == role) return true;
        }
    }
    for (auto& k : c->consts) if (k.isCode() && hasRole(k.code, al, role, depth + 1)) return true;
    return false;
}

static void forceThunks(Value& l, Value& r, EvalEnv& env) {
    Value* pair[2] = {&l, &r};
    for (int k = 0; k < 2; k++) {
        Value& v = *pair[k];
        bool zeroFn = (v.tag == kTagFn && v.code && v.code->argcount == 0) || v.tag == 18;
        if (zeroFn) {
            EvalResult sub = callValue(v, {}, env);
            if (sub.ok && !isJunkValue(sub.val)) v = sub.val;
            continue;
        }
        if (v.tag == kTagFn && v.code) {
            long long sum = 0;
            if (leafSum(v.code, hasRole(v.code, env.aliases, "ky", 0), sum, 0) && sum != 0) v = Value::makeInt(sum);
        }
    }
}

EvalResult runFrame(Frame& fr) {
    EvalResult res;
    int i = 0;
    int n = (int)fr.ins.size();
    long steps = 0;
    while (i >= 0 && i < n) {
        if (++steps > kMaxSteps) return res;
        const Ins& x = fr.ins[i];
        const std::string& op = x.op;
        i++;
        if (op == "RESUME" || op == "NOP" || op == "EXTENDED_ARG" || op == "CACHE"
                || op == "PRECALL" || op == "MAKE_CELL" || op == "COPY_FREE_VARS"
                || op == "RETURN_GENERATOR" || op == "SETUP_ANNOTATIONS"
                || op == "NOT_TAKEN" || op == "POP_ITER" || op == "TO_BOOL"
                || op == "END_FOR" || op == "POP_BLOCK" || op == "PUSH_EXC_INFO"
                || op == "LOAD_CLOSURE") {
            continue;
        }
        if (op == "POP_TOP") {
            if (!fr.stack.empty()) fr.stack.pop_back();
            continue;
        }
        if (op == "SWAP") {
            size_t a = fr.stack.size();
            if (x.argint < 0 || a <= (size_t)x.argint) return res;
            std::swap(fr.stack[a - 1 - x.argint], fr.stack[a - 1]);
            continue;
        }
        if (op == "COPY") {
            size_t a = fr.stack.size();
            if (x.argint < 0 || a <= (size_t)x.argint) return res;
            fr.stack.push_back(fr.stack[a - 1 - x.argint]);
            continue;
        }
        if (op == "LOAD_CONST" || op == "LOAD_SMALL_INT") {
            fr.stack.push_back(x.constval);
            continue;
        }
        if (op == "RETURN_VALUE") {
            fr.failed = false;
            res.val = fr.pop();
            res.ok = !fr.failed;
            if (res.val.tag == kTagJunk) res.ok = false;
            return res;
        }
        if (op == "RETURN_CONST") {
            res.val = x.constval;
            res.ok = true;
            return res;
        }
        if (op == "LOAD_FAST" || op == "LOAD_FAST_CHECK" || op == "LOAD_FAST_BORROW"
                || op == "LOAD_DEREF" || op == "LOAD_FAST_AND_CLEAR") {
            Value* v = fr.lookup(x.nameval);
            if (!v) return res;
            fr.stack.push_back(*v);
            continue;
        }
        if (op == "STORE_FAST" || op == "STORE_DEREF") {
            fr.vars[x.nameval] = fr.pop();
            continue;
        }
        if (op == "LOAD_NAME" || op == "LOAD_GLOBAL" || op == "LOAD_FROM_DICT_OR_GLOBALS") {
            Value* v = fr.lookup(x.nameval);
            if (v) {
                fr.stack.push_back(*v);
                continue;
            }
            const AliasState* al = fr.env->aliases;
            if (al) {
                auto pr = al->primRoles.find(x.nameval);
                if (pr != al->primRoles.end()) {
                    Value r = Value::makeStr(pr->second);
                    r.tag = 18;
                    r.nameval = x.nameval;
                    fr.stack.push_back(r);
                    continue;
                }
                auto gv = al->globalValues.find(x.nameval);
                if (gv != al->globalValues.end()) {
                    fr.stack.push_back(gv->second);
                    continue;
                }
                auto gc = al->globalCodes.find(x.nameval);
                if (gc != al->globalCodes.end()) {
                    fr.stack.push_back(makeFn(gc->second));
                    continue;
                }
            }
            Value nm = Value::makeStr(x.nameval);
            nm.tag = 18;
            nm.nameval = x.nameval;
            fr.stack.push_back(nm);
            continue;
        }
        if (op == "STORE_NAME" || op == "STORE_GLOBAL") {
            fr.env->global()[x.nameval] = fr.pop();
            continue;
        }
        if (op == "PUSH_NULL") {
            fr.stack.push_back(makeNull());
            continue;
        }
        if (op == "LOAD_ATTR") {
            Value obj = fr.pop();
            if (!obj.isStr() && !obj.isSeq()) return res;
            fr.stack.push_back(makeBound(x.nameval, obj));
            continue;
        }
        if (op == "MAKE_FUNCTION") {
            int flag = (int)x.argint;
            if (flag & 0x01) fr.pop();
            if (flag & 0x02) fr.pop();
            if (flag & 0x04) fr.pop();
            Value c = fr.pop();
            if (!c.isCode()) return res;
            fr.stack.push_back(makeFn(c.code));
            continue;
        }
        if (op == "CALL" || op == "CALL_FUNCTION" || op == "CALL_METHOD") {
            int cnt = (int)x.argint;
            std::vector<Value> argv;
            for (int k = 0; k < cnt; k++) argv.insert(argv.begin(), fr.pop());
            Value fn = fr.pop();
            if (fn.tag == kTagNull) fn = fr.pop();
            while (!fr.stack.empty() && fr.stack.back().tag == kTagNull) fr.stack.pop_back();
            fr.failed = false;
            if (cnt == 0 && fn.tag < 6) {
                fr.stack.push_back(fn);
                continue;
            }
            if (fn.tag == kTagBound) {
                return res;
            }
            if (fn.tag == 18 && fr.env->aliases) {
                Value r;
                if (callRole(fn.nameval, argv, *fr.env->aliases, r)) {
                    fr.stack.push_back(r);
                    continue;
                }
            }
            EvalResult sub = callValue(fn, argv, *fr.env);
            if (!sub.ok) return res;
            fr.stack.push_back(sub.val);
            continue;
        }
        if (op == "BINARY_OP") {
            Value r = fr.pop();
            Value l = fr.pop();
            if (l.tag == kTagFn || l.tag == 18 || r.tag == kTagFn || r.tag == 18) forceThunks(l, r, *fr.env);
            std::string bop = binopStr((int)x.argint);
            if (bop == "subscript") {
                if (l.tag == kTagJunk || r.tag == kTagJunk) {
                    Value j;
                    j.tag = kTagJunk;
                    fr.stack.push_back(j);
                    continue;
                }
                if (r.tag == kTagSlice) {
                    Value a, b, c;
                    parseSlice(r.s, a, b, c);
                    fr.stack.push_back(sliceValue(l, a, b, c));
                } else {
                    Value sub = subscriptValue(l, r);
                    if (sub.isNone() && l.isDict()) {
                        sub.tag = kTagJunk;
                    }
                    fr.stack.push_back(sub);
                }
                continue;
            }
            Value out;
            bool okb = true;
            if (bop == "+=" || bop == "-=") {
                std::string base = bop.substr(0, 1);
                bop = base;
            }
            if (bop == "+" && (l.tag == kTagJunk || r.tag == kTagJunk)) {
                Value j;
                j.tag = kTagJunk;
                fr.stack.push_back(j);
                continue;
            }
            if (bop == "+") {
                if (l.isStr() && r.isStr()) out = Value::makeStr(l.s + r.s);
                else if (l.isInt() && r.isInt()) out = Value::makeInt(l.i + r.i);
                else if (l.tag == 5 && r.tag == 5) {
                    out = l;
                    out.raw.insert(out.raw.end(), r.raw.begin(), r.raw.end());
                } else if (l.isSeq() && r.isSeq() && l.seq && r.seq) {
                    out = l;
                    out.seq = std::make_shared<Seq>(*l.seq);
                    out.seq->items.insert(out.seq->items.end(), r.seq->items.begin(), r.seq->items.end());
                } else okb = false;
            } else if (bop == "*") {
                if (l.isStr() && r.isInt() && r.i >= 0 && r.i < 100000) {
                    std::string s;
                    for (long long k = 0; k < r.i; k++) s += l.s;
                    out = Value::makeStr(s);
                } else if (l.isInt() && r.isInt()) out = Value::makeInt(l.i * r.i);
                else okb = false;
            } else if (bop == "-") {
                if (l.isInt() && r.isInt()) out = Value::makeInt(l.i - r.i);
                else okb = false;
            } else if (bop == "//") {
                if (l.isInt() && r.isInt() && r.i != 0) out = Value::makeInt(l.i / r.i);
                else okb = false;
            } else if (bop == "%") {
                if (l.isInt() && r.isInt() && r.i != 0) out = Value::makeInt(pyMod(l.i, r.i));
                else okb = false;
            } else if (bop == "**") {
                if (l.isInt() && r.isInt() && r.i >= 0 && r.i < 40) {
                    long long p = 1;
                    for (int k = 0; k < r.i; k++) p *= l.i;
                    out = Value::makeInt(p);
                } else okb = false;
            } else if (bop == "&" || bop == "|" || bop == "^" || bop == ">>" || bop == "<<") {
                if (l.isInt() && r.isInt()) {
                    long long a = l.i, b = r.i;
                    if (bop == "&") out = Value::makeInt(a & b);
                    else if (bop == "|") out = Value::makeInt(a | b);
                    else if (bop == "^") out = Value::makeInt(a ^ b);
                    else if (bop == ">>") out = Value::makeInt(b < 0 || b > 63 ? 0 : a >> b);
                    else if (b < 0 || b > 62) okb = false;
                    else out = Value::makeInt(a << b);
                } else okb = false;
            } else okb = false;
            if (!okb) {
                Value j;
                j.tag = kTagJunk;
                out = j;
            }
            fr.stack.push_back(out);
            continue;
        }
        if (op == "COMPARE_OP") {
            Value r = fr.pop();
            Value l = fr.pop();
            if (l.tag == kTagFn || l.tag == 18 || r.tag == kTagFn || r.tag == 18) forceThunks(l, r, *fr.env);
            std::string c = x.nameval;
            bool okc = true;
            bool rv = false;
            if (c == "==") rv = valEqual(l, r);
            else if (c == "!=") rv = !valEqual(l, r);
            else if (c == "<" || c == "<=" || c == ">" || c == ">=") {
                if (l.isInt() && r.isInt()) {
                    if (c == "<") rv = l.i < r.i;
                    else if (c == "<=") rv = l.i <= r.i;
                    else if (c == ">") rv = l.i > r.i;
                    else rv = l.i >= r.i;
                } else if (l.isStr() && r.isStr()) {
                    int d = l.s.compare(r.s);
                    if (c == "<") rv = d < 0;
                    else if (c == "<=") rv = d <= 0;
                    else if (c == ">") rv = d > 0;
                    else rv = d >= 0;
                } else okc = false;
            } else okc = false;
            if (!okc) rv = (c == "!=");
            if (l.tag == kTagJunk || r.tag == kTagJunk) rv = (c == "!=");
            fr.stack.push_back(Value::makeBool(rv));
            continue;
        }
        if (op == "IS_OP" || op == "CONTAINS_OP") {
            Value r = fr.pop();
            Value l = fr.pop();
            bool rv = false;
            bool okc = true;
            if (op == "IS_OP") {
                if (l.isNone() && r.isNone()) rv = true;
                else if (l.tag == 1 && r.tag == 1) rv = (l.b == r.b);
                if (x.argint & 1) rv = !rv;
            } else {
                if (r.isSeq() && r.seq) {
                    for (auto& it : r.seq->items) if (valEqual(l, it)) { rv = true; break; }
                } else if (r.isStr() && l.isStr()) rv = r.s.find(l.s) != std::string::npos;
                else okc = false;
                if (x.argint & 1) rv = !rv;
            }
            if (!okc) return res;
            fr.stack.push_back(Value::makeBool(rv));
            continue;
        }
        if (op == "BUILD_TUPLE" || op == "BUILD_LIST" || op == "BUILD_MAP") {
            int cnt = (int)x.argint;
            if (op == "BUILD_MAP") {
                Value m = Value::makeDict();
                std::vector<Value> kv;
                for (int k = 0; k < cnt * 2; k++) kv.insert(kv.begin(), fr.pop());
                for (int k = 0; k < cnt; k++) m.dict->pairs.push_back(Pair{kv[(size_t)k * 2], kv[(size_t)k * 2 + 1]});
                fr.stack.push_back(m);
                continue;
            }
            Value s = Value::makeSeq(op == "BUILD_LIST" ? '[' : '(');
            std::vector<Value> kv;
            for (int k = 0; k < cnt; k++) kv.insert(kv.begin(), fr.pop());
            s.seq->items = kv;
            fr.stack.push_back(s);
            continue;
        }
        if (op == "BINARY_SUBSCR") {
            Value idx = fr.pop();
            Value obj = fr.pop();
            if (idx.tag == kTagSlice) {
                Value a, b, c;
                parseSlice(idx.s, a, b, c);
                fr.stack.push_back(sliceValue(obj, a, b, c));
            } else {
                fr.stack.push_back(subscriptValue(obj, idx));
            }
            continue;
        }
        if (op == "BINARY_SLICE") {
            Value en = fr.pop();
            Value st = fr.pop();
            Value obj = fr.pop();
            fr.stack.push_back(sliceValue(obj, st, en, Value::none()));
            continue;
        }
        if (op == "BUILD_SLICE") {
            int cnt = (int)x.argint;
            Value c = cnt == 3 ? fr.pop() : Value::none();
            Value b = cnt >= 2 ? fr.pop() : Value::none();
            Value a = fr.pop();
            fr.stack.push_back(makeSlice(a, b, c));
            continue;
        }
        if (op == "LIST_APPEND") {
            if ((int)fr.stack.size() < (int)x.argint + 2) return res;
            Value v = fr.pop();
            Value& arr = fr.stack[fr.stack.size() - (size_t)x.argint];
            if (arr.tag == 7 && arr.seq) arr.seq->items.push_back(v);
            continue;
        }
        if (op == "UNPACK_SEQUENCE") {
            int cnt = (int)x.argint;
            Value v = fr.pop();
            if (!v.isSeq() || !v.seq || (int)v.seq->items.size() != cnt) return res;
            for (int k = cnt - 1; k >= 0; k--) fr.stack.push_back(v.seq->items[(size_t)k]);
            continue;
        }
        if (op == "POP_JUMP_IF_FALSE" || op == "POP_JUMP_IF_TRUE") {
            Value t = fr.pop();
            if (fr.failed || t.tag > 11 || t.tag == kTagJunk) return res;
            bool want = (op == "POP_JUMP_IF_TRUE");
            if (t.truth() == want) {
                int ti = fr.idxOf(x.target);
                if (ti < 0) return res;
                i = ti;
            }
            continue;
        }
        if (op == "POP_JUMP_IF_NONE" || op == "POP_JUMP_IF_NOT_NONE") {
            Value t = fr.pop();
            if (fr.failed) return res;
            bool want = (op == "POP_JUMP_IF_NONE");
            if (t.isNone() == want) {
                int ti = fr.idxOf(x.target);
                if (ti < 0) return res;
                i = ti;
            }
            continue;
        }
        if (op == "JUMP_FORWARD" || op == "JUMP_BACKWARD" || op == "JUMP_BACKWARD_NO_INTERRUPT") {
            int ti = fr.idxOf(x.target);
            if (ti < 0) return res;
            i = ti;
            continue;
        }
        if (op == "STORE_SUBSCR") {
            Value key = fr.pop();
            Value cont = fr.pop();
            Value val = fr.pop();
            if (fr.failed) return res;
            if (cont.isDict() && cont.dict) {
                bool hit = false;
                for (auto& pr : cont.dict->pairs) {
                    if (valEqual(pr.first, key)) {
                        pr.second = val;
                        hit = true;
                        break;
                    }
                }
                if (!hit) cont.dict->pairs.push_back({key, val});
            } else if (cont.isSeq() && cont.seq && cont.seq->kind == '[' && key.isInt()) {
                long long k = key.i;
                if (k < 0) k += (long long)cont.seq->items.size();
                if (k < 0 || k >= (long long)cont.seq->items.size()) return res;
                cont.seq->items[(size_t)k] = val;
            } else {
                return res;
            }
            continue;
        }
        if (op == "BUILD_STRING") {
            int cnt = (int)x.argint;
            if ((int)fr.stack.size() < cnt) return res;
            std::string out;
            for (int k = (int)fr.stack.size() - cnt; k < (int)fr.stack.size(); k++) {
                const Value& p = fr.stack[(size_t)k];
                if (!p.isStr()) return res;
                out += p.s;
            }
            fr.stack.resize(fr.stack.size() - (size_t)cnt);
            fr.stack.push_back(Value::makeStr(out));
            continue;
        }
        if (op == "LIST_EXTEND") {
            if ((int)fr.stack.size() < (int)x.argint + 2) return res;
            Value v = fr.pop();
            Value& arr = fr.stack[fr.stack.size() - (size_t)x.argint];
            if (arr.tag == 7 && arr.seq && v.isSeq() && v.seq) {
                arr.seq->items.insert(arr.seq->items.end(), v.seq->items.begin(), v.seq->items.end());
            } else if (arr.tag == 7 && arr.seq && v.isStr()) {
                for (size_t k = 0; k < (size_t)utfLen(v.s); k++) arr.seq->items.push_back(Value::makeStr(utfAt(v.s, k)));
            }
            continue;
        }
        if (op == "GET_ITER") {
            Value it = fr.pop();
            fr.failed = false;
            if (it.tag == kTagJunk) {
                fr.stack.push_back(it);
                continue;
            }
            if (!it.isStr() && !it.isSeq() && !it.isDict()) return res;
            Value v;
            if (it.isDict() && it.dict) {
                std::vector<Value> keys;
                for (auto& pr : it.dict->pairs) keys.push_back(pr.first);
                v = Value::makeSeq('(');
                v.seq->items = keys;
                v.tag = kTagIter;
                v.i = 0;
                v.b = false;
            } else if (it.isStr()) {
                v = it;
                v.tag = kTagIter;
                v.i = 0;
                v.b = true;
            } else if (it.isSeq()) {
                v = it;
                v.tag = kTagIter;
                v.i = 0;
                v.b = false;
            } else {
                return res;
            }
            fr.stack.push_back(v);
            continue;
        }
        if (op == "FOR_ITER") {
            if (fr.stack.empty()) return res;
            if (fr.stack.back().tag == kTagJunk) {
                fr.stack.pop_back();
                int tj = fr.idxOf(x.target);
                if (tj < 0) return res;
                i = tj;
                continue;
            }
            if (fr.stack.back().tag != kTagIter) return res;
            size_t cnt = fr.stack.back().b ? (size_t)utfLen(fr.stack.back().s)
                : (fr.stack.back().seq ? fr.stack.back().seq->items.size() : 0);
            if (fr.stack.back().i < (long long)cnt) {
                Value item;
                if (fr.stack.back().b) item = Value::makeStr(utfAt(fr.stack.back().s, fr.stack.back().i));
                else item = fr.stack.back().seq->items[(size_t)fr.stack.back().i];
                fr.stack.back().i++;
                fr.stack.push_back(item);
                continue;
            }
            fr.stack.pop_back();
            int ti = fr.idxOf(x.target);
            if (ti < 0) return res;
            i = ti;
            continue;
        }
        return res;
    }
    return res;
}

static bool bigDecCompare(const std::string& a, const std::string& b) {
    std::string x = (a.empty() || a[0] == '-') ? "0" : a;
    std::string y = (b.empty() || b[0] == '-') ? "0" : b;
    size_t lx = x.find_first_not_of('0');
    size_t ly = y.find_first_not_of('0');
    x = lx == std::string::npos ? "0" : x.substr(lx);
    y = ly == std::string::npos ? "0" : y.substr(ly);
    if (x.size() != y.size()) return x.size() < y.size();
    return x < y;
}

static std::string bigDecSub(std::string a, const std::string& b) {
    int la = (int)a.size(), lb = (int)b.size();
    std::vector<int> digs((size_t)std::max(la, lb), 0);
    for (int k = 0; k < la; k++) digs[k] = a[(size_t)(la - 1 - k)] - '0';
    int borrow = 0;
    for (int k = 0; k < lb; k++) {
        int v = digs[(size_t)k] - (b[(size_t)(lb - 1 - k)] - '0') - borrow;
        if (v < 0) {
            v += 10;
            borrow = 1;
        } else borrow = 0;
        digs[(size_t)k] = v;
    }
    for (int k = lb; k < la; k++) {
        int v = digs[(size_t)k] - borrow;
        if (v < 0) {
            v += 10;
            borrow = 1;
        } else borrow = 0;
        digs[(size_t)k] = v;
    }
    std::string out;
    int top = (int)digs.size() - 1;
    while (top > 0 && digs[(size_t)top] == 0) top--;
    for (int k = top; k >= 0; k--) out.push_back((char)('0' + digs[(size_t)k]));
    return out;
}


static bool intToDecimal(const Value& v, std::string* out) {
    if (v.tag != 2) return false;
    if (!v.s.empty()) {
        *out = v.s;
        return true;
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", v.i);
    *out = buf;
    return true;
}

}

bool callRole(const std::string& nm, const std::vector<Value>& argv, const AliasState& al, Value& out) {
    auto pr = al.primRoles.find(nm);
    if (pr == al.primRoles.end()) return false;
    const std::string& role = pr->second;
    if (argv.empty()) return false;
    if (role == "jian" && argv[0].tag == 5) {
        const std::vector<unsigned char>& b = argv[0].raw;
        std::string pre = "0xFFFFFFFF/";
        size_t off = 0;
        if (b.size() >= pre.size() && memcmp(b.data(), pre.data(), pre.size()) == 0) off = pre.size();
        std::string dec = bytesToDecimal(b, off);
        if (dec.size() <= 18) {
            out = Value::makeInt(std::stoll(dec));
        } else {
            out = Value::makeInt(0);
            out.s = dec;
        }
        return true;
    }
    std::string dec;
    if (!intToDecimal(argv[0], &dec)) return false;
    std::string diff;
    if (role == "ky") diff = bigDecSub(dec, kKy);
    else if (role == "chr") diff = bigDecSub(dec, kHuge);
    else return false;
    if (bigDecCompare("1114111", diff) || diff[0] == '-') return false;
    long long n = 0;
    for (char c : diff) n = n * 10 + (c - '0');
    if (role == "ky") out = Value::makeInt(n);
    else out = Value::makeStr(utfEncode((unsigned int)n));
    return true;
}

static bool applyCallable(const Value& fn, const std::vector<Value>& args, EvalEnv& env, Value& out) {
    EvalResult r;
    if (fn.tag == kTagFn || fn.isCode()) {
        r = callValue(fn, args, env);
    } else if (fn.tag == 18) {
        Value rr;
        if (callRole(fn.nameval, args, *env.aliases, rr)) {
            out = rr;
            return true;
        }
        if (callSafeBuiltin(fn.nameval, args, rr)) {
            out = rr;
            return true;
        }
        return false;
    } else if (fn.isStr()) {
        Value rs;
        if (!callSafeBuiltin(fn.s, args, rs)) return false;
        out = rs;
        return true;
    } else {
        return false;
    }
    if (!r.ok) return false;
    out = r.val;
    return true;
}

static bool callIterableBuiltin(const Value& fn, const std::vector<Value>& argv, EvalEnv& env, Value& out) {
    if (!fn.isStr()) return false;
    bool isMap = fn.s == "map";
    bool isFilter = fn.s == "filter";
    if (!isMap && !isFilter) return false;
    if (argv.empty() || argv.size() > 2) return false;
    const Value& f = argv[0];
    const Value& seq = argv[argv.size() - 1];
    if (!seq.isSeq() || !seq.seq) return false;
    Value r = Value::makeSeq(isMap ? '(' : '[');
    r.tag = 6;
    bool hasP = argv.size() == 2;
    for (size_t k = 0; k < seq.seq->items.size(); k++) {
        std::vector<Value> one;
        one.push_back(seq.seq->items[k]);
        Value v;
        if (!applyCallable(f, one, env, v)) return false;
        if (isMap) {
            r.seq->items.push_back(v);
        } else {
            bool truthy = v.tag == 1 ? v.b : (v.tag == 0 ? false : (v.tag == 2 ? (v.i != 0 || !v.s.empty()) : (v.tag == 4 ? !v.s.empty() : true)));
            if (truthy) r.seq->items.push_back(seq.seq->items[k]);
        }
    }
    (void)hasP;
    out = r;
    return true;
}

EvalResult callValue(const Value& fn, std::vector<Value> argv, EvalEnv& env) {
    EvalResult res;
    std::shared_ptr<PyCode> target;
    if (fn.tag == kTagFn || fn.isCode()) target = fn.code;
    if (!target) {
        Value r;
        if (env.aliases && callIterableBuiltin(fn, argv, env, r)) {
            res.val = r;
            res.ok = true;
            return res;
        }
        if (fn.tag == 18 && env.aliases && callRole(fn.nameval, argv, *env.aliases, r)) {
            res.val = r;
            res.ok = true;
            return res;
        }
        if (fn.tag == 18 && fn.nameval == "globals" && env.aliases) {
            if (!env.aliases->sharedGlobals) env.aliases->sharedGlobals = std::make_shared<DictVal>();
            Value g = Value::makeDict();
            g.dict = env.aliases->sharedGlobals;
            res.val = g;
            res.ok = true;
            return res;
        }
        if (fn.tag == 18 && callSafeBuiltin(fn.nameval, argv, r)) {
            res.val = r;
            res.ok = true;
            return res;
        }
        if (fn.isStr() && callSafeBuiltin(fn.s, argv, r)) {
            res.val = r;
            res.ok = true;
        }
        return res;
    }
    if (env.depth >= kMaxDepth) return res;
    EvalEnv sub;
    sub.depth = env.depth + 1;
    sub.globalRef = env.globalRef;
    sub.local = env.local;
    sub.aliases = env.aliases;
    EvalResult r;
    try {
        r = evalStatic(target, argv, sub);
    } catch (const std::exception& e) {
        return res;
    }
    if (!r.ok) return r;
    if (r.val.isStr() && callSafeBuiltin(r.val.s, argv, res.val)) {
        res.ok = true;
    } else {
        res = r;
    }
    return res;
}

EvalResult evalStatic(const std::shared_ptr<PyCode>& co, const std::vector<Value>& args, EvalEnv& env) {
    Frame fr(co, env);
    int argc = co->argcount;
    for (int k = 0; k < argc && k < (int)args.size() && k < (int)co->varnames.size(); k++) {
        fr.vars[co->varnames[k]] = args[k];
    }
    if (co->coVarargs()) {
        Value tup = Value::makeSeq('(');
        for (size_t k = (size_t)argc; k < args.size(); k++) tup.seq->items.push_back(args[k]);
        int vi = argc + co->kwonly;
        if (vi < (int)co->varnames.size()) fr.vars[co->varnames[vi]] = tup;
    }
    if (co->coVarkw()) {
        int vi = argc + co->kwonly + (co->coVarargs() ? 1 : 0);
        if (vi < (int)co->varnames.size()) fr.vars[co->varnames[vi]] = Value::makeDict();
    }
    return runFrame(fr);
}

}
