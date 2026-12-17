#include "legrender.hpp"
#include "leglifter.hpp"
#include "legjunk.hpp"
#include "../evalmini/aliasfold.hpp"
#include "../evalmini/lambdadecode.hpp"
#include "../modfilter/modfilter.hpp"
#include "../modfilter/pyparse.hpp"
#include "../opcodemap/instrdecode.hpp"
#include <algorithm>
#include <set>

namespace unmeo {

static bool isAsciiStr(const std::string& s) {
    for (unsigned char c : s) if (c >= 128) return false;
    return true;
}

std::string renderFunctionLegacy(const std::shared_ptr<PyCode>& code, int isMethod) {
    std::vector<LegStmtPtr> body = extractBody(code);
    std::vector<std::string> args;
    for (int k = 0; k < code->argcount && k < (int)code->varnames.size(); k++) args.push_back(code->varnames[(size_t)k]);
    bool meth = isMethod == 1 || (isMethod < 0 && !args.empty() && args[0] == "self");
    if (meth && !args.empty()) args[0] = "self";
    std::string name = isAsciiStr(code->name) ? code->name : "func";
    std::string header = "def " + name + "(";
    for (size_t q = 0; q < args.size(); q++) {
        if (q) header += ", ";
        header += args[q];
    }
    header += "):";
    std::vector<std::string> lines = {header};
    LegFn tmp(code);
    for (auto& o : tmp.ops) {
        if (o.opname == "STORE_GLOBAL" && o.argval.s == "PROXY") {
            lines.push_back("    global PROXY");
            break;
        }
    }
    std::vector<std::string> blk = body.empty() ? std::vector<std::string>{"    pass"} : renderBlock(body, 1);
    lines.insert(lines.end(), blk.begin(), blk.end());
    std::string s;
    for (size_t q = 0; q < lines.size(); q++) {
        if (q) s += "\n";
        s += lines[q];
    }
    return s;
}

static std::shared_ptr<PyCode> unwrapLambdaChain(const std::shared_ptr<PyCode>& c) {
    std::set<const PyCode*> seen;
    seen.insert(c.get());
    std::shared_ptr<PyCode> cur = c;
    while (true) {
        std::vector<Ins> ins = decodeInsns(cur, cur->minor);
        if (ins.size() == 5 && ins[0].op == "PUSH_NULL" && ins[1].op == "LOAD_CONST" && ins[1].constval.isCode() && ins[2].op == "MAKE_FUNCTION"
                && ins[3].op == "CALL" && ins[3].arg == 0 && ins[4].op == "RETURN_VALUE") {
            std::shared_ptr<PyCode> inner = ins[1].constval.code;
            if (seen.count(inner.get())) return cur;
            seen.insert(inner.get());
            cur = inner;
            continue;
        }
        return cur;
    }
}

std::string renderFunctionAny(const std::shared_ptr<PyCode>& code, int isMethod);

std::string renderClassLegacy(const std::shared_ptr<PyCode>& cls) {
    std::vector<std::string> lines = {"class " + cls->name + ":"};
    std::vector<std::string> body;
    for (auto& k : cls->consts) {
        if (!k.isCode() || k.code->name == "<lambda>") continue;
        if (k.code->name == cls->name) continue;
        std::string txt = renderFunctionAny(k.code, 1);
        size_t a = 0;
        std::string t = txt;
        while (a <= t.size()) {
            size_t b = t.find('\n', a);
            std::string ln = b == std::string::npos ? t.substr(a) : t.substr(a, b - a);
            bool blank = ln.find_first_not_of(" \t\r") == std::string::npos;
            body.push_back(blank ? ln : "    " + ln);
            if (b == std::string::npos) break;
            a = b + 1;
        }
        body.push_back("");
    }
    if (body.empty()) body = {"    pass"};
    lines.insert(lines.end(), body.begin(), body.end());
    std::string s;
    for (size_t q = 0; q < lines.size(); q++) {
        if (q) s += "\n";
        s += lines[q];
    }
    return s;
}

std::vector<LegStmtPtr> pairImports(const std::vector<LegOp>& ops) {
    std::vector<LegStmtPtr> paired;
    size_t i = 0;
    size_t n = ops.size();
    while (i < n) {
        if (ops[i].opname == "IMPORT_NAME") {
            std::string mod = ops[i].argval.s;
            std::vector<std::string> names;
            size_t j = i + 1;
            bool lastFrom = false;
            while (j < n) {
                const std::string& opj = ops[j].opname;
                if (opj == "IMPORT_FROM") {
                    names.push_back(ops[j].argval.s);
                    lastFrom = true;
                    j++;
                } else if (lastFrom && (opj == "STORE_NAME" || opj == "STORE_FAST" || opj == "STORE_GLOBAL" || opj == "SWAP" || opj == "COPY")) {
                    lastFrom = false;
                    j++;
                } else break;
            }
            if (!names.empty()) {
                auto s = mkStmt("importfrom");
                s->module = mod;
                s->names = names;
                paired.push_back(s);
            } else {
                auto s = mkStmt("import");
                s->module = mod;
                paired.push_back(s);
            }
            i = j;
        } else i++;
    }
    return paired;
}

static std::string regexEscapeAll(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (isalnum((unsigned char)c) || c == '_') out += c;
        else {
            out += '\\';
            out += c;
        }
    }
    return out;
}

