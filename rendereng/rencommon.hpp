#pragma once

#include "../marshalcore/pyvalue.hpp"
#include "../opcodemap/instrdecode.hpp"
#include "../evalmini/aliasfold.hpp"
#include "../evalmini/strops.hpp"
#include <string>
#include <vector>
#include <unordered_map>

namespace unmeo {

extern const char* const kNullText;

bool startsWith(const std::string& s, const char* pre);
bool startsWithStr(const std::string& s, const std::string& pre);
bool isCjkText(const std::string& s);
std::string renName(const std::string& nm, const AliasState& al);
bool isSkipOp(const std::string& op);
bool isCodeConst(const Ins& x);
int offsetIndex(const std::unordered_map<long long, int>& tg, long long off);

struct HandlerInfo {
    std::string exc;
    std::string bind;
    int body;
    long long nxt;
    bool finally;
};

struct DecoyResult {
    std::vector<char> skip;
    std::unordered_map<int, HandlerInfo> handlers;
};

DecoyResult stripDecoys(const std::vector<Ins>& ins, const AliasState& al);

}

namespace unmeo {

std::string joinNames(const std::vector<std::string>& v);
std::string replaceAll(std::string s, const std::string& a, const std::string& b);
std::vector<std::string> parseTupleRepr(const std::string& txt);

}
