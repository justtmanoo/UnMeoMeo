#include "lambdadecode.hpp"
#include "aliasfold.hpp"
#include "strops.hpp"
#include <algorithm>
#include <set>
#include <cstdlib>
#include <cstdio>
#include <cstring>

namespace unmeo {

const char* const kHugeText =
    "3333333333333333333333333333333333333333333333333333333333242422222222222222222722222233";

Value makeJunk() {
    Value v;
    v.tag = 19;
    return v;
}

bool isJunkValue(const Value& v) {
    return v.tag == 19;
}

std::string valueDecimal(const Value& v) {
    if (v.tag != 2) return "";
    if (!v.s.empty()) return v.s;
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", v.i);
    return buf;
}

std::string bytesToDecimal(const std::vector<unsigned char>& b, size_t off) {
    std::vector<int> digs;
    digs.push_back(0);
    for (size_t k = off; k < b.size(); k++) {
        int carry = 0;
        for (size_t q = 0; q < digs.size(); q++) {
            int v = digs[q] * 256 + carry;
            digs[q] = v % 10;
            carry = v / 10;
        }
        while (carry) {
            digs.push_back(carry % 10);
            carry /= 10;
        }
        carry = (int)b[k];
        for (size_t q = 0; q < digs.size() && carry; q++) {
            int v = digs[q] + carry;
            digs[q] = v % 10;
            carry = v / 10;
        }
        while (carry) {
            digs.push_back(carry % 10);
            carry /= 10;
        }
    }
    std::string out;
    for (size_t q = digs.size(); q-- > 0;) out.push_back((char)('0' + digs[q]));
    size_t nz = out.find_first_not_of('0');
    return nz == std::string::npos ? "0" : out.substr(nz);
}

bool decimalGreaterThan(const std::string& a, const std::string& b) {
    std::string x = a, y = b;
    size_t lx = x.find_first_not_of('0');
    size_t ly = y.find_first_not_of('0');
    x = lx == std::string::npos ? "0" : x.substr(lx);
    y = ly == std::string::npos ? "0" : y.substr(ly);
    if (x.size() != y.size()) return x.size() > y.size();
    return x > y;
}

static std::vector<int> digitsOf(const std::string& a) {
    std::vector<int> d;
    for (size_t k = a.size(); k-- > 0;) d.push_back(a[k] - '0');
    return d;
}

std::string decimalSub(const std::string& a, const std::string& b) {
    std::vector<int> x = digitsOf(a);
    std::vector<int> y = digitsOf(b);
    size_t n = std::max(x.size(), y.size());
    x.resize(n, 0);
    y.resize(n, 0);
    bool neg = false;
    if (decimalGreaterThan(b, a)) {
        std::swap(x, y);
        neg = true;
    }
    for (size_t k = 0; k < n; k++) {
        x[k] -= y[k];
        if (x[k] < 0 && k + 1 < n) {
            x[k] += 10;
            x[k + 1]--;
        }
    }
    while (n > 1 && x[n - 1] == 0) n--;
    std::string out;
    if (neg) out.push_back('-');
    for (size_t k = n; k-- > 0;) out.push_back((char)('0' + x[k]));
    return out;
}

static std::string jianDec(const Value& b) {
    static const std::string pre = "0xFFFFFFFF/";
    size_t off = 0;
    if (b.raw.size() >= pre.size() && memcmp(b.raw.data(), pre.data(), pre.size()) == 0) off = pre.size();
    return bytesToDecimal(b.raw, off);
}

static bool namesHas(const PyCode& c, const std::string& n) {
    for (auto& x : c.names) if (x == n) return true;
    return false;
}

static bool hasRoleName(const PyCode& c, const AliasState* al, const char* role, const char* legacy) {
    for (auto& x : c.names) {
        if (legacy && x == legacy) return true;
        if (al) {
            auto it = al->primRoles.find(x);
            if (it != al->primRoles.end() && it->second == role) return true;
        }
    }
    return false;
}

static void collectJian(const std::shared_ptr<PyCode>& c, std::vector<std::string>& out, std::set<PyCode*>& seen, const AliasState* al) {
    if (seen.count(c.get())) return;
    seen.insert(c.get());
    if (hasRoleName(*c, al, "jian", "剪圶駃")) {
        for (auto& x : decodeInsns(c, c->minor)) {
            if (x.op == "LOAD_CONST" && x.constval.tag == 5) out.push_back(jianDec(x.constval));
        }
    }
    for (auto& k : c->consts) if (k.isCode()) collectJian(k.code, out, seen, al);
}

static void collectHuge(const std::shared_ptr<PyCode>& c, std::vector<std::string>& out, std::set<PyCode*>& seen, const AliasState* al) {
    if (seen.count(c.get())) return;
    seen.insert(c.get());
    if (hasRoleName(*c, al, "chr", "蓒黠窧") || namesHas(*c, "碳湳疽")) {
        for (auto& x : decodeInsns(c, c->minor)) {
            if (x.op != "LOAD_CONST") continue;
            if (x.constval.isSeq() && x.constval.seq) {
                for (auto& v : x.constval.seq->items) if (v.tag == 2) out.push_back(valueDecimal(v));
            }
            if (x.constval.tag == 2 && decimalGreaterThan(valueDecimal(x.constval), kHugeText)) {
                out.push_back(valueDecimal(x.constval));
            }
        }
    }
    for (auto& k : c->consts) if (k.isCode()) collectHuge(k.code, out, seen, al);
}

static std::shared_ptr<PyCode> unwrapLambdaChain(std::shared_ptr<PyCode> c) {
    std::set<PyCode*> seen;
    seen.insert(c.get());
    while (true) {
        std::vector<Ins> ins = decodeInsns(c, c->minor);
        std::vector<const Ins*> real;
        for (auto& x : ins) {
            if (x.op == "EXTENDED_ARG" || x.op == "RESUME" || x.op == "NOP" || x.op == "NOT_TAKEN"
                    || x.op == "CACHE" || x.op == "COPY_FREE_VARS" || x.op == "MAKE_CELL") continue;
            real.push_back(&x);
        }
        bool viaCall = real.size() == 5 && real[0]->op == "PUSH_NULL" && real[1]->op == "LOAD_CONST"
                && real[2]->op == "MAKE_FUNCTION" && real[3]->op == "CALL" && real[3]->arg == 0
                && real[4]->op == "RETURN_VALUE";
        bool viaReturn = real.size() == 3 && real[0]->op == "LOAD_CONST" && real[1]->op == "MAKE_FUNCTION"
                && real[2]->op == "RETURN_VALUE";
        if ((viaCall || viaReturn) && real[viaCall ? 1 : 0]->constval.isCode()) {
            std::shared_ptr<PyCode> inner = real[viaCall ? 1 : 0]->constval.code;
            if (seen.count(inner.get())) return c;
            seen.insert(inner.get());
            c = inner;
            continue;
        }
        return c;
    }
}

Value decodeLambda(const std::shared_ptr<PyCode>& code, int depth, AliasState* al) {
    if (!code) return code ? Value::none() : makeJunk();
    if (depth > 6) return makeJunk();
    std::shared_ptr<PyCode> c = unwrapLambdaChain(code);
    std::vector<Ins> ins = decodeInsns(c, c->minor);
    bool isCmp = false;
    for (size_t k = ins.size(); k-- > 0;) {
        if (ins[k].op == "RETURN_VALUE" || ins[k].op == "RETURN_CONST" || ins[k].op == "RESUME") continue;
        if (ins[k].op == "COMPARE_OP" && ins[k].nameval == "==") isCmp = true;
        break;
    }
    std::vector<std::string> ints;
    std::set<PyCode*> seen;
    collectJian(c, ints, seen, al);
    std::vector<std::string> hugeInts;
    seen.clear();
    collectHuge(c, hugeInts, seen, al);
    EvalEnv env;
    env.aliases = al;
    if (isCmp) {
        EvalResult r = evalStatic(c, {}, env);
        if (r.ok && r.val.tag == 1) return r.val;
        return makeJunk();
    }
    std::vector<std::string> allInts = ints;
    for (auto& h : hugeInts) {
        if (std::find(ints.begin(), ints.end(), h) == ints.end()) allInts.push_back(h);
    }
    if (allInts.empty()) {
        EvalResult r = evalStatic(c, {}, env);
        if (!r.ok) return makeJunk();
        return r.val;
    }
    std::string payload;
    for (auto& n : allInts) {
        std::string d = decimalSub(n, kHugeText);
        if (d.empty() || d[0] == '-') continue;
        if (decimalGreaterThan(d, "1114111")) continue;
        unsigned long long cp = 0;
        for (char ch : d) cp = cp * 10 + (unsigned long long)(ch - '0');
        payload += utfEncode((unsigned int)cp);
    }
    if (!payload.empty()) return Value::makeStr(payload);
    if (ints.size() == 1) {
        if (ints[0].size() <= 18) return Value::makeInt(std::stoll(ints[0]));
        Value v = Value::makeInt(0);
        v.s = ints[0];
        return v;
    }
    return makeJunk();
}

}
