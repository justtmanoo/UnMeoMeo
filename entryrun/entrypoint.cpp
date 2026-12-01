#include "mainrun.hpp"
#include <cstring>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    unmeo::capMemory();
    if (argc > 1 && std::strcmp(argv[1], "--help") != 0 && std::strcmp(argv[1], "-h") != 0) {
        std::string input;
        std::string outDir = "UnMeoNeo_out";
        for (int q = 1; q < argc; q++) {
            std::string a = argv[q];
            if (a == "-o" || a == "--out") {
                if (q + 1 < argc) outDir = argv[++q];
            } else if (a.rfind("--out=", 0) == 0) {
                outDir = a.substr(6);
            } else {
                input = a;
            }
        }
        if (!input.empty()) return unmeo::runDirect(input, outDir);
    }
    if (argc > 1) {
        std::cout << "umeomeo <input.py> [-o outdir]\n";
        return 0;
    }
    unmeo::SessionConfig cfg;
    unmeo::runInteractive(cfg);
    return 0;
}
