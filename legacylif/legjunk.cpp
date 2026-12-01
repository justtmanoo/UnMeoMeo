#include "legjunk.hpp"
#include "../evalmini/lambdadecode.hpp"
#include <set>

namespace unmeo {

static const AliasState* gAlias = nullptr;
static std::set<const LegVal*> gJunkSeen;

void setLegacyAliasState(const AliasState* st) { gAlias = st; }
const AliasState* legacyAliasState() { return gAlias; }

std::string legacyAliasTarget(const std::string& name) {
    if (!gAlias) return legacyAliasTable(name);
    auto it = gAlias->globalValues.find(name);
    if (it != gAlias->globalValues.end() && it->second.tag == 4 && isBuiltinRole(it->second.s)) return it->second.s;
    auto mt = gAlias->materialized.find(name);
    if (mt != gAlias->materialized.end() && isBuiltinRole(mt->second)) return mt->second;
    std::string a = legacyAliasTable(name);
    return a;
}

std::string legacyDynName(const std::string& name) {
    std::string t = legacyAliasTarget(name);
    return t.empty() ? name : t;
}

bool isStrConst100(const LegValPtr& v) {
    return v && v->kind == "call" && !v->parts.empty() && v->parts[0]->kind == "name" && v->parts[0]->valIsStr("str")
            && !v->args.empty() && v->args[0]->kind == "const" && v->args[0]->val.tag == 2 && v->args[0]->val.i == 100;
}

static bool junkRec(const LegValPtr& v, int depth) {
    if (!v) return true;
    if (depth > 3) return false;
    if (gJunkSeen.count(v.get())) return false;
    gJunkSeen.insert(v.get());
    bool out = false;
    if (v->kind == "const" && v->isJunkTag()) { gJunkSeen.erase(v.get()); return true; }
    if (v->kind == "name" && (v->valIsStr("JUNK") || v->valIsStr("<junk>"))) { gJunkSeen.erase(v.get()); return true; }
    if (v->kind == "call" && !v->parts.empty()) {
        LegValPtr f = v->parts[0];
        if (f->kind == "name" && (f->valIsStr("eval") || legacyAliasTarget(f->val.s) == "eval" || f->valIsStr(kJunkExcName))) out = true;
        else if (f->kind == "name" && f->valIsStr("str") && !v->args.empty() && v->args[0]->kind == "const" && v->args[0]->val.tag == 2 && v->args[0]->val.i == 100) out = true;
        else {
            for (auto& a : v->args) {
                if (junkRec(a, depth + 1)) {
                    out = true;
                    break;
                }
            }
        }
    } else if (v->kind == "tuple" && !v->parts.empty()) {
        out = true;
        for (auto& p : v->parts) if (!(p->kind == "name" && looksJunkName(p->val.s))) out = false;
    }
    gJunkSeen.erase(v.get());
    return out;
}

bool isJunkExpr(const LegValPtr& v, int depth) { return junkRec(v, depth); }

bool isJunkExprRef(const LegValPtr& v) { return isJunkExpr(v, 0); }

bool isDummyTuple(const LegValPtr& v) {
    if (!v || v->kind != "tuple" || v->parts.empty()) return false;
    for (auto& p : v->parts) if (!(p->kind == "name" && looksJunkName(p->val.s))) return false;
    return true;
}

Value decodeLambdaLegacy(const std::shared_ptr<PyCode>& c) {
    return decodeLambda(c, 0, const_cast<AliasState*>(gAlias));
}

}
