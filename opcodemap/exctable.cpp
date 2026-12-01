#include "exctable.hpp"

namespace unmeo {

static int readVarint(const std::vector<unsigned char>& t, size_t& p) {
    int v = 0;
    while (p < t.size()) {
        unsigned char b = t[p++];
        v = (v << 6) | (int)(b & 0x3F);
        if (!(b & 0x40)) break;
    }
    return v;
}

std::vector<ExcEntry> parseExcTable(const std::vector<unsigned char>& t) {
    std::vector<ExcEntry> out;
    size_t p = 0;
    while (p < t.size()) {
        int start = readVarint(t, p) * 2;
        int length = readVarint(t, p) * 2;
        int target = readVarint(t, p) * 2;
        int dl = readVarint(t, p);
        ExcEntry e;
        e.start = start;
        e.end = start + length;
        e.target = target;
        e.depth = dl >> 1;
        e.lasti = (dl & 1) != 0;
        out.push_back(e);
    }
    return out;
}

}
