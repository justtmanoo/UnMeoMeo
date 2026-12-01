#include "mainrun.hpp"
#include <sstream>
#include "../marshalcore/loader.hpp"
#include "pipeline.hpp"
#include "../unmeoart/unmeoart.hpp"
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sys/resource.h>
#include <unistd.h>

namespace unmeo {

SessionConfig::SessionConfig() : outDirName("UnMeoNeo_out") {}

void capMemory() {
    struct rlimit rl;
    if (getrlimit(RLIMIT_AS, &rl) != 0) return;
    rlim_t cap = (rlim_t)8 * 1024 * 1024 * 1024;
    if (rl.rlim_cur == RLIM_INFINITY || rl.rlim_cur > cap) {
        rl.rlim_cur = cap;
        setrlimit(RLIMIT_AS, &rl);
    }
}

static std::string trimSpaces(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') a++;
    while (b > a && (unsigned char)s[b - 1] <= ' ') b--;
    return s.substr(a, b - a);
}

std::string trimQuotes(const std::string& s) {
    std::string t = trimSpaces(s);
    while (!t.empty() && t.back() == '"') t.pop_back();
    while (!t.empty() && t.front() == '"') t.erase(t.begin());
    std::string t2 = trimSpaces(t);
    while (!t2.empty() && t2.back() == '\'') t2.pop_back();
    while (!t2.empty() && t2.front() == '\'') t2.erase(t2.begin());
    return t2;
}

bool canReadText(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    char buf[4096];
    while (f.read(buf, sizeof(buf)) || f.gcount() > 0) {
    }
    return !f.bad();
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
    if (stdoutHasColor()) {
        std::string banner = bannerMerge(kUnmeoTitleText, kUnmeoBannerArt, true);
        std::cout << colorDiagonal(stageGradient(), banner) << "\n";
    } else {
        std::cout << kUnmeoBannerArt << "\n >> UnMeoNeo\n >> Deobfuscator Pymeomeo\n >> Author: @justtmanoo\n";
        std::cout << " [i] cài pystyle để có giao diện màu như bản gốc\n";
    }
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

static void runOne(const std::string& file, const SessionConfig& cfg) {
    LoaderResult r = loadTarget(file);
    if (!r.ok || !r.code) {
        printStage("Lỗi đọc code: " + (r.layerNote.empty() ? std::string("không giải mã được layer") : r.layerNote));
        return;
    }
    std::ostringstream meta;
    meta << "inner code: " << r.code->name << " file=" << r.code->filename << " version=3." << r.minor
         << " nconst=" << r.code->consts.size() << " codesize=" << r.code->bytecode.size();
    printStage(meta.str());
    printStage("Đang decompile tĩnh toàn bộ...");
    std::string note;
    std::string dest = decompileInner(r.code, cfg.outDirName, file, &note);
    long bytes = 0;
    int lines = 0;
    fileInfo(dest, &bytes, &lines);
    std::cout << "wrote " << dest << " (" << bytes << " bytes, " << lines << " lines)\n";
    printStage("XONG → " + dest);
}

void runInteractive(const SessionConfig& cfg) {
    printBanner();
    while (true) {
        std::string file = trimQuotes(promptStage(" Your Pyneomeo File:: "));
        if (file == "\x01") {
            std::cout << "\n bye 👋\n";
            return;
        }
        while (!canReadText(file)) {
            if (access(file.c_str(), F_OK) != 0) file = trimQuotes(promptStage(" Enter correct Pymeomeo File (file not found): "));
            else file = trimQuotes(promptStage(" Enter correct Pymeomeo File: "));
            if (file == "\x01") {
                std::cout << "\n bye 👋\n";
                return;
            }
        }
        if (stdoutHasColor()) std::cout << stageLine("Đang unwrap layers: " + file, "UnMeoMeo") << "\n";
        else std::cout << "Đang unwrap layers: " << file << "\n";
        runOne(file, cfg);
        std::string again = trimQuotes(promptStage(" More File? (y/N):: "));
        if (again == "\x01") return;
        for (auto& c : again) c = (char)tolower((unsigned char)c);
        if (again != "y") return;
    }
}

int runDirect(const std::string& input, const std::string& outDir) {
    SessionConfig cfg;
    cfg.outDirName = outDir;
    LoaderResult r = loadTarget(input);
    if (!r.ok || !r.code) {
        std::cerr << "Lỗi đọc code: " << input << "\n";
        return 1;
    }
    std::cout << "inner code: " << r.code->name << " file=" << r.code->filename << " version=3." << r.minor
              << " nconst=" << r.code->consts.size() << " codesize=" << r.code->bytecode.size() << "\n";
    std::string note;
    std::string dest = decompileInner(r.code, cfg.outDirName, input, &note);
    long bytes = 0;
    int lines = 0;
    fileInfo(dest, &bytes, &lines);
    std::cout << "wrote " << dest << " (" << bytes << " bytes, " << lines << " lines)\n";
    return 0;
}

}