static bool holderCallIn(const std::vector<std::string>& holders, const std::string& key) {
    for (auto& h : holders) if (regexSearch("\\b" + regexEscapeAll(h) + "\\s*\\(", key)) return true;
    return false;
}

static bool stmtClean(const std::string& t, const std::vector<std::string>& holders, const std::vector<std::pair<std::string, std::string>>& dropRes);

static bool stmtCleanAst(const std::string& stripped) {
    ParseResult pr = parsePythonModule(stripped);
    if (!pr.ok) return false;
    NodePtr root = pr.root;
    if (!(root->body.size() == 1 && root->body[0]->kind == NExpr)) {
        if (root->body.size() == 1 && root->body[0]->kind == NReturn) return false;
        return true;
    }
    NodePtr node = root->body[0]->value;
    if (!node) return true;
    if (node->kind == NConstant) return false;
    if (node->kind == NCall && node->func && node->func->kind == NConstant) return false;
    if (node->kind == NCall && node->func && node->func->kind == NName) {
        const std::string& id = node->func->name;
        if (id == "None" || id == "int" || id == "float" || id == "bool" || id == "complex" || id == "str") return false;
        if (id == "print") {
            bool allNone = true;
            for (auto& a : node->args) if (!(a->kind == NConstant && a->text == "None")) allNone = false;
            if (allNone) return false;
        }
    }
    if (node->kind == NList || node->kind == NTuple || node->kind == NDict || node->kind == NSet) return false;
    if (node->kind == NReturn || startsWith(stripped, "return")) return false;
    return true;
}

static const std::vector<std::pair<std::string, std::string>>& dropResList() {
    static std::vector<std::pair<std::string, std::string>> v;
    if (v.empty()) {
        static const char* const names[] = {"__dat__", "__uyencoderdeptrai__", "pl", "fm", "pt", "ft", "et", "PYMEOMEO_OBJECT", "psrl", "pexept",
                                            "fmexept", "_fmexp", "decodethixautraihontao", "deptraicogisai", "idk", "deptraix2", "st", "deptrai",
                                            "BOMAYLASO1", "meostack", "walk_tb", "thoithiemoidungkhocnua", "_get_code_position", "PYMEOMEOMEWWW",
                                            "_byte_offset_to_character_offset", "exct", "_display_width", "_ExceptionPrintContext", "pymeomeoexception",
                                            "MEOMEODETHUONG", "uyencutechamping", "_RECURSIVE_CUTOFF", "_Anchors", "phamtuankiet", "TUOI_LON_DECODE",
                                            "file", "_", nullptr};
        for (int q = 0; names[q]; q++) v.push_back({names[q], "\\b" + regexEscapeAll(names[q]) + "\\b"});
    }
    return v;
}

bool stmtClean(const std::string& t, const std::vector<std::string>& holders, const std::vector<std::pair<std::string, std::string>>& dropRes) {
    std::string key = trimCopy(t);
    if (key.empty()) return false;
    if (key == "None" || key == "pass" || key == "...") return false;
    if (regexFull("\\w+ = None", key)) return false;
    if (regexFull("\\w+", key)) return false;
    if (regexSearch("\\[globals\\(\\)\\]\\s*=", t)) return false;
    if (regexSearch("open\\(__file__", t)) return false;
    if (t.find("<lambda>") != std::string::npos || t.find("JUNK") != std::string::npos) return false;
    if (isCjkText(t)) return false;
    for (auto& d : dropRes) if (regexSearch(d.second, t)) return false;
    return stmtCleanAst(key);
}

