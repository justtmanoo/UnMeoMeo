#pragma once

#include "pyparse.hpp"
#include <set>
#include <string>
#include <vector>

namespace unmeo {

std::string trimCopy(const std::string& s);
int indentWidth(const std::string& s);
bool hasCjkText(const std::string& s);
std::string joinLines(const std::vector<std::string>& v, const std::string& sep);
std::vector<std::string> splitWords(const std::string& txt);
bool regexGroup1Search(const std::string& pat, const std::string& txt, std::string& g1);

struct ScopeAnalysis {
    std::set<std::string> defs;
    std::set<std::string> loads;
    std::set<std::string> fnloads;
};

ScopeAnalysis analyzeTopNode(const NodePtr& node);
void selfReadNames(const std::string& txt, std::set<std::string>& tnames);
bool isScopeType(const NodePtr& n);
std::set<std::string> builtinsNames();

}
