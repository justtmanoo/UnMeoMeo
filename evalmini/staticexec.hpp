#pragma once

#include "../marshalcore/pyvalue.hpp"
#include "../opcodemap/instrdecode.hpp"
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>

namespace unmeo {

struct AliasState;

struct EvalEnv {
    std::shared_ptr<std::unordered_map<std::string, Value>> globalRef;
    std::unordered_map<std::string, Value>* local;
    AliasState* aliases;
    int depth;

    EvalEnv();
    std::unordered_map<std::string, Value>& global();
};

struct EvalResult {
    Value val;
    bool ok;

    EvalResult();
};

EvalResult evalStatic(const std::shared_ptr<PyCode>& co, const std::vector<Value>& args, EvalEnv& env);

}
