#pragma once

#include "stacksim.hpp"
#include "../opcodemap/exctable.hpp"
#include <set>
#include <map>
#include <algorithm>
#include <tuple>

namespace unmeo {

struct TryHead {
    int end;
    int handler;
    bool finally;
};

struct BlockGen {
    const std::vector<Ins>* ins;
    std::vector<char>* skip;
    std::unordered_map<int, HandlerInfo>* handlers;
    std::vector<ExcEntry> exctab;
    const PyCode* co;
    std::unordered_map<long long, int> tg;
    std::unordered_map<long long, long long> canon;
    std::vector<LoopRange> loops;
    std::set<long long> emittedTries;
    std::unordered_map<long long, TryHead> tryHeads;
    std::unordered_map<int, long long> h2try;
    std::unordered_map<long long, std::tuple<long long, int, int>> finTries;
    std::vector<RVal> neCarry;
    bool hasCarry;
    bool funcScope = false;
    const AliasState* al;

    BlockGen(const std::vector<Ins>& in, std::vector<char>& sk,
             std::unordered_map<int, HandlerInfo>& hd, std::vector<ExcEntry> ex,
             const PyCode* c, const AliasState& a);

    int T(long long off) const;
    long long ct(long long off) const;
    void block(int i, int end, std::vector<std::string>& out, int ind);
    bool ternaryStmt(int i, int te, int end, int& s3, int& e3);
    bool elseRegionExits(int te, int e2);
    std::string tryMergeChain(int i, int te);
    int mergePj2(int i, int te);
    int jumpOnlyRun(int k, int end) const;
    bool lambdaHeadsJump(int j, int end);
    bool isLoopExit(long long off) const;
    void renderExcept(int i, int end, std::vector<std::string>& out, int ind, int& next);
    bool renderTryHead(int i, int end, std::vector<std::string>& out, int ind, int& next);
    bool renderDefSplice(int i, int end, std::vector<std::string>& out, int ind, int& next);
    bool renderWhileTrue(int i, int end, std::vector<std::string>& out, int ind, int& next);
    bool renderIfWhile(int i, int end, std::vector<std::string>& out, int ind, int& next);
    bool renderFor(int i, int end, std::vector<std::string>& out, int ind, int& next);
    int linearSegment(int i, int end, std::vector<std::string>& out, int ind);
    int withStatement(int i, int j, int end, std::vector<std::string>& out, int ind);
};

std::vector<std::string> indentLines(const std::vector<std::string>& lines, int ind);
std::vector<std::string> elifFold(const std::vector<std::string>& sub, int ind);

struct RenderNames {
    std::string selfOrig;
    bool active;
};
extern RenderNames gRenNames;

std::string renderFunctionV2(const std::shared_ptr<PyCode>& code, const std::string& name, bool isMethod, const AliasState& al);
std::string renderClassV2(const std::shared_ptr<PyCode>& cls, const std::string& name, const AliasState& al,
                          const std::string& bases);
void indexDefaults(const std::shared_ptr<PyCode>& root, const AliasState& al);
std::vector<std::string> renderModuleV2(const std::shared_ptr<PyCode>& code, const AliasState& al);

}
