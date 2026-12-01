#pragma once

#include "legrender.hpp"

namespace unmeo {

std::string legacyModuleText(const std::shared_ptr<PyCode>& code);
std::string renderFunctionAny(const std::shared_ptr<PyCode>& code, int isMethod);

}
