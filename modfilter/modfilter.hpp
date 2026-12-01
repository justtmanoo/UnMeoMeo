#pragma once

#include "../marshalcore/pyvalue.hpp"
#include <string>
#include <vector>

namespace unmeo {

std::vector<std::string> filterModuleLines(const std::vector<std::string>& lines, const std::shared_ptr<PyCode>& module);

std::string wordClass();
bool regexSearch(const std::string& pat, const std::string& txt);
bool regexMatch(const std::string& pat, const std::string& txt);
bool regexFull(const std::string& pat, const std::string& txt);
std::string regexGroup1(const std::string& pat, const std::string& txt);
std::vector<std::string> regexGroups(const std::string& pat, const std::string& txt);

}
