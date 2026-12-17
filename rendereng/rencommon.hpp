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
int offsetIndex(const std::unordered_map<long long, int>& tg, long long off);

std::string padIndent(int ind);
bool opInList(const std::string& op, const char* const* lst, int cnt);
void splitCommaTrim(const std::string& ar, std::vector<std::string>& out);
std::vector<std::string> splitLinesOf(const std::string& txt);
std::string joinNames(const std::vector<std::string>& v);
std::string joinLinesOf(const std::vector<std::string>& v, const std::string& sep);
bool isJunkNameText(const std::string& s);
Value lambdaValueOf(const std::shared_ptr<PyCode>& c, const AliasState& al);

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

std::vector<std::string> parseTupleRepr(const std::string& txt);

}
