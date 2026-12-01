#pragma once

#include "legmodel.hpp"

namespace unmeo {

struct Lifter {
    LegFn* fn;
    std::vector<LegOp>* ops;
    int n;
    std::vector<LegValPtr> stack;
    std::vector<LegStmtPtr> stmts;
    std::vector<char> visited;
    std::vector<std::pair<std::string, LegValPtr>> pendingKws;
    std::vector<char> loopHeaders;
    bool inLoop;
    int loopEnd;
    int whileDepth;
    int liftDepth;
    int unpackN;
    int unpackLeft;
    LegValPtr unpackVal;
    std::vector<LegValPtr> unpackTargets;
    std::vector<std::pair<std::string, LegValPtr>> kwDict;

    explicit Lifter(LegFn* f);

    void detectLoops();
    int findIdx(long long off) const;
    LegValPtr pop();
    void push(LegValPtr v);
    LegValPtr decodeOpConst(const LegOp& o);
    std::vector<LegStmtPtr> lift(int startI, int stopI, bool inLoop = false, bool keepStack = false);
    long long step(int i, int stopI, bool inLoop);
    long long stepTail(int i, int stopI, bool inLoop);
    LegValPtr renderGenexpr(const std::shared_ptr<PyCode>& code, LegValPtr iterV);
    long long emitFor(int i, const LegOp& o, const LegOp& nxt, int endI, int jb, bool inLoop, LegValPtr it, LegValPtr joinV);
    int zdBody(int off);
    long long handleJump(const LegOp& o, int i, int stopI, bool inLoop);
    bool isJunkPj(int idx);
    long long emitBoolIf(LegValPtr test, int bodyStart, int bodyEnd);
    long long tryChainCmp(const LegOp& o, int i, int ti, LegValPtr test);
    bool isJunkIf(LegValPtr test);
    bool isArgsGate(LegValPtr test);
    bool isTrueTest(LegValPtr test);
    int followZd(int off);
    long long emitWhileTrue(const LegOp& o, int i, int ti);
    LegValPtr tryIfexp(const LegOp& o, int i, int ti, LegValPtr test);
    long long emitIf(const LegOp& o, int i, int ti, LegValPtr test, bool negate, int stopI);
};

std::vector<LegStmtPtr> cleanStmts(std::vector<LegStmtPtr> stmts);
std::vector<LegStmtPtr> extractBody(const std::shared_ptr<PyCode>& code);
bool valEqPython(const Value& a, const Value& b, bool& ok);
bool valLtPython(const Value& a, const Value& b, bool& ok);
Value valArithPython(const std::string& op, const Value& a, const Value& b, bool& ok);
bool legStrConst100(const LegValPtr& v);

}
