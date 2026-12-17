#pragma once
#include <functional>

#include "renvalue.hpp"

namespace unmeo {

struct BlockGen;

struct RenderBudgetExceeded {};

struct StackSim {
    BlockGen* gen;
    const std::vector<Ins>* ins;
    std::vector<char>* skip;
    std::vector<std::string> out;
    int ind;
    bool comp;
    int xd;
    std::vector<RVal> st;
    RVal last;
    bool hasLast;
    bool pendingActive;
    int pendingCount;
    std::string pendingExpr;
    std::vector<std::string> pendingTargets;
    int pendingStar = -1;
    bool retSeen;
    std::string kwNames;
    std::unordered_map<long long, int> tg;
    const AliasState* al;
    int ci;
    std::vector<char> ownSkip;

    StackSim(BlockGen* g, const std::vector<Ins>& in, std::vector<char>& sk,
             const AliasState& a, int indent = 0, bool comprehension = true, int depth = 0);
    static StackSim bare(const std::vector<Ins>& in, std::vector<char>& sk,
                         const AliasState& a, bool comprehension, int depth);

    void emit(const std::string& s);
    RVal pop();
    void push(const RVal& v);
    int run(int i, int end);
    int unpackTargets(int i, int count, std::string& out);
    int handleLoad(int i, int end);
    int handleStore(int i, int end);
    int handleCall(int i, int end);
    int handleComp(int i, int end);
    int handleJump(int i, int end);
    std::string rn(const std::string& nm) const;
};

int backExprStart(const std::vector<Ins>& in, std::vector<char>& skip, int ui, int maxback);
int fwdStmtEnd(const std::vector<Ins>& in, const std::vector<char>& sk, int from, int end,
               const std::function<int(long long)>& T);
std::string backExpr(const std::vector<Ins>& in, std::vector<char>& skip, int ui,
                     const AliasState& al, int maxback = 400);
int condStart(const std::vector<Ins>& in, const std::vector<char>& skip, int ui);
bool withDispatchAhead(const std::vector<Ins>& in, const std::vector<char>& skip, int i, int end);

struct GenClause {
    std::vector<std::string> vars;
    std::string iter;
    bool hasIter;
};

bool renderGenexpr(const std::shared_ptr<PyCode>& co, const AliasState& al,
                   std::string& expr, std::vector<GenClause>& clauses);

}
