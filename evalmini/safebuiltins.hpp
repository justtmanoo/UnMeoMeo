#pragma once

#include "../marshalcore/pyvalue.hpp"
#include <string>
#include <vector>

namespace unmeo {

bool callSafeBuiltin(const std::string& fn, const std::vector<Value>& argv, Value& out);
bool callStrMethod(const std::string& meth, const std::vector<Value>& argv, Value& out);
bool isUnsafeName(const std::string& nm);
long long pyMod(long long a, long long b);

}
