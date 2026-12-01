#pragma once

#include "staticexec.hpp"
#include "../marshalcore/pyvalue.hpp"
#include <string>
#include <unordered_map>

namespace unmeo {

struct AliasState {
    std::unordered_map<std::string, std::string> materialized;
    std::unordered_map<std::string, std::string> classAliases;
    std::unordered_map<std::string, Value> globalValues;
    std::vector<std::string> safeBuiltins;
    std::unordered_map<std::string, std::shared_ptr<PyCode>> globalCodes;
    std::unordered_map<std::string, std::string> primRoles;
    std::shared_ptr<DictVal> sharedGlobals;

    AliasState();
    bool isSafeBuiltin(const std::string& n) const;
};

void materializeAliases(const std::shared_ptr<PyCode>& module, AliasState& st);
void scanClassAliases(const std::shared_ptr<PyCode>& module, AliasState& st);
void resolveModuleEnv(const std::shared_ptr<PyCode>& module, AliasState& st);

bool isCjkName(const std::string& s);
bool isAsciiName(const std::string& s);
bool looksJunkName(const std::string& s);
bool isDecodeHolderDef(const std::shared_ptr<PyCode>& c);
bool hasKyConst(const PyCode& co);
bool hasHugeConst(const PyCode& co);

}
