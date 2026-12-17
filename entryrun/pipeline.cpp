#include "pipeline.hpp"
#include "../evalmini/aliasfold.hpp"
#include "../legacylif/legjunk.hpp"
#include "../legacylif/legmodule.hpp"
#include "../modfilter/modfilter.hpp"
#include "../modfilter/pyparse.hpp"
#include "../rendereng/blockgen.hpp"
#include "../rendereng/rencommon.hpp"
#include <fstream>
#include <sys/stat.h>

namespace unmeo {

std::string manoOutputName(const std::string& srcPath) {
    size_t slash = srcPath.find_last_of('/');
    std::string base = slash == std::string::npos ? srcPath : srcPath.substr(slash + 1);
    size_t dot = base.rfind('.');
    std::string stem = (dot == std::string::npos || dot == 0) ? base : base.substr(0, dot);
    if (stem.rfind("obf-", 0) == 0) stem = stem.substr(4);
    return "Mano-" + stem + ".py";
}

static bool writeFileText(const std::string& path, const std::string& text) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(text.data(), (std::streamsize)text.size());
    return f.good();
}

static std::string joinPath(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    return a.back() == '/' ? a + b : a + "/" + b;
}

std::string decompileInner(const std::shared_ptr<PyCode>& code, const std::string& outDir, const std::string& srcPath, std::string* note) {
    mkdir(outDir.c_str(), 0777);
    AliasState st;
    scanClassAliases(code, st);
    resolveModuleEnv(code, st);
    setLegacyAliasState(&st);
    std::vector<std::string> lines = renderModuleV2(code, st);
    if (!lines.empty()) {
        lines = filterModuleLines(lines, code);
        std::string chk = joinLinesOf(lines, "\n");
        if (!lines.empty() && chk.find("??") == std::string::npos && chk.find("_NeU_") == std::string::npos
                && chk.find("NULL(") == std::string::npos && parsePythonModule(chk).ok) {
            std::string dest = joinPath(outDir, manoOutputName(srcPath));
            if (writeFileText(dest, "# UnMeoMeo / Deobfuscate Pymeomeo Tool\n# Author @justtmanoo\n\n" + chk + "\n")) {
                if (note) *note = "v2";
                return dest;
            }
        }
    }
    std::string dest = joinPath(outDir, manoOutputName(srcPath));
    writeFileText(dest, legacyModuleText(code));
    if (note) *note = "legacy";
    return dest;
}

}
