#include "safebuiltins.hpp"
#include "strops.hpp"

namespace unmeo {

bool isUnsafeName(const std::string& nm) {
    return nm == "eval" || nm == "exec" || nm == "open" || nm == "__import__"
        || nm == "compile" || nm == "input" || nm == "print" || nm == "globals"
        || nm == "vars" || nm == "getattr" || nm == "setattr" || nm == "delattr"
        || nm == "breakpoint" || nm == "exit" || nm == "quit" || nm == "help"
        || nm == "memoryview" || nm == "super" || nm == "type";
}

long long pyMod(long long a, long long b) {
    if (b == 0) return 0;
    long long r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) r += b;
    return r;
}

bool callSafeBuiltin(const std::string& fn, const std::vector<Value>& argv, Value& out) {
    if (isUnsafeName(fn)) return false;
    if (fn == "chr") {
        if (argv.size() != 1 || !argv[0].isInt()) return false;
        long long cp = argv[0].i;
        if (cp < 0 || cp >= 0x110000) return false;
        out = Value::makeStr(utfEncode((unsigned int)cp));
        return true;
    }
    if (fn == "ord") {
        if (argv.size() != 1 || !argv[0].isStr()) return false;
        long long cp = utfDecodeAt(argv[0].s, 0);
        if (cp < 0) return false;
        out = Value::makeInt(cp);
        return true;
    }
    if (fn == "len") {
        if (argv.size() != 1) return false;
        const Value& a = argv[0];
        if (a.isStr()) out = Value::makeInt(utfLen(a.s));
        else if (a.tag == 5) out = Value::makeInt((long long)a.raw.size());
        else if (a.isSeq() && a.seq) out = Value::makeInt((long long)a.seq->items.size());
        else if (a.isDict()) out = Value::makeInt((long long)a.dict->pairs.size());
        else return false;
        return true;
    }
    if (fn == "str" || fn == "repr") {
        if (argv.size() == 0) out = Value::makeStr("");
        else if (argv[0].isStr()) out = argv[0];
        else out = Value::makeStr(pyRepr(argv[0]));
        return true;
    }
    if (fn == "bytes") {
        if (argv.size() == 1 && argv[0].tag == 5) { out = argv[0]; return true; }
        if (argv.size() == 1 && argv[0].isStr()) {
            std::vector<unsigned char> r(argv[0].s.begin(), argv[0].s.end());
            out = Value::makeBytes(r);
            return true;
        }
        if (argv.size() == 1 && argv[0].isSeq() && argv[0].seq) {
            std::vector<unsigned char> r;
            for (auto& x : argv[0].seq->items) {
                if (!x.isInt() || x.i < 0 || x.i > 255) return false;
                r.push_back((unsigned char)x.i);
            }
            out = Value::makeBytes(r);
            return true;
        }
        return false;
    }
    if (fn == "bytearray") {
        if (argv.size() == 1 && argv[0].tag == 5) { out = argv[0]; return true; }
        return false;
    }
    if (fn == "dict") {
        out = Value::makeDict();
        return true;
    }
    if (fn == "enumerate") {
        if (argv.empty()) return false;
        const Value& a = argv[0];
        Value r = Value::makeSeq('(');
        if (a.isStr()) {
            long long n = utfLen(a.s);
            if (n > 1000000) return false;
            for (long long k = 0; k < n; k++) {
                Value t = Value::makeSeq('(');
                t.seq->items.push_back(Value::makeInt(k));
                t.seq->items.push_back(Value::makeStr(utfAt(a.s, k)));
                r.seq->items.push_back(t);
            }
        } else if (a.isSeq() && a.seq) {
            if (a.seq->items.size() > 1000000) return false;
            for (size_t k = 0; k < a.seq->items.size(); k++) {
                Value t = Value::makeSeq('(');
                t.seq->items.push_back(Value::makeInt((long long)k));
                t.seq->items.push_back(a.seq->items[k]);
                r.seq->items.push_back(t);
            }
        } else {
            return false;
        }
        out = r;
        return true;
    }
    if (fn == "list" || fn == "tuple") {
        if (argv.size() == 1 && argv[0].isSeq() && argv[0].seq) {
            Value r = argv[0];
            r.tag = (fn == "list") ? 7 : 6;
            r.seq = std::make_shared<Seq>(*argv[0].seq);
            out = r;
            return true;
        }
        return false;
    }
    if (fn == "int") {
        if (argv.size() == 1 && argv[0].isInt()) { out = argv[0]; return true; }
        if (argv.size() == 1 && argv[0].isStr()) {
            try {
                out = Value::makeInt(std::stoll(strStrip(argv[0].s)));
                return true;
            } catch (...) {
                return false;
            }
        }
        return false;
    }
    if (fn == "abs" && argv.size() == 1 && argv[0].isInt()) {
        out = Value::makeInt(argv[0].i < 0 ? -argv[0].i : argv[0].i);
        return true;
    }
    return false;
}

bool callStrMethod(const std::string& meth, const std::vector<Value>& argv, Value& out) {
    if (argv.empty() || !argv[0].isStr()) return false;
    const std::string& s = argv[0].s;
    if (meth == "join") {
        if (argv.size() != 2 || !argv[1].isSeq() || !argv[1].seq) return false;
        std::string r;
        for (size_t k = 0; k < argv[1].seq->items.size(); k++) {
            if (k) r += s;
            if (!argv[1].seq->items[k].isStr()) return false;
            r += argv[1].seq->items[k].s;
        }
        out = Value::makeStr(r);
        return true;
    }
    if (meth == "upper" && argv.size() == 1) { out = Value::makeStr(strToUpper(s)); return true; }
    if (meth == "lower" && argv.size() == 1) { out = Value::makeStr(strToLower(s)); return true; }
    if (meth == "strip" && argv.size() == 1) { out = Value::makeStr(strStrip(s)); return true; }
    if (meth == "isdigit" && argv.size() == 1) {
        bool d = !s.empty();
        for (char c : s) if (c < '0' || c > '9') d = false;
        out = Value::makeBool(d);
        return true;
    }
    return false;
}

}
