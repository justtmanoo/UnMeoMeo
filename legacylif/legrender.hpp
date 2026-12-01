#pragma once

#include "legmodel.hpp"
#include "leglifter.hpp"
#include "../modfilter/modfilter.hpp"
#include "../modfilter/modfilterinternal.hpp"
#include "../rendereng/rencommon.hpp"
#include <map>
#include <tuple>

namespace unmeo {

std::string renderFunctionLegacy(const std::shared_ptr<PyCode>& code, int isMethod);
std::string renderClassLegacy(const std::shared_ptr<PyCode>& cls);
std::vector<LegStmtPtr> pairImports(const std::vector<LegOp>& ops);
std::vector<std::pair<int, std::string>> collectModuleStmts(const std::shared_ptr<PyCode>& code);
Value decodeStoreGlobalPub(const std::vector<LegOp>& ins, int storeIdx);
bool isClassBody(const std::shared_ptr<PyCode>& c);
std::vector<LegStmtPtr> liftWindow(Lifter& lf, int a, int b);

}
