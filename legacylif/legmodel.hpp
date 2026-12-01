#pragma once

#include "../marshalcore/pyvalue.hpp"
#include "../opcodemap/instrdecode.hpp"
#include "../opcodemap/exctable.hpp"
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace unmeo {

struct PyCode;
struct Ins;

struct LegOp {
    int offset;
    std::string opname;
    int arg;
    bool hasArg;
    std::string argrepr;
    Value argval;
    std::string name;
    std::string attr;
    int line;
};

struct LegFn {
    std::shared_ptr<PyCode> code;
    std::string name;
    int argcount;
    std::vector<std::string> varnames;
    std::vector<std::string> args;
    bool isMethod;
    std::vector<LegOp> ops;
    std::vector<ExcEntry> exctab;
    std::map<int, int> offsetIndex;
    std::map<int, int> exStart;

    explicit LegFn(const std::shared_ptr<PyCode>& c);
    int idx(long long off) const;
    bool hasIdx(long long off) const;
    const LegOp* op(long long i) const;
};

struct LegVal;
using LegValPtr = std::shared_ptr<LegVal>;

struct LegVal {
    std::string kind;
    Value val;
    std::vector<LegValPtr> parts;
    std::string op;
    std::vector<LegValPtr> args;
    std::vector<std::pair<std::string, LegValPtr>> kws;
    long long nextI;
    bool inplace;

    explicit LegVal(std::string k);
    std::string src() const;
    bool valIsNone() const;
    bool valIsStr(const std::string& s) const;
    bool isJunkTag() const;
};

LegValPtr mkVal(const std::string& kind);
LegValPtr mkVal(const std::string& kind, const Value& v);
LegValPtr mkVal(const std::string& kind, const std::string& op, std::vector<LegValPtr> parts);
LegValPtr mkVal(const std::string& kind, Value v, std::vector<LegValPtr> parts);
LegValPtr mkName(const std::string& n);
LegValPtr mkConst(const Value& v);

struct LegStmt;
using LegStmtPtr = std::shared_ptr<LegStmt>;

struct LegHandler {
    LegValPtr type;
    std::string name;
    std::vector<LegStmtPtr> body;
};

struct LegStmt {
    std::string kind;
    std::vector<LegValPtr> targets;
    LegValPtr value;
    std::vector<LegStmtPtr> body;
    std::vector<LegStmtPtr> orelse;
    LegValPtr test;
    LegValPtr iter;
    std::vector<std::string> names;
    std::string module;
    std::string op;
    std::vector<LegHandler> handlers;
    std::string text;

    explicit LegStmt(std::string k);
    std::string src(int ind) const;
};

LegStmtPtr mkStmt(const std::string& k);
LegStmtPtr mkExprStmt(LegValPtr v);
LegStmtPtr mkAssign(std::vector<LegValPtr> targets, LegValPtr value);
LegStmtPtr mkReturn(LegValPtr v);

std::vector<std::string> renderBlock(const std::vector<LegStmtPtr>& stmts, int ind);
std::string pyrepr(const Value& v);
std::string legOpArgName(const LegOp& o);
Value jianBytesToInt(const std::vector<unsigned char>& b);
extern const char* const kJunkExcName;
bool isRuntimeDrop(const std::string& n);
bool isBuiltinRole(const std::string& n);
std::string legacyAliasTable(const std::string& n);

}
