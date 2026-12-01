#include "renvalue.hpp"
#include <cstdio>

namespace unmeo {

RVal RVal::plain(const std::string& s) {
    RVal v;
    v.text = s;
    return v;
}

RVal RVal::of(const char* k, const std::string& t) {
    RVal v;
    v.kind = k;
    v.text = t;
    return v;
}

bool isNullText(const RVal& v) {
    return v.isPlain() && v.text == kNullText;
}

bool rvIsCall(const RVal& v) {
    return v.isKind("CALL");
}

static std::string pyStrRepr(const std::string& s) {
    return pyReprStr(s);
}

std::string rvTupleRepr(const RVal& v) {
    std::string s = "('" + v.kind + "', " + pyStrRepr(v.text);
    for (auto& e : v.extra) s += ", " + pyStrRepr(e);
    return s + ")";
}

RVal rvUnwrap(const RVal& v, const AliasState& al) {
    if (v.isKind("LIST")) {
        std::string s = "[";
        for (size_t k = 0; k < v.items.size(); k++) {
            if (k) s += ", ";
            s += rvText(RVal::plain(v.items[k]), al);
        }
        s += "]";
        return RVal::plain(s);
    }
    if (v.isKind("LAM") || v.isKind("CALL") || v.isKind("VAL")) {
        return RVal::plain(v.text);
    }
    if (v.isKind("CJK")) {
        auto it = al.materialized.find(v.text);
        if (it != al.materialized.end()) return RVal::plain(it->second);
        return v;
    }
    if (v.isKind("EXC")) {
        return RVal::plain(v.text);
    }
    return v;
}

std::string rvText(const RVal& v, const AliasState& al) {
    RVal u = rvUnwrap(v, al);
    if (u.isKind("AUG") || u.isKind("IMPORT") || u.isKind("IMPORTFROM")) return rvTupleRepr(u);
    return u.text;
}

std::string pyReprStr(const std::string& s) {
    bool hasS = false, hasD = false;
    for (char c : s) {
        if (c == '\'') hasS = true;
        if (c == '"') hasD = true;
    }
    char q = (hasS && !hasD) ? '"' : '\'';
    std::string out(1, q);
    for (size_t k = 0; k < s.size(); k++) {
        unsigned char c = (unsigned char)s[k];
        if (c == (unsigned char)q) {
            out += "\\";
            out += q;
        } else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 0x20 || c == 0x7f) {
            char buf[8];
            snprintf(buf, sizeof(buf), "\\x%02x", c);
            out += buf;
        } else out += s[k];
    }
    out += q;
    return out;
}

std::string pyReprBytes(const std::vector<unsigned char>& raw) {
    std::string out = "b'";
    for (unsigned char c : raw) {
        if (c == '\\') out += "\\\\";
        else if (c == '\'') out += "\\'";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c >= 0x20 && c < 0x7f) out += (char)c;
        else {
            char buf[8];
            snprintf(buf, sizeof(buf), "\\x%02x", c);
            out += buf;
        }
    }
    out += "'";
    return out;
}

std::string pyReprTuple(const std::vector<Value>& items) {
    std::string out = "(";
    for (size_t p = 0; p < items.size(); p++) {
        if (p) out += ", ";
        out += rvLit(items[p]);
    }
    if (items.size() == 1) out += ",";
    out += ")";
    return out;
}

std::string sliceRepr(const Value& v) {
    std::vector<Value> items = v.seq ? v.seq->items : std::vector<Value>();
    std::string s = "slice(";
    for (size_t k = 0; k < items.size(); k++) {
        if (k) s += ", ";
        s += rvLit(items[k]);
    }
    return s + ")";
}

std::string rvLit(const Value& v) {
    if (v.tag == 19) return "";
    if (v.tag == 17 && v.seq) return sliceRepr(v);
    if (v.tag == 1) return v.b ? "True" : "False";
    if (v.tag == 0) return "None";
    if (v.tag == 4) return pyReprStr(v.s);
    if (v.tag == 5) return pyReprBytes(v.raw);
    if (v.tag == 6) {
        std::vector<Value> items;
        if (v.seq) items = v.seq->items;
        return pyReprTuple(items);
    }
    return pyRepr(v);
}

bool nameIsJunkTarget(const std::string& nm) {
    return isCjkText(nm) || nm == "_";
}

}