bool isClassBody(const std::shared_ptr<PyCode>& c) {
    std::vector<Ins> ins = decodeInsns(c, c->minor);
    for (auto& i : ins) if (i.op == "STORE_NAME" && i.nameval == "__qualname__") return true;
    return false;
}

static std::string stmtText(const LegStmtPtr& s) { return s ? s->src(0) : std::string(); }

std::vector<LegStmtPtr> liftWindow(Lifter& lf, int a, int b) {
    if (b <= a) return {};
    return lf.lift(a, b);
}

static Value decodeStoreGlobal(const std::vector<LegOp>& ins, int storeIdx) {
    int j = storeIdx - 1;
    while (j >= 0 && ins[(size_t)j].opname != "BUILD_MAP" && ins[(size_t)j].opname != "BUILD_LIST" && ins[(size_t)j].opname != "LOAD_CONST"
            && ins[(size_t)j].opname != "LOAD_ATTR" && ins[(size_t)j].opname != "CALL")
        j--;
    if (j < 0) { Value nv; nv.tag = 13; return nv; }
    const LegOp& o = ins[(size_t)j];
    if (o.opname == "LOAD_CONST" && o.argval.tag == 0) return Value::none();
    if (o.opname == "BUILD_MAP") {
        std::vector<std::shared_ptr<PyCode>> codes;
        int m = storeIdx - 1;
        while (m >= 0 && ins[(size_t)m].opname != "STORE_NAME" && ins[(size_t)m].opname != "STORE_GLOBAL") {
            if (ins[(size_t)m].opname == "LOAD_CONST" && ins[(size_t)m].argval.isCode()) codes.push_back(ins[(size_t)m].argval.code);
            m--;
        }
        std::reverse(codes.begin(), codes.end());
        std::vector<std::pair<std::shared_ptr<PyCode>, Value>> buf;
        for (auto& c : codes) {
            Value d = decodeLambdaLegacy(c);
            if (!isJunkValue(d)) buf.push_back({c, d});
        }
        Value d = Value::makeDict();
        size_t i2 = 0;
        while (i2 + 1 < buf.size()) {
            const Value& kv = buf[i2].second;
            const Value& vv = buf[i2 + 1].second;
            if (kv.tag == 4 && !looksJunkName(kv.s)) {
                d.dict->pairs.push_back({kv, vv});
                i2 += 2;
            } else i2++;
        }
        return d;
    }
    if (o.opname == "BUILD_LIST") {
        std::vector<std::shared_ptr<PyCode>> codes;
        int m = storeIdx - 1;
        while (m >= 0 && ins[(size_t)m].opname != "STORE_NAME" && ins[(size_t)m].opname != "STORE_GLOBAL") {
            if (ins[(size_t)m].opname == "LOAD_CONST" && ins[(size_t)m].argval.isCode()) codes.push_back(ins[(size_t)m].argval.code);
            m--;
        }
        std::reverse(codes.begin(), codes.end());
        std::vector<std::shared_ptr<PyCode>> unwrapped;
        std::set<const PyCode*> ids;
        for (auto& c : codes) ids.insert(c.get());
        for (auto& c : codes) {
            std::shared_ptr<PyCode> inner = unwrapLambdaChain(c);
            if (inner != c && ids.count(inner.get())) continue;
            unwrapped.push_back(inner);
        }
        std::vector<std::shared_ptr<PyCode>> uniq;
        std::set<const PyCode*> seenC;
        for (auto& c : unwrapped) {
            if (seenC.count(c.get())) continue;
            seenC.insert(c.get());
            uniq.push_back(c);
        }
        Value out = Value::makeSeq('L');
        out.seq->kind = 'L';
        for (auto& c : uniq) {
            Value d = decodeLambdaLegacy(c);
            if (!isJunkValue(d) && !(d.tag == 2 && (d.i == 0 || d.i == 1)) && !(d.tag == 1)) out.seq->items.push_back(d);
        }
        return out;
    }
    { Value nv; nv.tag = 13; return nv; }
}

Value decodeStoreGlobalPub(const std::vector<LegOp>& ins, int storeIdx) { return decodeStoreGlobal(ins, storeIdx); }

