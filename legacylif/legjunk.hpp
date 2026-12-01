#pragma once

#include "legmodel.hpp"
#include "../evalmini/aliasfold.hpp"

namespace unmeo {

void setLegacyAliasState(const AliasState* st);
const AliasState* legacyAliasState();
std::string legacyAliasTarget(const std::string& name);
std::string legacyDynName(const std::string& name);
bool isJunkExpr(const LegValPtr& v, int depth = 0);
bool isDummyTuple(const LegValPtr& v);
bool isJunkExprRef(const LegValPtr& v);
bool isStrConst100(const LegValPtr& v);
Value decodeLambdaLegacy(const std::shared_ptr<PyCode>& c);

}
