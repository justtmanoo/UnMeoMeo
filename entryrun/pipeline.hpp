#pragma once
#include <memory>
#include "../marshalcore/pyvalue.hpp"
#include <string>

namespace unmeo {

std::string manoOutputName(const std::string& srcPath);
std::string decompileInner(const std::shared_ptr<PyCode>& code, const std::string& outDir, const std::string& srcPath, std::string* note);

}
