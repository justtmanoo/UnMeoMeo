#include "mainrun.hpp"
#include "../marshalcore/loader.hpp"
#include "pipeline.hpp"
#include "../unmeoart/unmeoart.hpp"
#include <cctype>
#include <fstream>
#include <iostream>
#include <sys/resource.h>
#include <unistd.h>

namespace unmeo {

SessionConfig::SessionConfig() : outDirName("UnMeoNeo_out") {}

void capMemory() {
    struct rlimit rl;
    if (getrlimit(RLIMIT_AS, &rl) != 0) return;
    const rlim_t cap = (rlim_t)8 * 1024 * 1024 * 1024;
    if (rl.rlim_cur == RLIM_INFINITY || rl.rlim_cur > cap) {
        rl.rlim_cur = cap;
        setrlimit(RLIMIT_AS, &rl);
    }
}

static std::string trimSpaces(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string trimQuotes(const std::string& s) {
    std::string t = trimSpaces(s);
    if (t.size() >= 2 && (t.front() == '"' || t.front() == '\'') && t.back() == t.front()) t = t.substr(1, t.size() - 2);
    return trimSpaces(t);
}

bool canReadText(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return f.good();
}

static void fileInfo(const std::string& path, long* bytes, int* lines) {
    *bytes = 0;
    *lines = 0;
    std::ifstream f(path, std::ios::binary);
    if (!f) return;
    char c;
    while (f.get(c)) {
        (*bytes)++;
        if (c == '\n') (*lines)++;
    }
}

static void printBanner() {
    if (!stdoutHasColor()) {
        std::cout << kUnmeoBannerArt << "\n >> UnMeoNeo\n >> Deobfuscator Pymeomeo\n >> Author: @justtmanoo\n";
        std::cout << " [i] cài pystyle để có giao diện màu như bản gốc\n";
        return;
    }
    std::string banner = bannerMerge(kUnmeoTitleText, kUnmeoBannerArt, true);
    std::cout << colorDiagonal(stageGradient(), banner) << "\n";
}

static void printStage(const std::string& text) {
    if (stdoutHasColor()) std::cout << stageLine(text, "UnMeoMeo") << "\n";
    else std::cout << text << "\n";
}

static std::string promptStage(const std::string& text) {
    if (stdoutHasColor()) std::cout << stageLine(text, "UnMeoMeo");
    else std::cout << text;
    std::cout.flush();
    std::string line;
    if (!std::getline(std::cin, line)) return std::string("\x01");
    return line;
}

static bool runOne(const std::string& file, const SessionConfig& cfg, std::ostream& err) {
    LoaderResult r = loadTarget(file);
    if (!r.ok || !r.code) {
        err << "Lỗi đọc code: " << (r.layerNote.empty() ? std::string("không giải mã được layer") : r.layerNote) << "\n";
        return false;
    }
    std::cout << "inner code: " << r.code->name << " file=" << r.code->filename << " version=3." << r.minor
              << " nconst=" << r.code->consts.size() << " codesize=" << r.code->bytecode.size() << "\n";
    std::string note;
    std::string dest = decompileInner(r.code, cfg.outDirName, file, &note);
    long bytes = 0;
    int lines = 0;
    fileInfo(dest, &bytes, &lines);
    std::cout << "wrote " << dest << " (" << bytes << " bytes, " << lines << " lines)\n";
    return true;
}

void runInteractive(const SessionConfig& cfg) {
    printBanner();
    while (true) {
        std::string raw = promptStage(" Your Pyneomeo File:: ");
        std::string file = trimQuotes(raw);
        while (raw != "\x01" && !canReadText(file)) {
            raw = promptStage(access(file.c_str(), F_OK) != 0
                ? " Enter correct Pymeomeo File (file not found): "
                : " Enter correct Pymeomeo File: ");
            file = trimQuotes(raw);
        }
        if (raw == "\x01") {
            std::cout << "\n bye 👋\n";
            return;
        }
        printStage("Đang unwrap layers: " + file);
        runOne(file, cfg, std::cout);
        std::string rawAgain = promptStage(" More File? (y/N):: ");
        if (rawAgain == "\x01") return;
        std::string again = trimQuotes(rawAgain);
        for (auto& c : again) c = (char)tolower((unsigned char)c);
        if (again != "y") return;
    }
}

int runDirect(const std::string& input, const std::string& outDir) {
    SessionConfig cfg;
    cfg.outDirName = outDir;
    if (!runOne(input, cfg, std::cerr)) return 1;
    printStage("XONG");
    return 0;
}

}
