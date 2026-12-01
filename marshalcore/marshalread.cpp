#include "marshalread.hpp"
#include <cstdio>
#include <cstring>

namespace unmeo {

MarshalReader::MarshalReader(const std::vector<unsigned char>& data, bool modern)
    : buf(data), pos(0), good(true), modern(modern), curFlag(false) {}

bool MarshalReader::ok() const { return good; }

int MarshalReader::readByte() {
    if (pos >= buf.size()) {
        good = false;
        return -1;
    }
    return buf[pos++];
}

long MarshalReader::readLong32() {
    if (pos + 4 > buf.size()) {
        good = false;
        return 0;
    }
    unsigned int v = (unsigned int)buf[pos]
        | ((unsigned int)buf[pos + 1] << 8)
        | ((unsigned int)buf[pos + 2] << 16)
        | ((unsigned int)buf[pos + 3] << 24);
    pos += 4;
    return (long)(int)v;
}

std::vector<unsigned char> MarshalReader::readRaw(size_t n) {
    std::vector<unsigned char> out;
    if (pos + n > buf.size()) {
        good = false;
        return out;
    }
    out.assign(buf.begin() + pos, buf.begin() + pos + n);
    pos += n;
    return out;
}

void MarshalReader::regRef(const Value& v) {
    refs.push_back(v);
}

Value MarshalReader::refFetch(long idx) {
    if (idx >= 0 && idx < (long)refs.size()) return refs[idx];
    good = false;
    return Value::none();
}

static std::string bigDecimal(const std::vector<unsigned>& digits, bool neg) {
    std::vector<int> dec;
    dec.push_back(0);
    for (size_t k = digits.size(); k-- > 0;) {
        unsigned long long carry = digits[k];
        for (size_t q = 0; q < dec.size(); q++) {
            carry += (unsigned long long)dec[q] << 15;
            dec[q] = (int)(carry % 10);
            carry /= 10;
        }
        while (carry) {
            dec.push_back((int)(carry % 10));
            carry /= 10;
        }
    }
    std::string out;
    if (neg) out.push_back('-');
    for (size_t k = dec.size(); k-- > 0;) out.push_back((char)('0' + dec[k]));
    return out;
}

Value MarshalReader::readLong() {
    long size = readLong32();
    bool neg = size < 0;
    unsigned long n = neg ? (unsigned long)(-size) : (unsigned long)size;
    if (n > 8192) {
        good = false;
        return Value::none();
    }
    std::vector<unsigned> digits((size_t)n, 0);
    for (unsigned long k = 0; k < n; k++) {
        if (pos + 2 > buf.size()) {
            good = false;
            return Value::none();
        }
        digits[k] = (unsigned)buf[pos] | ((unsigned)buf[pos + 1] << 8);
        pos += 2;
    }
    unsigned long long acc = 0;
    bool over = n > 4;
    if (!over) {
        for (unsigned long k = 0; k < n; k++) acc |= (unsigned long long)digits[k] << (15 * k);
        over = acc > 9223372036854775807ULL;
    }
    Value v;
    v.tag = 2;
    if (over) {
        v.i = neg ? (-9223372036854775807LL - 1) : 9223372036854775807LL;
        v.s = bigDecimal(digits, neg);
    } else {
        v.i = neg ? -(long long)acc : (long long)acc;
    }
    return v;
}

Value MarshalReader::readStr(char type) {
    long len;
    if (type == 'z' || type == 'Z') {
        len = readByte();
    } else if (type == 'u' || type == 'a' || type == 'A' || type == 't' || type == 's') {
        len = readLong32();
    } else {
        good = false;
        return Value::none();
    }
    if (len < 0 || (size_t)len > buf.size()) {
        good = false;
        return Value::none();
    }
    auto rawv = readRaw((size_t)len);
    if (!good) return Value::none();
    std::string content(rawv.begin(), rawv.end());
    if (type == 's') return Value::makeBytes(rawv);
    return Value::makeStr(content);
}

Value MarshalReader::readTuple(char type) {
    bool flagRef = curFlag;
    long len;
    if (type == ')') {
        len = readByte();
    } else {
        len = readLong32();
    }
    if (len < 0 || len > 10000000) {
        good = false;
        return Value::none();
    }
    Value tup = Value::makeSeq('(');
    if (flagRef) regRef(tup);
    for (long k = 0; k < len; k++) {
        Value item = readObject();
        if (!good) return Value::none();
        tup.seq->items.push_back(item);
    }
    return tup;
}

Value MarshalReader::readCode() {
    auto co = std::make_shared<PyCode>();
    bool flagRef = curFlag;
    co->isModern = modern;
    Value cv = Value::makeCode(co);
    if (flagRef) regRef(cv);
    co->argcount = (int)readLong32();
    co->posonly = (int)readLong32();
    co->kwonly = (int)readLong32();
    if (!modern) co->nlocals = (int)readLong32();
    co->stacksize = (int)readLong32();
    co->flags = (int)readLong32();
    Value codeB = readObject();
    if (!good) return cv;
    co->bytecode = codeB.raw;
    Value consts = readObject();
    if (!good) return cv;
    if (consts.isSeq()) co->consts = consts.seq->items;
    Value names = readObject();
    if (!good) return cv;
    if (names.isSeq())
        for (auto& x : names.seq->items) co->names.push_back(x.asStr());
    if (modern) {
        Value lpn = readObject();
        if (!good) return cv;
        if (lpn.isSeq())
            for (auto& x : lpn.seq->items) co->localsplus.push_back(x.asStr());
        Value lpk = readObject();
        if (!good) return cv;
        co->kinds = lpk.raw;
        for (size_t k = 0; k < co->localsplus.size(); k++) {
            unsigned char kind = k < co->kinds.size() ? co->kinds[k] : (unsigned char)0x20;
            if (kind & 0x20) co->varnames.push_back(co->localsplus[k]);
            if (kind & 0x40) co->cellvars.push_back(co->localsplus[k]);
            if (kind & 0x80) co->freevars.push_back(co->localsplus[k]);
        }
        co->nlocals = (int)co->varnames.size();
    } else {
        for (int w = 0; w < 3; w++) {
            Value tv = readObject();
            if (!good) return cv;
            if (tv.isSeq()) {
                for (auto& x : tv.seq->items) {
                    if (w == 0) co->varnames.push_back(x.asStr());
                    else if (w == 1) co->freevars.push_back(x.asStr());
                    else co->cellvars.push_back(x.asStr());
                }
            }
        }
    }
    Value fname = readObject();
    if (!good) return cv;
    co->filename = fname.asStr();
    Value nm = readObject();
    if (!good) return cv;
    co->name = nm.asStr();
    if (modern) {
        Value qn = readObject();
        if (!good) return cv;
        co->qualname = qn.asStr();
    } else {
        co->qualname = co->name;
    }
    co->firstlineno = (int)readLong32();
    Value lt = readObject();
    if (!good) return cv;
    if (modern) {
        Value et = readObject();
        if (!good) return cv;
        co->exctable = et.raw;
    }
    return cv;
}

Value MarshalReader::readObject() {
    int t0 = readByte();
    if (t0 < 0) return Value::none();
    char type = (char)(t0 & 0x7f);
    bool flagRef = (t0 & 0x80) != 0;
    Value out;
    switch (type) {
        case '0': case 'N': out = Value::none(); break;
        case 'F': out = Value::makeBool(false); break;
        case 'T': out = Value::makeBool(true); break;
        case 'S': out = Value::makeStr("StopIteration"); break;
        case '.': out = Value::makeStr("Ellipsis"); break;
        case 'i': out = Value::makeInt((long long)readLong32()); break;
        case 'I': {
            auto rawv = readRaw(8);
            if (!good) return Value::none();
            unsigned long long v = 0;
            for (int k = 7; k >= 0; k--) v = (v << 8) | rawv[k];
            out = Value::makeInt((long long)v);
            break;
        }
        case 'g': {
            auto rawv = readRaw(8);
            if (!good) return Value::none();
            unsigned long long bits = 0;
            for (int k = 7; k >= 0; k--) bits = (bits << 8) | rawv[k];
            double d;
            memcpy(&d, &bits, 8);
            out = Value::makeFloat(d);
            break;
        }
        case 'y': {
            auto rawv = readRaw(16);
            if (!good) return Value::none();
            out = Value::makeStr("<complex>");
            break;
        }
        case 'f': {
            long len = readLong32();
            if (len < 0 || len > 4096) { good = false; return Value::none(); }
            auto rawv = readRaw((size_t)len);
            if (!good) return Value::none();
            out = Value::makeStr(std::string(rawv.begin(), rawv.end()));
            break;
        }
        case 'l': out = readLong(); break;
        case 's': case 't': case 'u': case 'a': case 'A': case 'z': case 'Z':
            out = readStr(type);
            break;
        case '(': case ')':
            curFlag = flagRef;
            return readTuple(type);
        case '[': {
            out = Value::makeSeq('[');
            regRef(out);
            long len = readLong32();
            for (long k = 0; k < len && good; k++) {
                out.seq->items.push_back(readObject());
            }
            return out;
        }
        case '<': case '>': {
            out = Value::makeSeq('(');
            out.tag = (type == '<') ? 9 : 10;
            out.seq->kind = '<';
            regRef(out);
            long len = readLong32();
            for (long k = 0; k < len && good; k++) {
                out.seq->items.push_back(readObject());
            }
            return out;
        }
        case '{': {
            out = Value::makeDict();
            regRef(out);
            while (good) {
                if (pos < buf.size() && (char)(buf[pos] & 0x7f) == '0') {
                    pos++;
                    break;
                }
                Value k1 = readObject();
                if (!good) break;
                Value v1 = readObject();
                if (!good) break;
                out.dict->pairs.push_back(Pair{k1, v1});
            }
            return out;
        }
        case 'c':
            curFlag = flagRef;
            return readCode();
        case ':': {
            Value sl = Value::makeSeq('(');
            sl.tag = 17;
            if (flagRef) regRef(sl);
            Value a = readObject();
            Value b = readObject();
            Value cc = readObject();
            if (!good) return Value::none();
            sl.seq->items = {a, b, cc};
            return sl;
        }
        case 'r': {
            long idx = readLong32();
            return refFetch(idx);
        }
        default:
            good = false;
            return Value::none();
    }
    if (flagRef) regRef(out);
    return out;
}

Value MarshalReader::load() {
    return readObject();
}

Value marshalParse(const std::vector<unsigned char>& raw, bool modern) {
    MarshalReader r(raw, modern);
    Value v = r.load();
    if (!r.ok()) return Value::none();
    return v;
}

}