std::vector<std::pair<int, std::string>> collectModuleStmts(const std::shared_ptr<PyCode>& code) {
    LegFn fn(code);
    Lifter lf(&fn);
    std::vector<LegOp>& ins = fn.ops;
    int n = (int)ins.size();
    std::map<int, int> idx;
    for (int q = 0; q < n; q++) idx[ins[(size_t)q].offset] = q;
    std::vector<std::pair<int, std::string>> out;
    std::set<std::string> seen;
    std::vector<std::pair<int, int>> covered;
    std::vector<std::string> holders;
    for (auto& k : code->consts) if (k.isCode() && isDecodeHolderDef(k.code)) holders.push_back(k.code->name);
    std::set<std::string> selfread;
    for (int i = 0; i + 1 < n; i++) {
        if (ins[(size_t)i].opname == "LOAD_NAME" && ins[(size_t)i].argval.s == "open") {
            int k = i + 1;
            while (k < std::min(i + 6, n) && (ins[(size_t)k].opname == "PUSH_NULL" || ins[(size_t)k].opname == "LOAD_CONST" || ins[(size_t)k].opname == "MAKE_FUNCTION"
                                               || ins[(size_t)k].opname == "LOAD_NAME" || ins[(size_t)k].opname == "CALL" || ins[(size_t)k].opname == "NOT_TAKEN")) {
                if (ins[(size_t)k].opname == "LOAD_NAME" && ins[(size_t)k].argval.s == "__file__") {
                    for (int m = k; m < std::min(k + 20, n); m++) {
                        if (ins[(size_t)m].opname == "STORE_NAME" || ins[(size_t)m].opname == "STORE_FAST" || ins[(size_t)m].opname == "STORE_DEREF") {
                            selfread.insert(ins[(size_t)m].argval.s);
                            break;
                        }
                    }
                    break;
                }
                k++;
            }
        }
    }
    const auto& dropRes = dropResList();
    auto pushStmt = [&](int pos, const std::string& t) {
        if (t.empty()) return;
        std::string key = trimCopy(t);
        std::string g;
        if (regexGroup1Search("open\\(__file__[^)]*\\)(?:\\s+as\\s+(\\w+))?", key, g) && !g.empty()) selfread.insert(g);
        std::string m1;
        if (regexFull("(\\w+) = \\1\\.readlines\\(\\)", key)) {
            size_t p = key.find(" = ");
            if (p != std::string::npos) m1 = key.substr(0, p);
            if (selfread.count(m1)) return;
        }
        if (!holders.empty() && holderCallIn(holders, key)) return;
        if (key.empty() || seen.count(key) || !stmtClean(t, holders, dropRes)) return;
        seen.insert(key);
        out.push_back({pos, t});
    };
    auto inCovered = [&](int q) {
        for (auto& c : covered) if (c.first <= q && q < c.second) return true;
        return false;
    };
    auto liftGate = [&](int i, int j) -> std::vector<std::string> {
        int bodyA = i + 1;
        std::vector<std::tuple<int, int, int>> handlers;
        for (auto& e : fn.exctab) {
            int si = fn.idx(e.start), ei = fn.idx(e.end), hi = fn.idx(e.target);
            if (si < 0 || ei < 0 || hi < 0) continue;
            if (bodyA <= si && ei <= j && hi < j && hi >= ei) handlers.push_back({si, ei, hi});
        }
        if (handlers.empty()) {
            std::vector<std::string> r;
            for (auto& s : liftWindow(lf, bodyA, j)) {
                std::string t = stmtText(s);
                if (!t.empty() && stmtClean(t, holders, dropRes)) r.push_back(t);
            }
            return r;
        }
        int si = std::get<0>(handlers[0]);
        int ei = std::get<1>(handlers[0]);
        int hi = std::get<2>(handlers[0]);
        for (auto& h : handlers) if (std::get<0>(h) < si) { si = std::get<0>(h); ei = std::get<1>(h); hi = std::get<2>(h); }
        std::vector<std::string> lines;
        for (auto& s : liftWindow(lf, bodyA, ei)) {
            std::string t = stmtText(s);
            if (!t.empty() && stmtClean(t, holders, dropRes)) lines.push_back(t);
        }
        int m = hi;
        std::string excName;
        while (m < std::min(j, hi + 8)) {
            if ((ins[(size_t)m].opname == "LOAD_GLOBAL" || ins[(size_t)m].opname == "LOAD_NAME") && m + 1 < n
                    && (ins[(size_t)m + 1].opname == "CHECK_EXC_MATCH" || ins[(size_t)m + 1].opname == "CHECK_EG_MATCH")) {
                excName = ins[(size_t)m].argval.s;
                m += 2;
                break;
            }
            m++;
        }
        while (m < j && (ins[(size_t)m].opname == "POP_TOP" || ins[(size_t)m].opname == "PUSH_EXC_INFO")) m++;
        std::vector<std::string> hlines;
        for (auto& s : liftWindow(lf, m, j)) {
            std::string t = stmtText(s);
            if (!t.empty() && stmtClean(t, holders, dropRes) && !startsWith(trimCopy(t), "raise")) hlines.push_back(t);
        }
        covered.push_back({i, j});
        if (!hlines.empty()) {
            std::vector<std::string> inner = {"try:"};
            for (auto& x : lines) inner.push_back("    " + x);
            inner.push_back(excName.empty() ? "except:" : "except " + excName + ":");
            for (auto& x : hlines) inner.push_back("    " + x);
            return inner;
        }
        return lines;
    };
    int i = 0;
    while (i < n) {
        const LegOp& o = ins[(size_t)i];
        if (o.opname == "POP_JUMP_IF_FALSE" || o.opname == "POP_JUMP_IF_TRUE") {
            int ti = o.argval.tag == 2 && idx.count((int)o.argval.i) ? idx[(int)o.argval.i] : -1;
            if (ti > i) {
                int j = ti;
                if (j - 1 > i + 1 && ins[(size_t)j - 1].opname == "JUMP_FORWARD") j--;
                bool guardDone = false;
                if (o.opname == "POP_JUMP_IF_FALSE") {
                    int k = i - 1;
                    while (k > 0 && ins[(size_t)k].opname != "COMPARE_OP") k--;
                    if (k > 0 && (ins[(size_t)k].argval.s == "==" || ins[(size_t)k].argval.s == "is" || ins[(size_t)k].argval.s == "is not" || ins[(size_t)k].argval.s == "!=")) {
                        int lo = std::max(0, k - 10);
                        bool hasName = false;
                        for (int m = lo; m < k; m++) if ((ins[(size_t)m].opname == "LOAD_NAME" || ins[(size_t)m].opname == "LOAD_GLOBAL") && ins[(size_t)m].argval.s == "__name__") hasName = true;
                        if (hasName) {
                            for (int m = k - 1; m > lo; m--) {
                                if (ins[(size_t)m].opname == "LOAD_CONST" && ins[(size_t)m].argval.isCode()) {
                                    Value d = decodeLambdaLegacy(ins[(size_t)m].argval.code);
                                    if (!isJunkValue(d) && d.tag != 0) {
                                        std::vector<std::string> btxt = liftGate(i, j);
                                        if (!btxt.empty()) {
                                            out.push_back({i, "if __name__ == " + pyRepr(d) + ":"});
                                            for (auto& x : btxt) out.push_back({i, "    " + x});
                                        }
                                    }
                                    guardDone = true;
                                    int cfrom = i;
                                    for (auto& e : fn.exctab) {
                                        int esi = fn.idx(e.start), eei = fn.idx(e.end);
                                        if (esi >= 0 && eei > i && esi <= i) cfrom = std::min(cfrom, esi);
                                    }
                                    covered.push_back({cfrom, j});
                                    break;
                                }
                            }
                        }
                    }
                }
                if (!guardDone && !inCovered(i)) {
                    for (auto& s : liftWindow(lf, i + 1, j)) pushStmt(i, stmtText(s));
                }
            }
        } else if (o.opname == "PUSH_NULL") {
            if (!inCovered(i)) {
                int depth = 0;
                int j = i;
                while (j < std::min(i + 60, n)) {
                    if (ins[(size_t)j].opname == "PUSH_NULL") depth++;
                    else if (ins[(size_t)j].opname == "CALL" || ins[(size_t)j].opname == "CALL_FUNCTION") {
                        depth--;
                        if (depth == 0) break;
                    }
                    j++;
                }
                if (j < std::min(i + 60, n) && depth == 0) {
                    int end = j + 1;
                    if (end < n && ins[(size_t)end].opname == "POP_TOP") {
                        for (auto& s : liftWindow(lf, i, end + 1)) pushStmt(i, stmtText(s));
                    }
                }
            }
        }
        i++;
    }
    for (auto& e : fn.exctab) {
        int si = fn.idx(e.start), ei = fn.idx(e.end);
        if (si < 0 || ei < 0 || ei <= si) continue;
        if (ei - si > 400 || inCovered(si)) continue;
        for (auto& s : liftWindow(lf, si, ei)) pushStmt(si, stmtText(s));
    }
    std::stable_sort(out.begin(), out.end(), [](const std::pair<int, std::string>& a, const std::pair<int, std::string>& b) { return a.first < b.first; });
    return out;
}

}
