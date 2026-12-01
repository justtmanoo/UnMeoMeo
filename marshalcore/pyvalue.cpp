#include "pyvalue.hpp"
#include <sstream>
#include <cstdio>
#include <cstdlib>

namespace unmeo {

Value::Value() : tag(0), b(false), i(0), d(0.0) {}

Value Value::none() { return Value(); }

Value Value::makeBool(bool v) {
    Value x;
    x.tag = 1;
    x.b = v;
    return x;
}

Value Value::makeInt(long long v) {
    Value x;
    x.tag = 2;
    x.i = v;
    return x;
}

Value Value::makeFloat(double v) {
    Value x;
    x.tag = 3;
    x.d = v;
    return x;
}

Value Value::makeStr(const std::string& v) {
    Value x;
    x.tag = 4;
    x.s = v;
    return x;
}

Value Value::makeBytes(const std::vector<unsigned char>& v) {
    Value x;
    x.tag = 5;
    x.raw = v;
    return x;
}

Value Value::makeSeq(char kind) {
    Value x;
    x.tag = (kind == '[') ? 7 : (kind == '{') ? 8 : 6;
    x.seq = std::make_shared<Seq>();
    x.seq->kind = kind;
    return x;
}

Value Value::makeDict() {
    Value x;
    x.tag = 8;
    x.dict = std::make_shared<DictVal>();
    return x;
}

Value Value::makeCode(const std::shared_ptr<PyCode>& c) {
    Value x;
    x.tag = 11;
    x.code = c;
    return x;
}

bool Value::isNone() const { return tag == 0; }
bool Value::isStr() const { return tag == 4; }
bool Value::isInt() const { return tag == 2; }
bool Value::isSeq() const { return tag == 6 || tag == 7; }
bool Value::isDict() const { return tag == 8; }
bool Value::isCode() const { return tag == 11 && code != nullptr; }

bool Value::truth() const {
    switch (tag) {
        case 0: return false;
        case 1: return b;
        case 2: return i != 0;
        case 3: return d != 0.0;
        case 4: return !s.empty();
        case 5: return !raw.empty();
        case 11: return true;
        default:
            if (seq) return !seq->items.empty();
            return dict && !dict->pairs.empty();
    }
}

std::string Value::asStr() const {
    if (tag == 4) return s;
    if (tag == 5) {
        std::string r(raw.begin(), raw.end());
        return r;
    }
    return "";
}

long long Value::asInt() const {
    if (tag == 2) return i;
    if (tag == 1) return b ? 1 : 0;
    return 0;
}

std::string pyEscapeStr(const std::string& s) {
    char q = (s.find('\'') != std::string::npos && s.find('"') == std::string::npos) ? '"' : '\'';
    std::string out(1, q);
    for (size_t k = 0; k < s.size(); k++) {
        unsigned char ch = (unsigned char)s[k];
        if (ch == '\n') out += "\\n";
        else if (ch == '\r') out += "\\r";
        else if (ch == '\t') out += "\\t";
        else if (ch == '\\') out += "\\\\";
        else if (ch == (unsigned char)q) out += std::string("\\") + q;
        else if (ch < 32) {
            char buf[8];
            snprintf(buf, sizeof(buf), "\\x%02x", ch);
            out += buf;
        } else out += (char)ch;
    }
    out += q;
    return out;
}

static std::string fmtFloat(double d) {
    char buf[64];
    std::string best;
    for (int prec = 15; prec <= 17; prec++) {
        snprintf(buf, sizeof(buf), "%.*g", prec, d);
        if (strtod(buf, nullptr) == d) {
            best = buf;
            break;
        }
    }
    if (best.empty()) best = buf;
    std::string r = best;
    if (r.find('.') == std::string::npos && r.find('e') == std::string::npos
            && r.find("inf") == std::string::npos && r.find("nan") == std::string::npos)
        r += ".0";
    return r;
}

std::string pyRepr(const Value& v) {
    switch (v.tag) {
        case 0: return "None";
        case 1: return v.b ? "True" : "False";
        case 2: {
            if (!v.s.empty()) return v.s;
            char buf[32];
            snprintf(buf, sizeof(buf), "%lld", v.i);
            return buf;
        }
        case 3: return fmtFloat(v.d);
        case 4: return pyEscapeStr(v.s);
        case 5: {
            std::string out = "b'";
            char buf[8];
            for (size_t k = 0; k < v.raw.size(); k++) {
                unsigned char ch = v.raw[k];
                if (ch == '\n') out += "\\n";
                else if (ch == '\\') out += "\\\\";
                else if (ch == '\'') out += "\\'";
                else if (ch >= 32 && ch < 127) out += (char)ch;
                else {
                    snprintf(buf, sizeof(buf), "\\x%02x", ch);
                    out += buf;
                }
            }
            out += "'";
            return out;
        }
        case 6: case 7: {
            std::string out = (v.tag == 7) ? "[" : "(";
            if (v.seq) {
                for (size_t k = 0; k < v.seq->items.size(); k++) {
                    if (k) out += ", ";
                    out += pyRepr(v.seq->items[k]);
                }
            }
            if (v.tag == 6 && (!v.seq || v.seq->items.size() == 1)) out += ",";
            out += (v.tag == 7) ? "]" : ")";
            return out;
        }
        case 8: {
            std::string out = "{";
            for (size_t k = 0; k < v.dict->pairs.size(); k++) {
                if (k) out += ", ";
                out += pyRepr(v.dict->pairs[k].first) + ": " + pyRepr(v.dict->pairs[k].second);
            }
            out += "}";
            return out;
        }
        case 9: case 10: {
            std::string out = (v.tag == 10) ? "frozenset({" : "{";
            if (v.seq) {
                for (size_t k = 0; k < v.seq->items.size(); k++) {
                    if (k) out += ", ";
                    out += pyRepr(v.seq->items[k]);
                }
            }
            out += (v.tag == 10) ? "})" : "}";
            return out;
        }
        case 11:
            return "<code " + (v.code ? v.code->name : "?") + ">";
        default:
            return "None";
    }
}

long long utfLen(const std::string& s) {
    long long n = 0;
    size_t k = 0;
    while (k < s.size()) {
        unsigned char c = (unsigned char)s[k];
        if (c < 0x80) k += 1;
        else if ((c & 0xe0) == 0xc0) k += 2;
        else if ((c & 0xf0) == 0xe0) k += 3;
        else if ((c & 0xf8) == 0xf0) k += 4;
        else k += 1;
        n++;
    }
    return n;
}

std::string utfAt(const std::string& s, long long idx) {
    long long n = 0;
    size_t k = 0;
    while (k < s.size()) {
        unsigned char c = (unsigned char)s[k];
        size_t w = (c < 0x80) ? 1 : ((c & 0xe0) == 0xc0) ? 2 : ((c & 0xf0) == 0xe0) ? 3
            : ((c & 0xf8) == 0xf0) ? 4 : 1;
        if (n == idx) return s.substr(k, w);
        k += w;
        n++;
    }
    return "";
}

std::string pyTypeStr(const Value& v) {    switch (v.tag) {
        case 0: return "NoneType";
        case 1: return "bool";
        case 2: return "int";
        case 3: return "float";
        case 4: return "str";
        case 5: return "bytes";
        case 6: return "tuple";
        case 7: return "list";
        case 8: return "dict";
        case 9: return "set";
        case 10: return "frozenset";
        case 11: return "code";
        default: return "NoneType";
    }
}

bool valEqual(const Value& a, const Value& b) {
    if (a.tag != b.tag) return false;
    switch (a.tag) {
        case 0: return true;
        case 1: return a.b == b.b;
        case 2: return a.i == b.i;
        case 3: return a.d == b.d;
        case 4: return a.s == b.s;
        case 5: return a.raw == b.raw;
        case 6: case 7: {
            if (!a.seq || !b.seq) return a.seq == b.seq;
            if (a.seq->items.size() != b.seq->items.size()) return false;
            for (size_t k = 0; k < a.seq->items.size(); k++)
                if (!valEqual(a.seq->items[k], b.seq->items[k])) return false;
            return true;
        }
        case 8: {
            if (a.dict->pairs.size() != b.dict->pairs.size()) return false;
            for (size_t k = 0; k < a.dict->pairs.size(); k++) {
                if (!valEqual(a.dict->pairs[k].first, b.dict->pairs[k].first)) return false;
                if (!valEqual(a.dict->pairs[k].second, b.dict->pairs[k].second)) return false;
            }
            return true;
        }
        case 11: return a.code == b.code;
        default: return false;
    }
}

PyCode::PyCode()
    : argcount(0), posonly(0), kwonly(0), nlocals(0), stacksize(0),
      flags(0), firstlineno(0), minor(0), isModern(true) {}

int PyCode::coArgc() const { return argcount; }
bool PyCode::coVarargs() const { return (flags & 0x04) != 0; }
bool PyCode::coVarkw() const { return (flags & 0x08) != 0; }

static void walkInner(const std::shared_ptr<PyCode>& c, std::vector<std::shared_ptr<PyCode>>& out) {
    if (!c) return;
    out.push_back(c);
    for (const Value& v : c->consts) {
        if (v.isCode()) walkInner(v.code, out);
    }
}

void walkCodes(const std::shared_ptr<PyCode>& root, std::vector<std::shared_ptr<PyCode>>& out) {
    walkInner(root, out);
}

void collectAllConsts(const std::shared_ptr<PyCode>& root, std::vector<std::shared_ptr<PyCode>>& out) {
    walkCodes(root, out);
}

std::shared_ptr<PyCode> findQual(const std::shared_ptr<PyCode>& root, const std::string& qual) {
    std::vector<std::shared_ptr<PyCode>> all;
    walkCodes(root, all);
    for (auto& c : all) {
        if (c->qualname == qual || c->name == qual) return c;
    }
    return nullptr;
}

}
