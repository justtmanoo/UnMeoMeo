#include "aliasfold.hpp"
#include "staticexec.hpp"
#include <cstring>
#include <algorithm>

namespace unmeo {

AliasState::AliasState() {}

static const char* const kSafeBuiltinNames[] = {
    "enumerate", "str", "int", "bytes", "bytearray", "chr", "len", "list",
    "dict", "tuple", "range", "zip", "reversed", "sorted", "set", "abs",
    "ord", "min", "max", "sum", "float", "bool", "round", "repr", "divmod",
    "map", "filter", "any", "all", "hash", "id", "next", "iter",
};

static const char* const kPrefix = "0xFFFFFFFF/";

bool AliasState::isSafeBuiltin(const std::string& n) const {
    for (const char* b : kSafeBuiltinNames) {
        if (n == b) return true;
    }
    return false;
}

bool isCjkName(const std::string& s) {
    for (unsigned char c : s) {
        if (c >= 0x80) return true;
    }
    return false;
}
bool looksJunkName(const std::string& s) {
    return !s.empty() && isCjkName(s);
}

bool hasJianPrefixConst(const PyCode& co) {
    size_t pl = strlen(kPrefix);
    for (const Value& c : co.consts) {
        if (c.tag == 5 && c.raw.size() >= pl && memcmp(c.raw.data(), kPrefix, pl) == 0) return true;
    }
    return false;
}

bool hasKyConst(const PyCode& co) {
    std::string ky = "309485009821345068724781055";
    for (const Value& c : co.consts) {
        if (c.tag == 2) {
            std::string r = pyRepr(c);
            if (r == ky) return true;
        }
    }
    return false;
}

bool hasHugeConst(const PyCode& co) {
    std::string h = "3333333333333333333333333333333333333333333333333333333333242422222222222222222722222233";
    for (const Value& c : co.consts) {
        std::string r = pyRepr(c);
        if (r == h) return true;
    }
    return false;
}

static bool opIsStore(const std::string& op) {
    return op == "STORE_FAST" || op == "STORE_NAME" || op == "STORE_GLOBAL"
        || op == "STORE_DEREF" || op == "STORE_ATTR";
}

bool isDecodeHolderDef(const std::shared_ptr<PyCode>& c) {
    if (!c || c->argcount != 0) return false;
    std::vector<Ins> ops = decodeInsns(c, c->minor);
    for (auto& o : ops) {
        if (opIsStore(o.op)) return false;
    }
    for (size_t j = 0; j < ops.size(); j++) {
        if (ops[j].op != "STORE_SUBSCR") continue;
        bool ok = false;
        for (size_t m = (j >= 8 ? j - 8 : 0); m < j; m++) {
            if ((ops[m].op == "LOAD_GLOBAL" || ops[m].op == "LOAD_NAME")
                    && ops[m].nameval == "globals") {
                ok = true;
                break;
            }
        }
        if (!ok) return false;
    }
    int calls = 0;
    int lambdaCalls = 0;
    for (size_t j = 0; j < ops.size(); j++) {
        const Ins& o = ops[j];
        if (o.op != "CALL") continue;
        calls++;
        long k = (long)j - 1;
        bool made = false;
        while (k >= 0 && (ops[(size_t)k].op == "PUSH_NULL" || ops[(size_t)k].op == "MAKE_FUNCTION"
                || ops[(size_t)k].op == "LOAD_CONST" || ops[(size_t)k].op == "NOT_TAKEN"
                || ops[(size_t)k].op == "EXTENDED_ARG")) {
            if (ops[(size_t)k].op == "MAKE_FUNCTION") made = true;
            k--;
        }
        if (made && o.arg == 0) lambdaCalls++;
        else if (k >= 0 && (ops[(size_t)k].op == "LOAD_GLOBAL" || ops[(size_t)k].op == "LOAD_NAME")
                && ops[(size_t)k].nameval == "globals" && o.arg == 0) lambdaCalls++;
    }
    if (calls == 0 || lambdaCalls != calls) return false;
    for (auto& o : ops) {
        if (o.op == "BINARY_OP" && (o.argrepr == "*" || o.argrepr == "+")) return true;
    }
    return false;
}

static bool isMaterializedEval(const std::string& nm, const AliasState& st) {
    if (nm == "eval") return true;
    auto it = st.materialized.find(nm);
    return it != st.materialized.end() && it->second == "eval";
}

void scanClassAliases(const std::shared_ptr<PyCode>& module, AliasState& st) {
    st.classAliases.clear();
    std::vector<Ins> ins = decodeInsnsClean(module, module->minor);
    size_t n = ins.size();
    for (size_t i = 0; i < n; i++) {
        if (ins[i].op != "LOAD_BUILD_CLASS") continue;
        std::string nameConst;
        std::string baseConst;
        bool seenEval = false;
        for (size_t j = i + 1; j < n && j < i + 10; j++) {
            const Ins& oj = ins[j];
            if ((oj.op == "LOAD_NAME" || oj.op == "LOAD_GLOBAL") && isMaterializedEval(oj.nameval, st)) {
                seenEval = true;
            } else if (oj.op == "LOAD_CONST" && oj.constval.isStr()) {
                if (nameConst.empty() && !seenEval) nameConst = oj.constval.s;
                else if (seenEval && baseConst.empty() && oj.constval.s != nameConst) baseConst = oj.constval.s;
            } else if (oj.op == "CALL" && oj.arg == 3 && seenEval && !nameConst.empty() && !baseConst.empty()) {
                st.classAliases[nameConst] = baseConst;
                break;
            }
        }
    }
}

void resolveModuleEnv(const std::shared_ptr<PyCode>& module, AliasState& st) {
    st.globalCodes.clear();
    st.globalValues.clear();
    st.sharedGlobals.reset();
    std::vector<Ins> ins = decodeInsnsClean(module, module->minor);
    size_t n = ins.size();
    for (size_t i = 0; i < n; i++) {
        const Ins& o = ins[i];
        if (o.op == "LOAD_CONST" && o.constval.isCode()) {
            size_t j = i + 1;
            while (j < n && (ins[j].op == "MAKE_FUNCTION" || ins[j].op == "SET_FUNCTION_ATTRIBUTE")) j++;
            if (j < n && (ins[j].op == "STORE_NAME" || ins[j].op == "STORE_GLOBAL") && (j - i) <= 3) {
                std::string nm = ins[j].nameval;
                if (!st.globalCodes.count(nm)) st.globalCodes[nm] = o.constval.code;
                const PyCode& cs = *o.constval.code;
                if (cs.argcount == 1) {
                    std::string role;
                    if (hasKyConst(cs)) role = "ky";
                    else if (hasJianPrefixConst(cs)) role = "jian";
                    else if (hasHugeConst(cs)) role = "chr";
                    if (!role.empty()) st.primRoles[nm] = role;
                }
                i = j;
                continue;
            }
        } else if ((o.op == "STORE_NAME" || o.op == "STORE_GLOBAL") && i > 0
                && ins[i - 1].op == "LOAD_CONST" && !ins[i - 1].constval.isCode()) {
            st.globalValues[o.nameval] = ins[i - 1].constval;
        } else if ((o.op == "STORE_NAME" || o.op == "STORE_GLOBAL") && i >= 2
                && ins[i - 1].op == "CALL" && ins[i - 2].op == "PUSH_NULL") {
            long k = (long)i - 3;
            while (k >= 0 && (ins[(size_t)k].op == "LOAD_NAME" || ins[(size_t)k].op == "LOAD_GLOBAL")) {
                if (ins[(size_t)k].nameval == "globals") {
                    Value g = Value::makeDict();
                    if (!st.sharedGlobals) st.sharedGlobals = std::make_shared<DictVal>();
                    g.dict = st.sharedGlobals;
                    st.globalValues[o.nameval] = g;
                    break;
                }
                k--;
            }
        }
    }
    EvalEnv env;
    env.aliases = &st;
    for (auto& kv : st.globalCodes) {
        if (st.primRoles.count(kv.first)) continue;
        std::shared_ptr<PyCode> c = kv.second;
        std::vector<Ins> ops2 = decodeInsns(c, c->minor);
        bool hasCall = false;
        for (auto& x : ops2) if (x.op == "CALL") hasCall = true;
        if (c->argcount == 0 && ops2.size() <= 7 && hasCall && !ops2.empty()
                && ops2.back().op == "RETURN_VALUE") {
            EvalResult r = evalStatic(c, {}, env);
            if (r.ok && r.val.isStr() && (st.isSafeBuiltin(r.val.s) || r.val.s == "print" || r.val.s == "input")) {
                st.primRoles[kv.first] = r.val.s;
            }
        }
    }
    materializeAliases(module, st);
}

static bool isFiller(const std::string& op) {
    return op == "EXTENDED_ARG" || op == "NOT_TAKEN" || op == "NOP" || op == "CACHE";
}

static long prevReal(const std::vector<Ins>& ins, long idx, int cnt) {
    int seen = 0;
    while (idx >= 0) {
        if (isFiller(ins[(size_t)idx].op)) {
            idx--;
            continue;
        }
        seen++;
        if (seen == cnt) return idx;
        idx--;
    }
    return -1;
}

static bool isRevEvalStore(const std::vector<Ins>& ins, long j) {
    size_t n = ins.size();
    if (j < 7 || j >= (long)n) return false;
    if (ins[(size_t)j].op != "STORE_NAME") return false;
    long p1 = prevReal(ins, j - 1, 1);
    long p2 = prevReal(ins, j - 1, 2);
    long p3 = prevReal(ins, j - 1, 3);
    long p4 = prevReal(ins, j - 1, 4);
    long p5 = prevReal(ins, j - 1, 5);
    long p6 = prevReal(ins, j - 1, 6);
    long p7 = prevReal(ins, j - 1, 7);
    if (std::min(p1, std::min(p2, std::min(p3, std::min(p4, std::min(p5, std::min(p6, p7)))))) < 0) return false;
    const Ins& i4 = ins[(size_t)p4];
    const Ins& i5 = ins[(size_t)p5];
    const Ins& i6 = ins[(size_t)p6];
    bool c4 = i4.op == "LOAD_CONST" && i4.constval.tag == 2 && i4.constval.i == -1;
    bool c5 = i5.op == "LOAD_CONST" && i5.constval.isNone();
    bool c6 = i6.op == "LOAD_CONST" && i6.constval.isNone();
    return ins[(size_t)p1].op == "CALL" && (ins[(size_t)p2].op == "BINARY_SUBSCR"
            || (ins[(size_t)p2].op == "BINARY_OP" && ins[(size_t)p2].arg == 26))
        && ins[(size_t)p3].op == "BUILD_SLICE" && c4 && c5 && c6 && ins[(size_t)p7].op == "CALL";
}

static bool isNameLoad(const std::string& op) {
    return op == "LOAD_NAME" || op == "LOAD_GLOBAL";
}

void materializeAliases(const std::shared_ptr<PyCode>& module, AliasState& st) {
    std::vector<Ins> ins = decodeInsns(module, module->minor);
    size_t n = ins.size();
    std::unordered_map<std::string, std::vector<std::pair<size_t, std::shared_ptr<PyCode>>>> versions;
    for (size_t i = 0; i < n; i++) {
        const Ins& o = ins[i];
        if (o.op == "LOAD_CONST" && o.constval.isCode()) {
            size_t j = i + 1;
            while (j < n && (ins[j].op == "MAKE_FUNCTION" || ins[j].op == "SET_FUNCTION_ATTRIBUTE")) j++;
            if (j < n && (ins[j].op == "STORE_NAME" || ins[j].op == "STORE_GLOBAL") && (j - i) <= 3) {
                versions[ins[j].nameval].push_back({j, o.constval.code});
                i = j;
            }
        }
    }
    EvalEnv env;
    env.aliases = &st;
    for (auto& kv : st.globalValues) env.global()[kv.first] = kv.second;
    for (size_t j = 7; j < n; j++) {
        if (!isRevEvalStore(ins, (long)j)) continue;
        std::string X = ins[j].nameval;
        auto already = st.materialized.find(X);
        if (already != st.materialized.end()) {
            st.globalValues[X] = Value::makeStr(already->second);
            continue;
        }
        long k = prevReal(ins, (long)j - 1, 7);
        long m = k - 1;
        while (m > 0 && !(ins[(size_t)m].op == "PUSH_NULL" && isNameLoad(ins[(size_t)m - 1].op)
                && ins[(size_t)m - 2].op == "PUSH_NULL" && isNameLoad(ins[(size_t)m - 3].op))) {
            m--;
        }
        if (m <= 0) continue;
        std::string outer = ins[(size_t)m - 3].nameval;
        std::string builder = ins[(size_t)m - 1].nameval;
        if (!isMaterializedEval(outer, st)) continue;
        std::shared_ptr<PyCode> bcode;
        auto vit = versions.find(builder);
        if (vit == versions.end()) continue;
        for (auto& pr : vit->second) {
            if ((long)pr.first < m) bcode = pr.second;
        }
        if (!bcode) continue;
        std::string concat;
        bool ok = true;
        for (size_t q = (size_t)m + 1; q < (size_t)k; q++) {
            if (ins[q].op == "LOAD_CONST" && ins[q].constval.isCode()) {
                EvalResult r = evalStatic(ins[q].constval.code, {}, env);
                if (!r.ok || !r.val.isStr()) {
                    ok = false;
                    break;
                }
                concat += r.val.s;
            }
        }
        if (!ok || concat.empty()) continue;
        EvalResult br = evalStatic(bcode, {Value::makeStr(concat)}, env);
        auto accept = [&](const std::string& n) {
            return st.isSafeBuiltin(n) || n == "print" || n == "input" || n == "__import__"
                || n == "eval" || n == "map" || n == "vars" || n == "type" || n == "callable";
        };
        std::string name;
        if (br.ok && br.val.isStr() && !br.val.s.empty()) {
            name = br.val.s;
            std::reverse(name.begin(), name.end());
        }
        if (!accept(name)) {
            std::string flipped = concat;
            std::reverse(flipped.begin(), flipped.end());
            if (accept(concat)) name = concat;
            else if (accept(flipped)) name = flipped;
        }
        if (!accept(name)) continue;
        st.materialized[X] = name;
        st.globalValues[X] = Value::makeStr(name);
        env.global()[X] = Value::makeStr(name);
    }
}

}
