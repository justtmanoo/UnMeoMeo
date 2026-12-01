#pragma once
#include <string>

namespace unmeo {

struct SessionConfig {
    std::string outDirName;
    SessionConfig();
};

void runInteractive(const SessionConfig& cfg);
int runDirect(const std::string& input, const std::string& outDir);

void capMemory();
bool canReadText(const std::string& path);
std::string trimQuotes(const std::string& s);

}
