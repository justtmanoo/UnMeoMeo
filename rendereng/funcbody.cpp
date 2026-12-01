#include "blockgen.hpp"
#include "../marshalcore/pyvalue.hpp"

namespace unmeo {

static bool isAsciiText(const std::string& s) {
    for (unsigned char c : s) if (c > 0x7F) return false;
    return true;
}

static std::vector<std::string> splitLines(const std::string& txt) {
    std::vector<std::string> out;
    size_t p = 0;
    while (p <= txt.size()) {
        size_t c = txt.find('\n', p);
        out.push_back(c == std::string::npos ? txt.substr(p) : txt.substr(p, c - p));
        if (c == std::string::npos) break;
        p = c + 1;
    }
    return out;
}

static std::string joinLines(const std::vector<std::string>& v) {
    std::string s;
    for (size_t k = 0; k < v.size(); k++) {
        if (k) s += "\n";
        s += v[k];
    }
    return s;
}

static std::string renderFunctionInner(const std::shared_ptr<PyCode>& code, const std::string& fname,
                                       std::vector<std::string> args, const AliasState& al) {
    std::string sig;
    for (size_t k = 0; k < args.size(); k++) {
        if (k) sig += ", ";
        sig += args[k];
    }
    std::vector<std::string> lines;
    lines.push_back("def " + fname + "(" + sig + "):");
    std::vector<Ins> in = decodeInsns(code, code->minor);
    for (auto& o : in) {
        if (o.op == "STORE_GLOBAL" && o.nameval == "PROXY") {
            lines.push_back("    global PROXY");
            break;
        }
    }
    if (in.empty()) {
        lines.push_back("    pass");
        return joinLines(lines);
    }
    DecoyResult dr = stripDecoys(in, al);
    std::vector<ExcEntry> exctab = parseExcTable(code->exctable);
    BlockGen gen(in, dr.skip, dr.handlers, exctab, code.get(), al);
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
    return joinLines(lines);
}

static void collectArgs(const PyCode& code, std::vector<std::string>& args) {
    int argc = code.coArgc();
    for (int k = 0; k < argc && k < (int)code.varnames.size(); k++) args.push_back(code.varnames[(size_t)k]);
    int nko = code.kwonly;
    for (int k = 0; k < nko && argc + k < (int)code.varnames.size(); k++) args.push_back(code.varnames[(size_t)(argc + k)]);
    int vi = argc + nko;
    if (code.coVarargs() && vi < (int)code.varnames.size()) {
        args.push_back("*" + code.varnames[(size_t)vi]);
        vi++;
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
    std::string r = renderFunctionInner(code, fname, args, al);
    gRenNames.selfOrig = "";
    gRenNames.active = false;
    return r;
}

std::string renderClassV2(const std::shared_ptr<PyCode>& cls, const std::string& name, const AliasState& al) {
    std::string cname = !name.empty() ? name : cls->name;
    std::vector<std::string> lines;
    lines.push_back("class " + cname + ":");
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
        for (auto& ln : splitLines(txt)) body.push_back(!strStrip(ln).empty() ? "    " + ln : ln);
        body.push_back("");
    }
    if (body.empty()) body.push_back("    pass");
    for (auto& l : body) lines.push_back(l);
    return joinLines(lines);
}

std::vector<std::string> renderModuleV2(const std::shared_ptr<PyCode>& code, const AliasState& al) {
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
