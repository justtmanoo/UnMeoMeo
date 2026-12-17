#include "legrender.hpp"
#include "leglifter.hpp"
#include "legjunk.hpp"
#include "../evalmini/aliasfold.hpp"
#include "../rendereng/blockgen.hpp"

namespace unmeo {

std::string renderFunctionAny(const std::shared_ptr<PyCode>& code, int isMethod) {
    bool meth = isMethod == 1 || (isMethod < 0 && code->argcount > 0 && !code->varnames.empty() && code->varnames[0] == "self");
    const AliasState* al = legacyAliasState();
    if (al) {
        std::string txt = renderFunctionV2(code, std::string(), meth, *al);
        if (!txt.empty() && txt.find("??") == std::string::npos && txt.find("NULL(") == std::string::npos) return txt;
    }
    return renderFunctionLegacy(code, isMethod);
}

std::string renderClassAny(const std::shared_ptr<PyCode>& cls, const std::string& bases) {
    const AliasState* al = legacyAliasState();
    if (al) {
        std::string txt = renderClassV2(cls, cls->name, *al, bases);
        if (!txt.empty() && txt.find("??") == std::string::npos && txt.find("NULL(") == std::string::npos) return txt;
    }
    return renderClassLegacy(cls);
}

std::string legacyModuleText(const std::shared_ptr<PyCode>& code) {
    std::vector<std::string> parts = {"# UnMeoMeo / Deobfuscate Pymeomeo Tool", "# Author @justtmanoo", ""};
    LegFn fnMod(code);
    std::vector<LegOp>& ins = fnMod.ops;
    for (auto& s : pairImports(ins)) parts.push_back(s->src(0));
    parts.push_back("");
    std::vector<std::tuple<int, std::string, std::string>> items;
    for (auto& t : collectModuleStmts(code)) items.push_back({t.first, "stmt", t.second});
    std::map<const PyCode*, int> defOps;
    std::map<const PyCode*, std::string> classBases;
    std::shared_ptr<PyCode> pend;
    bool sawNameConst = false;
    std::string pendBases;
    for (size_t j = 0; j < ins.size(); j++) {
        const LegOp& o = ins[j];
        if (o.opname == "LOAD_CONST" && o.argval.isCode()) {
            pend = o.argval.code;
            sawNameConst = false;
            pendBases.clear();
        } else if (pend && !sawNameConst && o.opname == "LOAD_CONST" && o.argval.isStr()) {
            sawNameConst = true;
        } else if (pend && sawNameConst && (o.opname == "LOAD_NAME" || o.opname == "LOAD_GLOBAL")) {
            std::string bn = o.argval.isStr() ? o.argval.s : std::string();
            if (!bn.empty() && bn != "object" && bn != "__name__") {
                if (!pendBases.empty()) pendBases += ", ";
                pendBases += bn;
            }
        } else if ((o.opname == "STORE_NAME" || o.opname == "STORE_GLOBAL") && pend) {
            if (!defOps.count(pend.get())) defOps[pend.get()] = (int)j;
            if (!pendBases.empty()) classBases[pend.get()] = pendBases;
            pend.reset();
            sawNameConst = false;
            pendBases.clear();
        }
    }
    for (auto& k : code->consts) {
        if (!k.isCode()) continue;
        if (isRuntimeDrop(k.code->name) || startsWithStr(k.code->name, "<")) continue;
        if (looksJunkName(k.code->name)) continue;
        if (isDecodeHolderDef(k.code)) continue;
        items.push_back({defOps.count(k.code.get()) ? defOps[k.code.get()] : 1000000000, "def", k.code->name});
    }
    std::vector<std::string> emittedTexts;
    for (auto& it : items) if (std::get<1>(it) == "stmt") emittedTexts.push_back(std::get<2>(it));
    for (size_t i = 0; i < ins.size(); i++) {
        const LegOp& o = ins[i];
        if (o.opname != "STORE_NAME" && o.opname != "STORE_GLOBAL") continue;
        const std::string& name = o.argval.s;
        if (isRuntimeDrop(name) || startsWith(name, "__") || looksJunkName(name)) continue;
        bool covered = false;
        for (auto& t : emittedTexts) if (startsWithStr(t, name + " =") || startsWithStr(t, name + "=")) covered = true;
        if (covered) continue;
        Value v = decodeStoreGlobalPub(ins, (int)i);
        if (v.tag == 13) continue;
        if (v.tag == 0 && name != "PROXY") continue;
        items.push_back({(int)i, "stmt", name + " = " + pyrepr(v)});
    }
    std::stable_sort(items.begin(), items.end(), [](const std::tuple<int, std::string, std::string>& a, const std::tuple<int, std::string, std::string>& b) {
        return std::get<0>(a) < std::get<0>(b);
    });
    for (auto& it : items) {
        if (std::get<1>(it) == "def") {
            for (auto& k : code->consts) {
                if (!k.isCode() || k.code->name != std::get<2>(it)) continue;
                if (isDecodeHolderDef(k.code) || isRuntimeDrop(k.code->name) || looksJunkName(k.code->name) || startsWithStr(k.code->name, "<")) continue;
                std::string cb = classBases.count(k.code.get()) ? classBases[k.code.get()] : std::string();
                if (isClassBody(k.code)) parts.push_back(renderClassAny(k.code, cb));
                else parts.push_back(renderFunctionAny(k.code, -1));
                break;
            }
        } else parts.push_back(std::get<2>(it));
        parts.push_back("");
    }
    std::string s;
    for (size_t q = 0; q < parts.size(); q++) {
        if (q) s += "\n";
        s += parts[q];
    }
    return s;
}

}
