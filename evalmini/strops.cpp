#include "strops.hpp"
#include <algorithm>

namespace unmeo {

std::string strToUpper(const std::string& s) {
    std::string r = s;
    for (auto& c : r) if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    return r;
}

std::string strToLower(const std::string& s) {
    std::string r = s;
    for (auto& c : r) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return r;
}

std::string strStrip(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string utfEncode(unsigned int cp) {
    std::string s;
    if (cp < 0x80) s += (char)cp;
    else if (cp < 0x800) {
        s += (char)(0xc0 | (cp >> 6));
        s += (char)(0x80 | (cp & 0x3f));
    } else if (cp < 0x10000) {
        s += (char)(0xe0 | (cp >> 12));
        s += (char)(0x80 | ((cp >> 6) & 0x3f));
        s += (char)(0x80 | (cp & 0x3f));
    } else {
        s += (char)(0xf0 | (cp >> 18));
        s += (char)(0x80 | ((cp >> 12) & 0x3f));
        s += (char)(0x80 | ((cp >> 6) & 0x3f));
        s += (char)(0x80 | (cp & 0x3f));
    }
    return s;
}

long long utfDecodeAt(const std::string& s, size_t bytePos) {
    if (bytePos >= s.size()) return -1;
    unsigned char c0 = (unsigned char)s[bytePos];
    if ((c0 & 0x80) == 0) return c0;
    if ((c0 & 0xe0) == 0xc0 && bytePos + 1 < s.size())
        return ((c0 & 0x1f) << 6) | (s[bytePos + 1] & 0x3f);
    if ((c0 & 0xf0) == 0xe0 && bytePos + 2 < s.size())
        return ((c0 & 0x0f) << 12) | ((s[bytePos + 1] & 0x3f) << 6) | (s[bytePos + 2] & 0x3f);
    if ((c0 & 0xf8) == 0xf0 && bytePos + 3 < s.size())
        return ((c0 & 0x07) << 18) | ((s[bytePos + 1] & 0x3f) << 12)
            | ((s[bytePos + 2] & 0x3f) << 6) | (s[bytePos + 3] & 0x3f);
    return c0;
}

static long long seqLen(const Value& v) {
    if (v.isStr()) return utfLen(v.s);
    if (v.tag == 5) return (long long)v.raw.size();
    if (v.isSeq() && v.seq) return (long long)v.seq->items.size();
    return -1;
}

Value subscriptValue(const Value& obj, const Value& idx) {
    if (obj.isDict()) {
        for (auto& p : obj.dict->pairs) {
            if (valEqual(p.first, idx)) return p.second;
        }
        return Value::none();
    }
    long long n = seqLen(obj);
    if (n < 0) return Value::none();
    long long ix = idx.asInt();
    if (ix < 0) ix += n;
    if (ix < 0 || ix >= n) return Value::none();
    if (obj.isStr()) {
        size_t k = 0;
        long long cnt = 0;
        while (k < obj.s.size()) {
            if (cnt == ix) {
                long long cp = utfDecodeAt(obj.s, k);
                return Value::makeStr(utfEncode((unsigned int)cp));
            }
            unsigned char c = (unsigned char)obj.s[k];
            k += (c < 0x80) ? 1 : ((c & 0xe0) == 0xc0) ? 2 : ((c & 0xf0) == 0xe0) ? 3
                : ((c & 0xf8) == 0xf0) ? 4 : 1;
            cnt++;
        }
        return Value::none();
    }
    if (obj.tag == 5) return Value::makeInt(obj.raw[(size_t)ix]);
    if (obj.isSeq()) return obj.seq->items[(size_t)ix];
    return Value::none();
}

Value sliceValue(const Value& seqv, const Value& a, const Value& b, const Value& c) {
    long long n = seqLen(seqv);
    if (n < 0) return Value::none();
    long long step = c.isNone() ? 1 : c.asInt();
    if (step == 0) return Value::none();
    long long start = a.isNone() ? (step > 0 ? 0 : n - 1) : a.asInt();
    long long stop = b.isNone() ? (step > 0 ? n : -1) : b.asInt();
    if (!a.isNone() && start < 0) start += n;
    if (!b.isNone() && stop < 0) stop += n;
    if (step > 0) {
        start = std::max(0LL, start);
        stop = std::min(n, stop);
    } else {
        start = std::min(n - 1, start);
        stop = std::max(-1LL, stop);
    }
    std::vector<long long> idxs;
    for (long long k = start; step > 0 ? k < stop : k > stop; k += step) {
        if (k >= 0 && k < n) idxs.push_back(k);
    }
    if (seqv.isStr()) {
        std::string r;
        size_t k = 0;
        long long cnt = 0;
        size_t pi = 0;
        while (k < seqv.s.size()) {
            if (pi < idxs.size() && cnt == idxs[pi]) {
                r += utfEncode((unsigned int)utfDecodeAt(seqv.s, k));
                pi++;
            }
            unsigned char ch = (unsigned char)seqv.s[k];
            k += (ch < 0x80) ? 1 : ((ch & 0xe0) == 0xc0) ? 2 : ((ch & 0xf0) == 0xe0) ? 3
                : ((ch & 0xf8) == 0xf0) ? 4 : 1;
            cnt++;
        }
        return Value::makeStr(r);
    }
    if (seqv.tag == 5) {
        std::vector<unsigned char> r;
        for (long long ix : idxs) r.push_back(seqv.raw[(size_t)ix]);
        return Value::makeBytes(r);
    }
    Value r = Value::makeSeq(seqv.seq->kind);
    for (long long ix : idxs) r.seq->items.push_back(seqv.seq->items[(size_t)ix]);
    return r;
}

}
