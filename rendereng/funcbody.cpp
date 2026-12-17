#include "blockgen.hpp"
#include <cstdlib>
#include "../marshalcore/pyvalue.hpp"

namespace unmeo {

static std::unordered_map<const PyCode*, std::vector<std::string>> gPos;
static std::unordered_map<const PyCode*, std::map<std::string, std::string>> gKw;
static std::set<const PyCode*> gDone;

static bool isTriv(const Ins& o) {
    return o.op == "EXTENDED_ARG" || o.op == "NOT_TAKEN" || o.op == "NOP";
}

static void splitTop(const std::string& txt, std::vector<std::string>& out) {
    std::string inner = strStrip(txt);
    if (inner.size() < 2 || inner.front() != '(' || inner.back() != ')') {
        if (!inner.empty()) out.push_back(inner);
        return;
    }
    inner = inner.substr(1, inner.size() - 2);
    int depth = 0;
    char q = 0;
    std::string cur;
    for (size_t k = 0; k < inner.size(); k++) {
        char c = inner[k];
        if (q) {
            cur += c;
            if (c == '\\' && k + 1 < inner.size()) cur += inner[++k];
            else if (c == q) q = 0;
            continue;
        }
        if (c == '\'' || c == '"') {
            q = c;
            cur += c;
            continue;
        }
        if (c == '(' || c == '[' || c == '{') depth++;
        else if (c == ')' || c == ']' || c == '}') depth--;
        if (c == ',' && depth == 0) {
            out.push_back(strStrip(cur));
            cur.clear();
            continue;
        }
        cur += c;
    }
    if (!strStrip(cur).empty()) out.push_back(strStrip(cur));
}

static bool isValOp(const std::string& op) {
    static const char* const lst[] = {
        "EXTENDED_ARG", "NOT_TAKEN", "NOP", "PUSH_NULL", "LOAD_CONST", "LOAD_NAME", "LOAD_GLOBAL",
        "LOAD_FAST", "LOAD_FAST_BORROW", "LOAD_FAST_CHECK", "LOAD_DEREF", "LOAD_CLOSURE", "LOAD_SMALL_INT",
        "LOAD_COMMON_CONSTANT", "MAKE_FUNCTION", "SET_FUNCTION_ATTRIBUTE", "COPY_FREE_VARS", "CALL",
        "CALL_FUNCTION_EX", "CALL_KW", "LOAD_ATTR", "LOAD_METHOD", "BINARY_OP", "BINARY_SUBSCR", "COMPARE_OP",
        "BUILD_TUPLE", "BUILD_LIST", "BUILD_MAP", "BUILD_CONST_KEY_MAP", "BUILD_STRING", "BUILD_SLICE",
        "BUILD_SET", "LIST_APPEND", "LIST_EXTEND", "SET_ADD", "MAP_ADD", "FORMAT_VALUE", "FORMAT_SIMPLE",
        "TO_BOOL", "IS_OP", "CONTAINS_OP", "UNARY_NEGATIVE", "UNARY_NOT", "UNARY_INVERT", "GET_ITER",
        "COPY", "SWAP", "IMPORT_NAME", "IMPORT_FROM", "BINARY_SLICE", "STORE_FAST_LOAD_FAST",
    };
    for (const char* q : lst) if (op == q) return true;
    return false;
}

static int stmtStart(const std::vector<Ins>& in, const std::vector<char>& sk, int from) {
    int k = from;
    while (k > 0) {
        int q = k - 1;
        while (q >= 0 && sk[(size_t)q]) q--;
        if (q < 0) break;
        const std::string& op = in[(size_t)q].op;
        if (op == "LOAD_CONST" && in[(size_t)q].constval.isCode()) {
            k = q;
            continue;
        }
        if (!isValOp(op)) break;
        k = q;
    }
    return k;
}

static void scanDefs(const std::shared_ptr<PyCode>& p, const AliasState& al) {
    if (!p || gDone.count(p.get())) return;
    gDone.insert(p.get());
    std::vector<Ins> in = decodeInsns(p, p->minor);
    std::vector<char> sk(in.size(), 0);
    int n = (int)in.size();
    for (int k = 0; k < n; k++) {
        const Ins& o = in[(size_t)k];
        if (o.op != "MAKE_FUNCTION" || o.arg == 0) continue;
        int ck = k - 1;
        while (ck >= 0 && isTriv(in[(size_t)ck])) ck--;
        if (ck < 0 || !(in[(size_t)ck].op == "LOAD_CONST" && in[(size_t)ck].constval.isCode())) continue;
        std::shared_ptr<PyCode> tgt = in[(size_t)ck].constval.code;
        int flags = (int)o.arg;
        int want = ((flags & 1) ? 1 : 0) + ((flags & 2) ? 1 : 0) + ((flags & 4) ? 1 : 0) + ((flags & 8) ? 1 : 0);
        int st = stmtStart(in, sk, ck);
        if (st >= ck) continue;
        StackSim r = StackSim::bare(in, sk, al, false, 0);
        try {
            r.run(st, ck);
        } catch (RenderBudgetExceeded&) {
            continue;
        }
        if (!r.out.empty() || r.pendingActive || (int)r.st.size() != want) continue;
        std::vector<std::string> segs;
        bool bad = false;
        for (auto& v : r.st) {
            std::string t = rvText(v, al);
            if (t.find("??") != std::string::npos || t == kNullText) bad = true;
            segs.push_back(strStrip(t));
        }
        if (bad) continue;
        size_t z = 0;
        if (flags & 1) {
            std::vector<std::string> defs;
            splitTop(segs[z++], defs);
            if (!defs.empty()) gPos[tgt.get()] = defs;
        }
        if (flags & 2) {
            const std::string& kwt = segs[z++];
            if (kwt.size() >= 2 && kwt.front() == '{' && kwt.back() == '}') {
                std::map<std::string, std::string> kw;
                std::vector<std::string> parts;
                splitTop("(" + kwt.substr(1, kwt.size() - 2) + ")", parts);
                for (auto& it : parts) {
                    size_t c = it.find(':');
                    if (c == std::string::npos) continue;
                    std::string key = strStrip(it.substr(0, c));
                    if (key.size() >= 2 && (key.front() == '\'' || key.front() == '"')) key = key.substr(1, key.size() - 2);
                    kw[key] = strStrip(it.substr(c + 1));
                }
                if (!kw.empty()) gKw[tgt.get()] = kw;
            }
        }
    }
    for (auto& v : p->consts) if (v.isCode()) scanDefs(v.code, al);
}

void indexDefaults(const std::shared_ptr<PyCode>& root, const AliasState& al) {
    scanDefs(root, al);
}

static bool isAsciiText(const std::string& s) {
    for (unsigned char c : s) if (c > 0x7F) return false;
    return true;
}
static std::string renderFunctionInner(const std::shared_ptr<PyCode>& code, const std::string& fname,
                                       std::vector<std::string> args, const AliasState& al) {
    std::string sig;
    for (size_t k = 0; k < args.size(); k++) {
        if (k) sig += ", ";
        sig += args[k];
    }
    std::vector<std::string> lines;
    const char* kw = (code->flags & 0x200) ? "async def " : ((code->flags & 0x80) ? "async def " : "def ");
    lines.push_back(std::string(kw) + fname + "(" + sig + "):");
    std::vector<Ins> in = decodeInsns(code, code->minor);
    for (auto& o : in) {
        if (o.op == "STORE_GLOBAL" && o.nameval == "PROXY") {
            lines.push_back("    global PROXY");
            break;
        }
    }
    if (in.empty()) {
        lines.push_back("    pass");
        return joinLinesOf(lines, "\n");
    }
    DecoyResult dr = stripDecoys(in, al);
    std::vector<ExcEntry> exctab = parseExcTable(code->exctable);
    BlockGen gen(in, dr.skip, dr.handlers, exctab, code.get(), al);
    gen.funcScope = true;
    std::vector<std::string> body;
    int start = in[0].op == "RESUME" ? 1 : 0;
    gen.block(start, (int)in.size(), body, 1);
    std::vector<std::string> kept;
    for (auto& ln : body) if (!strStrip(ln).empty()) kept.push_back(ln);
    while (!kept.empty() && strStrip(kept.back()) == "return" && kept.size() >= 2) {
        const std::string& cur = kept.back();
        const std::string& prev = kept[kept.size() - 2];
        std::string pr = prev;
        while (!pr.empty() && (pr.back() == ' ' || pr.back() == '\n' || pr.back() == '\r' || pr.back() == '\t')) pr.pop_back();
        size_t pl = pr.find_first_not_of(" \t");
        size_t cl = cur.find_first_not_of(" \t");
        if (pl == std::string::npos) pl = pr.size();
        if (cl == std::string::npos) cl = cur.size();
        if (!pr.empty() && pr.back() == ':' && pl < cl) break;
        kept.pop_back();
    }
    if (kept.empty()) kept.push_back("    pass");
    for (auto& l : kept) lines.push_back(l);
    return joinLinesOf(lines, "\n");
}

static void collectArgs(const PyCode& code, std::vector<std::string>& args) {
    const std::vector<std::string>* defs = nullptr;
    auto pit = gPos.find(&code);
    if (pit != gPos.end()) defs = &pit->second;
    const std::map<std::string, std::string>* kws = nullptr;
    auto kit = gKw.find(&code);
    if (kit != gKw.end()) kws = &kit->second;
    int argc = code.coArgc();
    int ndef = defs ? (int)defs->size() : 0;
    if (ndef > argc) ndef = argc;
    for (int k = 0; k < argc && k < (int)code.varnames.size(); k++) {
        std::string a = code.varnames[(size_t)k];
        if (defs && k >= argc - ndef) a += "=" + (*defs)[(size_t)(k - (argc - ndef))];
        args.push_back(a);
    }
    int nko = code.kwonly;
    for (int k = 0; k < nko && argc + k < (int)code.varnames.size(); k++) {
        std::string a = code.varnames[(size_t)(argc + k)];
        if (kws) {
            auto it = kws->find(a);
            if (it != kws->end()) a += "=" + it->second;
        }
        args.push_back(a);
    }
    int vi = argc + nko;
    if (code.coVarargs() && vi < (int)code.varnames.size()) {
        args.push_back("*" + code.varnames[(size_t)vi]);
        vi++;
    } else if (nko > 0) {
        int at = argc < (int)args.size() ? argc : (int)args.size();
        args.insert(args.begin() + at, std::string("*"));
    }
    if (code.coVarkw() && vi < (int)code.varnames.size()) args.push_back("**" + code.varnames[(size_t)vi]);
}

std::string renderFunctionV2(const std::shared_ptr<PyCode>& code, const std::string& name, bool isMethod, const AliasState& al) {
    std::vector<std::string> args;
    collectArgs(*code, args);
    if (isMethod && !args.empty()) {
        gRenNames.selfOrig = args[0];
        gRenNames.active = true;
        args[0] = "self";
    } else {
        gRenNames.selfOrig = "";
        gRenNames.active = false;
    }
    std::string fname = !name.empty() ? name : (isAsciiText(code->name) ? code->name : std::string("func"));
    std::string r;
    try {
        r = renderFunctionInner(code, fname, args, al);
    } catch (...) {
        gRenNames.selfOrig = "";
        gRenNames.active = false;
        throw;
    }
    gRenNames.selfOrig = "";
    gRenNames.active = false;
    return r;
}


std::string renderClassV2(const std::shared_ptr<PyCode>& cls, const std::string& name, const AliasState& al,
                          const std::string& bases) {
    indexDefaults(cls, al);
    std::string cname = !name.empty() ? name : cls->name;
    std::vector<std::string> lines;
    lines.push_back("class " + cname + (bases.empty() ? std::string() : "(" + bases + ")") + ":");
    std::unordered_map<std::string, std::string> decs;
    std::vector<Ins> in = decodeInsns(cls, cls->minor);
    for (size_t k2 = 4; k2 < in.size(); k2++) {
        if (in[k2].op == "STORE_NAME" && in[k2 - 1].op == "CALL" && in[k2 - 1].arg == 0
                && in[k2 - 2].op == "MAKE_FUNCTION" && in[k2 - 3].op == "LOAD_CONST" && in[k2 - 3].constval.isCode()
                && (in[k2 - 4].op == "LOAD_NAME" || in[k2 - 4].op == "LOAD_GLOBAL")) {
            decs[in[k2 - 3].constval.code->name] = in[k2 - 4].nameval;
        }
    }
    std::vector<std::string> body;
    for (auto& k : cls->consts) {
        if (!k.isCode() || k.code->name == "<lambda>" || k.code->name == cname || isCjkText(k.code->name)) continue;
        if (isDecodeHolderDef(k.code)) continue;
        std::string txt = renderFunctionV2(k.code, "", true, al);
        auto d = decs.find(k.code->name);
        if (d != decs.end() && !isCjkText(d->second)) txt += "\n" + k.code->name + " = " + d->second + "(" + k.code->name + ")";
        for (auto& ln : splitLinesOf(txt)) body.push_back(!strStrip(ln).empty() ? "    " + ln : ln);
        body.push_back("");
    }
    if (body.empty()) body.push_back("    pass");
    for (auto& l : body) lines.push_back(l);
    return joinLinesOf(lines, "\n");
}

std::vector<std::string> renderModuleV2(const std::shared_ptr<PyCode>& code, const AliasState& al) {
    indexDefaults(code, al);
    std::vector<Ins> in = decodeInsns(code, code->minor);
    if (in.empty()) return {};
    DecoyResult dr = stripDecoys(in, al);
    std::vector<ExcEntry> exctab = parseExcTable(code->exctable);
    BlockGen gen(in, dr.skip, dr.handlers, exctab, code.get(), al);
    std::vector<std::string> out;
    gen.block(0, (int)in.size(), out, 0);
    return out;
}

}
