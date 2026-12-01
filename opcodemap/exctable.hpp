#pragma once

#include <vector>

namespace unmeo {

struct ExcEntry {
    int start;
    int end;
    int target;
    int depth;
    bool lasti;
};

std::vector<ExcEntry> parseExcTable(const std::vector<unsigned char>& table);

}
