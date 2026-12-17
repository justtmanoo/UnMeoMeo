#pragma once

#include "../marshalcore/pyvalue.hpp"
#include <string>
#include <vector>

namespace unmeo {

std::string strStrip(const std::string& s);
long long utfDecodeAt(const std::string& s, size_t bytePos);
std::string utfEncode(unsigned int cp);
Value sliceValue(const Value& seqv, const Value& a, const Value& b, const Value& c);
Value subscriptValue(const Value& obj, const Value& idx);

}
