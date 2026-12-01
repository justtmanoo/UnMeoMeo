#pragma once

#include "pylexer.hpp"
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace unmeo {

enum NodeKind {
    NModule = 0,
    NFunctionDef,
    NAsyncFunctionDef,
    NClassDef,
    NLambda,
    NAssign,
    NAugAssign,
    NAnnAssign,
    NIf,
    NFor,
    NAsyncFor,
    NWhile,
    NTry,
    NTryStar,
    NWith,
    NImport,
    NImportFrom,
    NExpr,
    NReturn,
    NPass,
    NBreak,
    NContinue,
    NRaise,
    NGlobal,
    NNonlocal,
    NDelete,
    NAssert,
    NYield,
    NYieldFrom,
    NAwait,
    NCall,
    NName,
    NAttribute,
    NSubscript,
    NBinOp,
    NUnaryOp,
    NBoolOp,
    NCompare,
    NIfExp,
    NTuple,
    NList,
    NSet,
    NDict,
    NStarred,
    NSlice,
    NComprehension,
    NListComp,
    NSetComp,
    NDictComp,
    NGeneratorExp,
    NJoinedStr,
    NFormattedValue,
    NConstant,
    NArguments,
    NArg,
    NKeyword,
    NAlias,
    NExceptHandler,
    NMatch,
    NUnknown
};

struct Node;
using NodePtr = std::shared_ptr<Node>;

struct Node {
    NodeKind kind;
    std::string name;
    std::string text;
    bool isStore;
    std::vector<NodePtr> body;
    std::vector<NodePtr> orelse;
    std::vector<NodePtr> finalbody;
    std::vector<NodePtr> handlers;
    std::vector<NodePtr> args;
    std::vector<NodePtr> values;
    NodePtr target;
    std::vector<NodePtr> targets;
    NodePtr value;
    NodePtr test;
    NodePtr iter;
    NodePtr left;
    NodePtr right;
    NodePtr operand;
    NodePtr func;
    NodePtr slice;
    NodePtr comprehension;
    NodePtr mod;
    NodePtr ctx;
    NodePtr elt;
    NodePtr key;
    NodePtr lower;
    NodePtr upper;
    NodePtr step;
    NodePtr exc;
    NodePtr type;
    NodePtr subject;
    NodePtr contextExpr;
    NodePtr optionalVars;
    NodePtr returns;
    NodePtr annotation;
    NodePtr defaultValue;
    std::string attr;
    std::vector<NodePtr> items;
    std::vector<NodePtr> ifs;
    std::vector<NodePtr> ops;
    std::vector<NodePtr> comparators;
    std::vector<NodePtr> generators;
    std::string op;
    std::string module;
    std::vector<NodePtr> names;
    std::vector<NodePtr> elts;
    std::vector<NodePtr> keys;
    std::string asname;
    int level;
    std::string matchKind;
    size_t s0;
    size_t s1;

    explicit Node(NodeKind k);
};

struct ParseResult {
    NodePtr root;
    bool ok;
    std::string error;
};

ParseResult parsePythonModule(const std::string& src);

void collectChildNodes(const NodePtr& n, std::vector<NodePtr>& out);
void walkNodes(const NodePtr& n, std::vector<NodePtr>& out);
std::string nodeSourceText(const NodePtr& n);
std::string nodeDumpText(const NodePtr& n);

}
