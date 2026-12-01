#pragma once

#include "../marshalcore/pyvalue.hpp"
#include <set>
#include <string>
#include <vector>

namespace unmeo {

extern const char* const kTracebackSequences;

struct OpcodeSequence {
    std::string name;
    std::vector<std::string> ops;
};

std::vector<OpcodeSequence> loadTracebackSequences();
bool isSkippedSeqOp(const std::string& op);
std::vector<std::string> codeOpcodeSequence(const std::shared_ptr<PyCode>& c);
double bestSequenceMatch(const std::vector<std::string>& s, const std::vector<OpcodeSequence>& std);
std::set<std::string> findMachinerySeeds(const std::shared_ptr<PyCode>& module);

}
