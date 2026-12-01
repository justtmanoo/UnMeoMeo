#include "opcodata.hpp"

namespace unmeo {

const OpVer* opverFor(int minor) {
    for (int i = 0; i < kNumOpVers; i++) {
        if (kOpVers[i].minor == minor) return &kOpVers[i];
    }
    return nullptr;
}

int cacheEntries(const OpVer& v, const char* opname) {
    for (int i = 0; i < v.cacheCount; i++) {
        const OpCache& c = v.caches[i];
        int j = 0;
        while (c.name[j] && opname[j] && c.name[j] == opname[j]) j++;
        if (!c.name[j] && !opname[j]) return c.count;
    }
    return 0;
}

}
