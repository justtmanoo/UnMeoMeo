#pragma once

#include "pyvalue.hpp"
#include <memory>
#include <string>

namespace unmeo {

std::shared_ptr<PyCode> compileSourceFile(const std::string& path, int* minorOut);

}
