#include "legmodel.hpp"
#include "../opcodemap/instrdecode.hpp"
#include <algorithm>
#include <set>

namespace unmeo {

const char* const kJunkExcName = "\xe7\xb6\x84\xe7\x83\xb8\xe5\x92\xae";

LegVal::LegVal(std::string k) : kind(std::move(k)), nextI(-1), inplace(false) {}
LegValPtr mkVal(const std::string& kind) {
    return std::make_shared<LegVal>(kind);
}

LegValPtr mkVal(const std::string& kind, const Value& v) {
    auto r = std::make_shared<LegVal>(kind);
    r->val = v;
    return r;
}

LegValPtr mkVal(const std::string& kind, const std::string& op, std::vector<LegValPtr> parts) {
    auto r = std::make_shared<LegVal>(kind);
    r->op = op;
    r->parts = std::move(parts);
    return r;
}

LegValPtr mkVal(const std::string& kind, Value v, std::vector<LegValPtr> parts) {
    auto r = std::make_shared<LegVal>(kind);
    r->val = std::move(v);
    r->parts = std::move(parts);
    return r;
}

LegValPtr mkName(const std::string& n) {
    return mkVal("name", Value::makeStr(n));
}

LegValPtr mkConst(const Value& v) {
    return mkVal("const", v);
}

bool LegVal::valIsNone() const { return val.tag == 0; }
bool LegVal::valIsStr(const std::string& s) const { return val.tag == 4 && val.s == s; }
bool LegVal::isJunkTag() const { return val.tag == 19; }

std::string LegVal::src() const {
    const std::string& k = kind;
    if (k == "const") return pyrepr(val);
    if (k == "name") return val.tag == 4 ? val.s : pyrepr(val);
    if (k == "attr") {
        std::string base = parts.empty() ? "?" : parts[0]->src();
        return base + "." + (val.tag == 4 ? val.s : std::string());
    }
    if (k == "call") {
        LegValPtr f = parts.empty() ? mkName("?") : parts[0];
        if (f->kind == "attr" && f->valIsStr("join") && !f->parts.empty() && f->parts[0]->kind == "const"
                && f->parts[0]->val.tag == 4 && !args.empty()) {
            return pyrepr(f->parts[0]->val) + ".join(" + args[0]->src() + ")";
        }
        std::string a;
        for (size_t q = 0; q < args.size(); q++) {
            if (q) a += ", ";
            a += args[q]->src();
        }
        for (auto& kw : kws) {
            if (!a.empty()) a += ", ";
            a += kw.first + "=" + kw.second->src();
        }
        return f->src() + "(" + a + ")";
    }
    if (k == "binop") {
        if (inplace) return parts[0]->src() + " " + op + " " + parts[1]->src();
        return "(" + parts[0]->src() + " " + op + " " + parts[1]->src() + ")";
    }
    if (k == "cmp" || k == "contains" || k == "boolop") {
        return "(" + parts[0]->src() + " " + op + " " + parts[1]->src() + ")";
    }
    if (k == "tuple") {
        std::string inner;
        for (size_t q = 0; q < parts.size(); q++) {
            if (q) inner += ", ";
            inner += parts[q]->src();
        }
        if (parts.size() == 1) return "(" + inner + ",)";
        return "(" + inner + ")";
    }
    if (k == "list") {
        std::string s = "[";
        for (size_t q = 0; q < parts.size(); q++) {
            if (q) s += ", ";
            s += parts[q]->src();
        }
        return s + "]";
    }
    if (k == "dict") {
        std::string s = "{";
        for (size_t q = 0; q < parts.size(); q++) {
            if (q) s += ", ";
            s += parts[q]->src() + ": " + (q < kws.size() ? kws[q].second->src() : std::string("None"));
        }
        return s + "}";
    }
    if (k == "sub") return parts[0]->src() + "[" + parts[1]->src() + "]";
    if (k == "slice") return parts[0]->src() + "[" + val.s + "]";
    if (k == "ifexp") return "(" + parts[0]->src() + " if " + parts[1]->src() + " else " + parts[2]->src() + ")";
    if (k == "not") return "(not " + parts[0]->src() + ")";
    if (k == "listcomp" || k == "genexpr" || k == "closure" || k == "raw") return val.s;
    if (k == "unop") return op + "(" + parts[0]->src() + ")";
    if (k == "null") return "NULL";
    if (k == "closures") return "";
    if (k == "genexpr_pending") return "<" + (val.code ? val.code->name : std::string("genexpr")) + ">";
    if (k == "lambda_unknown") return "<lambda>";
    return "<?" + k + ">";
}

LegStmt::LegStmt(std::string k) : kind(std::move(k)) {}

LegStmtPtr mkStmt(const std::string& k) { return std::make_shared<LegStmt>(k); }

LegStmtPtr mkExprStmt(LegValPtr v) {
    auto s = std::make_shared<LegStmt>("expr");
    s->value = std::move(v);
    return s;
}

LegStmtPtr mkAssign(std::vector<LegValPtr> targets, LegValPtr value) {
    auto s = std::make_shared<LegStmt>("assign");
    s->targets = std::move(targets);
    s->value = std::move(value);
    return s;
}

LegStmtPtr mkReturn(LegValPtr v) {
    auto s = std::make_shared<LegStmt>("return");
    s->value = std::move(v);
    return s;
}

std::string LegStmt::src(int ind) const {
    std::string p;
    for (int q = 0; q < ind; q++) p += "    ";
    const std::string& k = kind;
    if (k == "assign") {
        std::string ts;
        for (size_t q = 0; q < targets.size(); q++) {
            if (q) ts += ", ";
            ts += targets[q]->src();
        }
        return p + ts + " = " + (value ? value->src() : std::string("None"));
    }
    if (k == "aug") return p + targets[0]->src() + " " + op + " " + value->src();
    if (k == "expr") return p + (value ? value->src() : std::string("None"));
    if (k == "return") return p + "return " + (value ? value->src() : std::string("None"));
    if (k == "if" || k == "while") {
        std::string h = k == "if" ? "if " : "while ";
        std::vector<std::string> out;
        out.push_back(p + h + (test ? test->src() : std::string("None")) + ":");
        for (auto& l : renderBlock(body, ind + 1)) out.push_back(l);
        if (k == "if" && !orelse.empty()) {
            out.push_back(p + "else:");
            for (auto& l : renderBlock(orelse, ind + 1)) out.push_back(l);
        }
        std::string s;
        for (size_t q = 0; q < out.size(); q++) {
            if (q) s += "\n";
            s += out[q];
        }
        return s;
    }
    if (k == "for") {
        std::string ts;
        for (size_t q = 0; q < targets.size(); q++) {
            if (q) ts += ", ";
            ts += targets[q]->src();
        }
        std::vector<std::string> out;
        out.push_back(p + "for " + ts + " in " + (iter ? iter->src() : std::string("?")) + ":");
        for (auto& l : renderBlock(body, ind + 1)) out.push_back(l);
        if (!orelse.empty()) {
            out.push_back(p + "else:");
            for (auto& l : renderBlock(orelse, ind + 1)) out.push_back(l);
        }
        std::string s;
        for (size_t q = 0; q < out.size(); q++) {
            if (q) s += "\n";
            s += out[q];
        }
        return s;
    }
    if (k == "raise") return p + (value ? "raise " + value->src() : std::string("raise"));
    if (k == "import") return p + "import " + module;
    if (k == "importfrom") {
        std::string s = p + "from " + module + " import ";
        for (size_t q = 0; q < names.size(); q++) {
            if (q) s += ", ";
            s += names[q];
        }
        return s;
    }
    if (k == "pass") return p + "pass";
    if (k == "nesteddef") {
        std::string s;
        std::vector<std::string> lines;
        size_t a = 0;
        std::string t = text;
        while (a <= t.size()) {
            size_t b = t.find('\n', a);
            if (b == std::string::npos) {
                lines.push_back(t.substr(a));
                break;
            }
            lines.push_back(t.substr(a, b - a));
            a = b + 1;
        }
        if (lines.empty() || (lines.size() == 1 && lines[0].empty())) lines = {"pass"};
        for (size_t q = 0; q < lines.size(); q++) {
            if (q) s += "\n";
            bool blank = lines[q].find_first_not_of(" \t\r") == std::string::npos;
            s += blank ? "" : p + lines[q];
        }
        return s;
    }
    if (k == "break") return p + "break";
    if (k == "continue") return p + "continue";
    if (k == "del") return p + "del " + targets[0]->src();
    if (k == "global") {
        std::string s = p + "global ";
        for (size_t q = 0; q < names.size(); q++) {
            if (q) s += ", ";
            s += names[q];
        }
        return s;
    }
    if (k == "with") {
        std::vector<std::string> out;
        if (!targets.empty()) out.push_back(p + "with " + value->src() + " as " + targets[0]->src() + ":");
        else out.push_back(p + "with " + value->src() + ":");
        for (auto& l : renderBlock(body, ind + 1)) out.push_back(l);
        std::string s;
        for (size_t q = 0; q < out.size(); q++) {
            if (q) s += "\n";
            s += out[q];
        }
        return s;
    }
    if (k == "try") {
        std::vector<std::string> out;
        out.push_back(p + "try:");
        for (auto& l : renderBlock(body, ind + 1)) out.push_back(l);
        for (auto& h : handlers) {
            if (h.type) {
                if (!h.name.empty()) out.push_back(p + "except " + h.type->src() + " as " + h.name + ":");
                else out.push_back(p + "except " + h.type->src() + ":");
            } else out.push_back(p + "except:");
            for (auto& l : renderBlock(h.body, ind + 1)) out.push_back(l);
        }
        if (!orelse.empty()) {
            out.push_back(p + "else:");
            for (auto& l : renderBlock(orelse, ind + 1)) out.push_back(l);
        }
        std::string s;
        for (size_t q = 0; q < out.size(); q++) {
            if (q) s += "\n";
            s += out[q];
        }
        return s;
    }
    if (k == "comment") return p + "# " + value->src();
    return p + "<?" + k + ">";
}

std::vector<std::string> renderBlock(const std::vector<LegStmtPtr>& stmts, int ind) {
    std::vector<std::string> lines;
    for (auto& st : stmts) {
        std::string s = st->src(ind);
        size_t a = 0;
        while (a <= s.size()) {
            size_t b = s.find('\n', a);
            if (b == std::string::npos) {
                if (a < s.size() || lines.empty()) lines.push_back(s.substr(a));
                break;
            }
            lines.push_back(s.substr(a, b - a));
            a = b + 1;
        }
    }
    if (lines.empty()) {
        std::string p;
        for (int q = 0; q < ind; q++) p += "    ";
        lines.push_back(p + "pass");
    }
    return lines;
}

std::string pyrepr(const Value& v) {
    if (v.tag == 19) return "JUNK";
    return pyRepr(v);
}

std::string legOpArgName(const LegOp& o) {
    if (o.argval.tag == 4) return o.argval.s;
    if (o.argrepr.find('+') != std::string::npos) {
        size_t p = o.argrepr.rfind('+');
        std::string s = o.argrepr.substr(p + 1);
        size_t a = s.find_first_not_of(" \t");
        size_t b = s.find_last_not_of(" \t");
        return a == std::string::npos ? "" : s.substr(a, b - a + 1);
    }
    return o.argrepr;
}

Value jianBytesToInt(const std::vector<unsigned char>& b) {
    static const std::string pre = "0xFFFFFFFF/";
    bool hasPre = b.size() >= pre.size();
    if (hasPre) for (size_t k = 0; k < pre.size(); k++) if (b[k] != (unsigned char)pre[k]) hasPre = false;
    size_t a = hasPre ? pre.size() : 0;
    std::string dec;
    std::vector<int> digits;
    for (size_t k = a; k < b.size(); k++) {
        int carry = b[k];
        for (int q = (int)digits.size() - 1; q >= 0; q--) {
            int v = digits[q] * 256 + carry;
            digits[q] = v % 10;
            carry = v / 10;
        }
        while (carry) {
            digits.insert(digits.begin(), carry % 10);
            carry /= 10;
        }
    }
    for (int dg : digits) dec += (char)('0' + dg);
    if (dec.empty()) dec = "0";
    if (dec.size() > 18) {
        Value v;
        v.tag = 2;
        v.s = dec;
        return v;
    }
    return Value::makeInt(std::stoll(dec));
}

static const std::set<std::string>& runtimeDropSet() {
    static std::set<std::string> s = {
        "__dat__", "__uyencoderdeptrai__", "pl", "fm", "pt", "ft", "et", "PYMEOMEO_OBJECT", "psrl", "pexept",
        "fmexept", "_fmexp", "decodethixautraihontao", "deptraicogisai", "idk", "deptraix2", "st", "deptrai",
        "BOMAYLASO1", "meostack", "walk_tb", "thoithiemoidungkhocnua", "_get_code_position", "PYMEOMEOMEWWW",
        "_byte_offset_to_character_offset", "exct", "_display_width", "_ExceptionPrintContext", "pymeomeoexception",
        "try\xe1\x85\xa0", "except\xe1\x85\xa0", "MEOMEODETHUONG", "uyencutechamping", "_RECURSIVE_CUTOFF", "_Anchors",
        "phamtuankiet", "TUOI_LON_DECODE", "file", "_"
    };
    return s;
}

bool isRuntimeDrop(const std::string& n) { return runtimeDropSet().count(n) > 0; }

bool isBuiltinRole(const std::string& n) {
    static const std::set<std::string> s = {"eval", "str", "bool", "type", "int", "bytes", "vars", "callable",
                                            "list", "map", "__import__", "bytearray", "len", "print", "input", "chr", "globals", "open"};
    return s.count(n) > 0;
}

std::string legacyAliasTable(const std::string& n) {
    static const std::map<std::string, std::string> tbl = {
        {"\xe5\x80\xbf\xe7\x81\xa3\xe9\xaa\xa0", "eval"},
        {"\xe7\xaa\xb1\xe8\xac\x8e\xe9\xaa\x81", "bool"},
        {"\xe5\xa5\xba\xe7\xa4\x88\xe6\x89\xab", "str"},
        {"\xe6\x84\xa9\xe5\x96\xb0\xe9\x8e\x86", "type"},
        {"\xe7\xbd\x82\xe7\xac\xa0\xe5\x8e\xae", "int"},
        {"\xe5\x94\x88\xe9\xb4ӣ\xe9\xb3\x91", "bytes"},
        {"\xe6\x81\xa3\xe8\xb8\xac\xe4\xbe\xa4", "vars"},
        {"\xe6\xb0\xb0\xe6\xb8\x81\xe9\x9b\x83", "callable"},
        {"\xe6\x98\xa7\xe7\xa8\x8a\xe5\x93\xb3", "list"},
        {"\xe8\x8c\xa7\xe7\xbc\xb1\xe9\xb8\xbd", "map"},
        {"\xe4\xbe\x9b\xe7\x83\x90\xe9\xb6\x85", "__import__"},
        {"\xe9\xaa\xa8\xe5\xb3\xac\xe5\xad\xbc", "bytearray"},
        {"\xe9\xa3\x86\xe9\xbb\xba\xe6\x9b\x96", "len"},
        {"try\xe1\x85\xa0", "print"},
        {"except\xe1\x85\xa0", "input"},
        {"\xe7\xad\x98\xe5\x8f\xba\xe7\x9f\xbc", "__builtins__"},
        {"\xe8\x93\x92\xe9\xbb\xa0\xe7\xaa\xa7", "chr"},
        {"\xe5\x89\xaa\xe5\x9c\xb6\xe9\xa7\x83", "jian"},
        {"\xe7\xa2\xb3\xe6\xb9\xb3\xe7\x96\xbd", "cat"},
        {"\xe9\x92\xb6\xe8\xa6\x89\xe6\x90\xbe", "ky"}
    };
    auto it = tbl.find(n);
    return it == tbl.end() ? std::string() : it->second;
}

LegFn::LegFn(const std::shared_ptr<PyCode>& c) : code(c), argcount(c->argcount), isMethod(false) {
    name = c->name;
    varnames = c->varnames;
    for (int k = 0; k < c->argcount && k < (int)c->varnames.size(); k++) args.push_back(c->varnames[(size_t)k]);
    isMethod = !args.empty() && args[0] == "self";
    if (!isMethod) isMethod = !varnames.empty() && varnames[0] == "self";
    exctab = parseExcTable(c->exctable);
    std::vector<Ins> raw = decodeInsns(c, c->minor);
    std::vector<LegOp> kept;
    size_t i = 0;
    size_t n = raw.size();
    static const char* const drop1[] = {"CACHE", "RESUME", "NOP", "EXTENDED_ARG", "MAKE_CELL", "COPY_FREE_VARS", "RETURN_GENERATOR",
                                        "CALL_INTRINSIC_1", "INTRINSIC_1", "INTRINSIC_2", "LOAD_FAST_AND_CLEAR", "SETUP_ANNOTATIONS", nullptr};
    auto inList = [](const std::string& s, const char* const* lst) { for (int q = 0; lst[q]; q++) if (s == lst[q]) return true; return false; };
    while (i < n) {
        const Ins& x = raw[i];
        const std::string& op = x.op;
        if (inList(op, drop1)) {
            i++;
            continue;
        }
        if (op == "POP_EXCEPT" || op == "RERAISE" || op == "PUSH_EXC_INFO" || op == "CHECK_EXC_MATCH") {
            i++;
            while (i < n && (raw[i].op == "NOP" || raw[i].op == "EXTENDED_ARG" || raw[i].op == "CACHE" || raw[i].op == "RESUME")) i++;
            if (i < n && (raw[i].op == "POP_JUMP_IF_FALSE" || raw[i].op == "POP_JUMP_IF_TRUE")) i++;
            continue;
        }
        if (op == "RAISE_VARARGS") {
            i++;
            continue;
        }
        LegOp o;
        o.offset = x.off;
        o.opname = op;
        o.arg = x.arg;
        o.hasArg = true;
        o.argrepr = x.argrepr;
        if (op == "JUMP_FORWARD" || op == "JUMP_BACKWARD" || op == "POP_JUMP_IF_FALSE" || op == "POP_JUMP_IF_TRUE"
                || op == "POP_JUMP_IF_NONE" || op == "POP_JUMP_IF_NOT_NONE" || op == "FOR_ITER" || op == "JUMP_BACKWARD_NO_INTERRUPT"
                || op == "JUMP_IF_FALSE_OR_POP" || op == "JUMP_IF_TRUE_OR_POP" || op == "SEND" || op == "JUMP_NO_INTERRUPT"
                || op == "CHECK_EG_MATCH") {
            if (x.hasTarget) o.argval = Value::makeInt(x.target);
        } else if (op == "COMPARE_OP" || op == "IS_OP" || op == "CONTAINS_OP" || op == "BINARY_OP") {
            o.argval = Value::makeStr(x.nameval);
        } else if (op == "BUILD_TUPLE" || op == "BUILD_LIST" || op == "BUILD_MAP" || op == "BUILD_SLICE" || op == "SWAP"
                || op == "COPY" || op == "UNPACK_SEQUENCE" || op == "CALL" || op == "LIST_APPEND" || op == "LIST_EXTEND"
                || op == "UNARY_NEG" || op == "UNARY_INVERT" || op == "UNARY_POS" || op == "UNARY_NOT" || op == "SET_FUNCTION_ATTRIBUTE"
                || op == "BUILD_SET" || op == "BUILD_STRING" || op == "BUILD_CONST_KEY_MAP" || op == "MAP_ADD" || op == "SET_ADD"
                || op == "DICT_UPDATE" || op == "DICT_MERGE" || op == "LOAD_COMMON_CONSTANT" || op == "MAKE_FUNCTION" || op == "RAISE_VARARGS"
                || op == "YIELD_VALUE" || op == "BEFORE_WITH" || op == "GET_LEN" || op == "INTERPOLATION") {
            o.argval = Value::makeInt(x.argint);
        } else if (!x.nameval.empty() && (op == "LOAD_GLOBAL" || op == "LOAD_NAME" || op == "LOAD_FAST" || op == "LOAD_FAST_CHECK"
                || op == "LOAD_DEREF" || op == "LOAD_FAST_BORROW" || op == "STORE_FAST" || op == "STORE_DEREF" || op == "STORE_NAME"
                || op == "STORE_GLOBAL" || op == "STORE_ATTR" || op == "IMPORT_NAME" || op == "IMPORT_FROM" || op == "DELETE_FAST"
                || op == "DELETE_NAME" || op == "DELETE_GLOBAL" || op == "LOAD_CLOSURE" || op == "LOAD_ATTR" || op == "DELETE_ATTR"
                || op == "IMPORT_STAR" || op == "STORE_SUBSCR" || op == "LOAD_SUPER_ATTR" || op == "LOAD_FROM_DICT_OR_GLOBALS")) {
            o.argval = Value::makeStr(x.nameval);
        } else if (x.constval.tag != 13) {
            o.argval = x.constval;
        }
        o.line = x.line;
        o.name = x.nameval;
        o.attr = op == "LOAD_ATTR" ? legOpArgName(o) : x.nameval;
        kept.push_back(o);
        i++;
    }
    std::vector<int> keptOffsets;
    keptOffsets.reserve(kept.size());
    for (auto& o : kept) keptOffsets.push_back(o.offset);
    for (auto& o : kept) {
        if (o.opname == "JUMP_FORWARD" || o.opname == "JUMP_BACKWARD" || o.opname == "POP_JUMP_IF_FALSE" || o.opname == "POP_JUMP_IF_TRUE"
                || o.opname == "POP_JUMP_IF_NONE" || o.opname == "POP_JUMP_IF_NOT_NONE" || o.opname == "FOR_ITER" || o.opname == "JUMP_BACKWARD_NO_INTERRUPT") {
            if (o.argval.tag != 2) continue;
            long long t = o.argval.s.empty() ? o.argval.i : std::stoll(o.argval.s);
            auto it = std::lower_bound(keptOffsets.begin(), keptOffsets.end(), t);
            if (it != keptOffsets.end()) o.argval = Value::makeInt(*it);
        }
    }
    for (size_t q = 0; q < kept.size(); q++) offsetIndex[kept[q].offset] = (int)q;
    for (auto& e : exctab) {
        auto it = offsetIndex.find(e.target);
        if (it == offsetIndex.end()) continue;
        int ti = it->second;
        int j = ti;
        while (j < (int)kept.size() && (kept[(size_t)j].opname == "LOAD_GLOBAL" || kept[(size_t)j].opname == "LOAD_NAME"
                || kept[(size_t)j].opname == "CHECK_EXC_MATCH" || kept[(size_t)j].opname == "POP_JUMP_IF_FALSE" || kept[(size_t)j].opname == "POP_TOP")) {
            j++;
        }
        exStart[e.start] = j < (int)kept.size() ? j : ti;
    }
    ops = std::move(kept);
}

int LegFn::idx(long long off) const {
    auto it = offsetIndex.find((int)off);
    return it == offsetIndex.end() ? -1 : it->second;
}

bool LegFn::hasIdx(long long off) const { return offsetIndex.count((int)off) > 0; }

const LegOp* LegFn::op(long long i) const {
    return i >= 0 && i < (long long)ops.size() ? &ops[(size_t)i] : nullptr;
}

}
