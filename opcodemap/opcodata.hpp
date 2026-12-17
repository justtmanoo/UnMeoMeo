#pragma once

namespace unmeo {

struct OpCache {
    const char* name;
    int count;
};

struct OpVer {
    int minor;
    const char* packed;
    const OpCache* caches;
    int cacheCount;
};

extern const OpVer kOpVers[];
extern const int kNumOpVers;

const OpVer* opverFor(int minor);
int cacheEntries(const OpVer& v, const char* opname);
const char* opName(const OpVer& v, int op);

}
