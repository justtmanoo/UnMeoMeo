#pragma once

#include "rencommon.hpp"
#include <set>
#include <memory>

namespace unmeo {

struct RVal {
    std::string kind;
    std::string text;
    std::vector<std::string> items;
    std::vector<std::string> extra;

    bool isPlain() const { return kind.empty(); }
    bool isKind(const char* k) const { return kind == k; }
    static RVal plain(const std::string& s);
    static RVal of(const char* k, const std::string& t);
};

struct LoopRange {
    long long head;
    long long end;
};

bool isNullText(const RVal& v);
bool rvIsCall(const RVal& v);
RVal rvUnwrap(const RVal& v, const AliasState& al);
std::string rvText(const RVal& v, const AliasState& al);
std::string rvTupleRepr(const RVal& v);
std::string rvLit(const Value& v);
std::string pyReprStr(const std::string& s);
std::string pyReprBytes(const std::vector<unsigned char>& raw);
std::string pyReprTuple(const std::vector<Value>& items);
bool nameIsJunkTarget(const std::string& nm);

}
