#include "loader.hpp"
#include "marshalread.hpp"
#include "../opcodemap/instrdecode.hpp"
#include <fstream>
#include <cstring>
#include <cctype>
#include <cstring>
#include <cctype>
#include <bzlib.h>
#include <zlib.h>

namespace unmeo {

LoaderResult::LoaderResult() : minor(0), ok(false) {}

std::vector<unsigned char> readFileBytes(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    f.seekg(0, std::ios::end);
    std::streamoff n = f.tellg();
    f.seekg(0, std::ios::beg);
    std::vector<unsigned char> out((size_t)(n > 0 ? n : 0));
    if (n > 0) f.read((char*)out.data(), n);
    return out;
}

std::vector<unsigned char> a85decode(const std::vector<unsigned char>& src, bool adobe, bool* ok) {
    *ok = false;
    std::vector<unsigned char> out;
    size_t i = 0;
    size_t n = src.size();
    if (adobe && n >= 2 && src[0] == '<' && src[1] == '~') i = 2;
    unsigned int group = 0;
    int cnt = 0;
    while (i < n) {
        unsigned char c = src[i++];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f') continue;
        if (adobe && c == '~' && i < n && src[i] == '>') break;
        if (c == 'z' && cnt == 0) {
            out.push_back(0);
            out.push_back(0);
            out.push_back(0);
            out.push_back(0);
            continue;
        }
        if (c < '!' || c > 'u') return out;
        group = group * 85 + (unsigned int)(c - '!');
        cnt++;
        if (cnt == 5) {
            out.push_back((unsigned char)(group >> 24));
            out.push_back((unsigned char)(group >> 16));
            out.push_back((unsigned char)(group >> 8));
            out.push_back((unsigned char)(group));
            group = 0;
            cnt = 0;
        }
    }
    if (cnt) {
        if (adobe && cnt == 1) return out;
        int bytes = cnt - 1;
        for (int k = cnt; k < 5; k++) group = group * 85 + 84;
        out.push_back((unsigned char)(group >> 24));
        if (bytes > 1) out.push_back((unsigned char)(group >> 16));
        if (bytes > 2) out.push_back((unsigned char)(group >> 8));
    }
    *ok = true;
    return out;
}

std::vector<unsigned char> b64decode(const std::vector<unsigned char>& src, bool* ok) {
    *ok = false;
    std::vector<unsigned char> out;
    int val = 0;
    int bits = 0;
    for (unsigned char c : src) {
        if (c == '=') break;
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else if (c == '\n' || c == '\r') continue;
        else return out;
        val = (val << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back((unsigned char)((val >> bits) & 0xff));
        }
    }
    *ok = true;
    return out;
}

std::vector<unsigned char> bzipDecompress(const std::vector<unsigned char>& src, bool* ok) {
    *ok = false;
    if (src.size() < 4) return {};
    bz_stream zs;
    std::memset(&zs, 0, sizeof(zs));
    if (BZ2_bzDecompressInit(&zs, 0, 0) != BZ_OK) return {};
    zs.next_in = (char*)src.data();
    zs.avail_in = (unsigned int)src.size();
    std::vector<unsigned char> out;
    unsigned char buf[65536];
    int rc;
    do {
        zs.next_out = (char*)buf;
        zs.avail_out = sizeof(buf);
        rc = BZ2_bzDecompress(&zs);
        if (rc != BZ_OK && rc != BZ_STREAM_END) {
            BZ2_bzDecompressEnd(&zs);
            return {};
        }
        out.insert(out.end(), buf, buf + (sizeof(buf) - zs.avail_out));
        if (out.size() > (size_t)512 * 1024 * 1024) {
            BZ2_bzDecompressEnd(&zs);
            return {};
        }
    } while (rc != BZ_STREAM_END);
    BZ2_bzDecompressEnd(&zs);
    *ok = true;
    return out;
}

std::vector<unsigned char> zlibInflate(const std::vector<unsigned char>& src, bool* ok) {
    *ok = false;
    if (src.empty()) return {};
    z_stream zs;
    std::memset(&zs, 0, sizeof(zs));
    if (inflateInit(&zs) != Z_OK) return {};
    zs.next_in = (Bytef*)src.data();
    zs.avail_in = (uInt)src.size();
    std::vector<unsigned char> out;
    unsigned char buf[65536];
    int rc;
    do {
        zs.next_out = buf;
        zs.avail_out = sizeof(buf);
        rc = inflate(&zs, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END) {
            inflateEnd(&zs);
            return {};
        }
        out.insert(out.end(), buf, buf + (sizeof(buf) - zs.avail_out));
        if (out.size() > (size_t)512 * 1024 * 1024) {
            inflateEnd(&zs);
            return {};
        }
    } while (rc != Z_STREAM_END);
    inflateEnd(&zs);
    *ok = true;
    return out;
}

std::vector<unsigned char> zlibDecompressAuto(const std::vector<unsigned char>& src, bool* ok) {
    return zlibInflate(src, ok);
}

std::shared_ptr<PyCode> parseMarshal(const std::vector<unsigned char>& raw, int* minorOut) {
    for (int modern = 1; modern >= 0; modern--) {
        MarshalReader rd(raw, modern != 0);
        Value v = rd.load();
        if (!rd.ok() || !v.isCode()) continue;
        std::shared_ptr<PyCode> root = v.code;
        std::vector<std::shared_ptr<PyCode>> all;
        walkCodes(root, all);
        int bestMinor = 0;
        long bestScore = -1;
        for (int k = 0; k < kNumOpVers; k++) {
            const OpVer& ov = kOpVers[k];
            long score = 0;
            for (auto& c : all) {
                const auto& bc = c->bytecode;
                size_t i = 0;
                bool bad = false;
                while (i + 1 < bc.size()) {
                    int opb = bc[i];
                    const char* nm = (opb < 256) ? ov.names[opb] : "<x>";
                    if (nm[0] == '<') { bad = true; break; }
                    int cw = cacheEntries(ov, nm);
                    i += 2 + (size_t)(2 * cw);
                }
                if (bad) { score = -1; break; }
                score += (long)bc.size();
            }
            if (score < 0) continue;
            if (!all.empty() && all[0]->bytecode.size() >= 2) {
                int op0 = all[0]->bytecode[0];
                const char* nm0 = (op0 < 256) ? ov.names[op0] : "<x>";
                if (strcmp(nm0, "RESUME") == 0) score += 1000000;
            }
            if (score > bestScore) {
                bestScore = score;
                bestMinor = ov.minor;
            }
        }
        if (bestScore < 0) continue;
        for (auto& c : all) c->minor = bestMinor;
        if (minorOut) *minorOut = bestMinor;
        return root;
    }
    return nullptr;
}

std::vector<unsigned char> extractBytesLiteral(const std::vector<unsigned char>& src) {
    std::vector<unsigned char> best;
    size_t n = src.size();
    for (size_t i = 0; i + 2 < n; i++) {
        if ((src[i] == 'b' || src[i] == 'B') && (src[i + 1] == '\'' || src[i + 1] == '"')
                && (i == 0 || !(isalnum((unsigned char)src[i - 1]) || src[i - 1] == '_'))) {
            char q = (char)src[i + 1];
            size_t j = i + 2;
            size_t start = j;
            while (j < n && (src[j] != (unsigned char)q || (j > start && src[j - 1] == '\\'))) {
                if (src[j] == '\\') j++;
                j++;
            }
            if (j < n && j - start > 200 && j - start > best.size()) {
                std::vector<unsigned char> out(src.begin() + start, src.begin() + j);
                std::vector<unsigned char> clean;
                for (size_t k = 0; k < out.size(); k++) {
                    if (out[k] == '\\' && k + 1 < out.size()) {
                        unsigned char nx = out[k + 1];
                        if (nx == '\\') { clean.push_back('\\'); k++; continue; }
                        if (nx == '\'') { clean.push_back('\''); k++; continue; }
                        if (nx == '"') { clean.push_back('"'); k++; continue; }
                        if (nx == 'n') { clean.push_back('\n'); k++; continue; }
                        if (nx == 't') { clean.push_back('\t'); k++; continue; }
                        if (nx == 'r') { clean.push_back('\r'); k++; continue; }
                    }
                    clean.push_back(out[k]);
                }
                if (clean.size() > best.size()) best = clean;
                i = j;
            }
        }
    }
    return best;
}

static std::vector<std::shared_ptr<PyCode>> allCodesOf(const std::shared_ptr<PyCode>& root) {
    std::vector<std::shared_ptr<PyCode>> out;
    walkCodes(root, out);
    return out;
}

Value decodeChainValue(const std::vector<unsigned char>& blob) {
    bool ok = false;
    std::vector<std::vector<unsigned char>> first;
    auto a1 = a85decode(blob, false, &ok);
    if (ok && a1.size() > 100) first.push_back(a1);
    auto a2 = a85decode(blob, true, &ok);
    if (ok && a2.size() > 100 && (first.empty() || a2 != first[0])) first.push_back(a2);
    auto b1 = b64decode(blob, &ok);
    if (ok && b1.size() > 100) first.push_back(b1);
    Value best;
    for (auto& d : first) {
        std::vector<std::vector<unsigned char>> chain;
        chain.push_back(d);
        for (int depth = 0; depth < 3; depth++) {
            bool o1 = false, o2 = false;
            auto z = zlibInflate(chain.back(), &o1);
            auto b = bzipDecompress(chain.back(), &o2);
            if (o1 && z.size() > 100) chain.push_back(z);
            else if (o2 && b.size() > 100) chain.push_back(b);
            else break;
        }
        for (auto& c : chain) {
            int minor = 0;
            std::shared_ptr<PyCode> pc = parseMarshal(c, &minor);
            if (pc) {
                for (auto& k : allCodesOf(pc)) k->minor = minor;
                return Value::makeCode(pc);
            }
            for (int modern = 1; modern >= 0; modern--) {
                MarshalReader rd(c, modern != 0);
                Value v = rd.load();
                if (rd.ok() && v.isStr() && v.s.size() > 200) return v;
            }
        }
    }
    return best;
}

LoaderResult loadTarget(const std::string& path) {
    LoaderResult res;
    std::vector<unsigned char> raw = readFileBytes(path);
    if (raw.empty()) return res;
    int minor = 0;
    std::shared_ptr<PyCode> pc = parseMarshal(raw, &minor);
    if (pc) {
        res.code = pc;
        res.minor = minor;
        res.layerNote = "raw marshal";
        res.ok = true;
        return res;
    }
    if (raw.size() >= 16 && raw[3] == 0x0a) {
        std::vector<unsigned char> body(raw.begin() + 16, raw.end());
        pc = parseMarshal(body, &minor);
        if (pc) {
            res.code = pc;
            res.minor = minor;
            res.layerNote = "pyc";
            res.ok = true;
            return res;
        }
    }
    std::vector<unsigned char> cur = raw;
    for (int layer = 0; layer < 6; layer++) {
        std::vector<unsigned char> blob = extractBytesLiteral(cur);
        if (blob.empty()) break;
        Value v = decodeChainValue(blob);
        if (v.isCode()) {
            res.code = v.code;
            res.minor = v.code->minor;
            res.layerNote = "a85+bz2+zlib";
            res.ok = true;
            return res;
        }
        if (!v.isStr()) break;
        cur.assign(v.s.begin(), v.s.end());
    }
    return res;
}

}
