#pragma once

#include "staticexec.hpp"

namespace unmeo {

Value decodeLambda(const std::shared_ptr<PyCode>& c, int depth, AliasState* al);
std::string valueDecimal(const Value& v);
bool isJunkValue(const Value& v);
Value makeJunk();
std::string bytesToDecimal(const std::vector<unsigned char>& b, size_t off);
bool decimalGreaterThan(const std::string& a, const std::string& b);
std::string decimalSub(const std::string& a, const std::string& b);

}
