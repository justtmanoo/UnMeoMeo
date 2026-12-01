#pragma once

#include "pyvalue.hpp"
#include <string>
#include <vector>

namespace unmeo {

struct LoaderResult {
    std::shared_ptr<PyCode> code;
    int minor;
    std::string layerNote;
    bool ok;

    LoaderResult();
};

std::vector<unsigned char> readFileBytes(const std::string& path);
LoaderResult loadTarget(const std::string& path);

std::vector<unsigned char> a85decode(const std::vector<unsigned char>& src, bool adobe, bool* ok);
std::vector<unsigned char> b64decode(const std::vector<unsigned char>& src, bool* ok);
std::vector<unsigned char> bzipDecompress(const std::vector<unsigned char>& src, bool* ok);
std::vector<unsigned char> zlibInflate(const std::vector<unsigned char>& src, bool* ok);
std::vector<unsigned char> zlibDecompressAuto(const std::vector<unsigned char>& src, bool* ok);

std::shared_ptr<PyCode> parseMarshal(const std::vector<unsigned char>& raw, int* minorOut);
std::vector<unsigned char> extractBytesLiteral(const std::vector<unsigned char>& src);
Value decodeChainValue(const std::vector<unsigned char>& blob);

}
