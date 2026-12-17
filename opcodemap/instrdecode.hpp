#pragma once

#include "../marshalcore/pyvalue.hpp"
#include "opcodata.hpp"
#include <string>
#include <vector>

namespace unmeo {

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
    int line;

    Ins();
};

std::vector<Ins> decodeInsns(const std::shared_ptr<PyCode>& co, int minor);
std::vector<Ins> decodeInsnsClean(const std::shared_ptr<PyCode>& co, int minor);
const char* compareStr(int arg);
const char* binopStr(int arg);
bool isJumpOp(const std::string& op);
std::string argreprFor(const Ins& x, const PyCode& co, int minor);

}
