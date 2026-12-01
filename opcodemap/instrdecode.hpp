#pragma once

#include "../marshalcore/pyvalue.hpp"
#include "opcodata.hpp"
#include <string>
#include <vector>

namespace unmeo {

struct ExcEnt {
    int start;
    int end;
    int target;
    int depth;
    bool lasti;
};

struct Ins {
    int off;
    std::string op;
    int arg;
    long long argint;
    std::string nameval;
    std::string argrepr;
    Value constval;
    long long target;
    bool hasTarget;
    bool isJumpTarget;
    int line;
    bool skip;
    int handlerIdx;
    int tryHead;

    Ins();
};

std::vector<Ins> decodeInsns(const std::shared_ptr<PyCode>& co, int minor);
std::vector<Ins> decodeInsnsClean(const std::shared_ptr<PyCode>& co, int minor);
std::vector<ExcEnt> parseExctab(const std::shared_ptr<PyCode>& co);
int scoreBytes(const std::vector<unsigned char>& code, const OpVer& v);
std::pair<int, int> detectVersion(const std::vector<unsigned char>& code);
const char* compareStr(int arg);
const char* binopStr(int arg);
bool isFillerOp(const std::string& op);
bool isJumpOp(const std::string& op);
std::string argreprFor(const Ins& x, const PyCode& co, int minor);
std::string intArgReprPub(long long v);

}
