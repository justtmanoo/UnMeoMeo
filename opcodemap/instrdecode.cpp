#include "instrdecode.hpp"
#include <cstdio>
#include <unordered_map>
#include <cstring>

namespace unmeo {

std::string intArgReprPub(long long v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", v);
    return buf;
}

Ins::Ins()
    : off(0), arg(0), argint(0), target(-1), hasTarget(false),
      isJumpTarget(false), line(-1), skip(false), handlerIdx(-1),
      tryHead(-1) {}

const char* compareStr(int arg) {
    static const char* const ops[] = {"<", "<=", "==", "!=", ">", ">="};
    if (arg >= 0 && arg < 6) return ops[arg];
    return "?";
}

const char* binopStr(int arg) {
    static const char* const ops[] = {
        "+", "&", "//", "<<", "@", "*", "%", "|", "**", ">>", "-", "/",
        "^", "+=", "&=", "//=", "<<=", "@=", "*=", "%=", "|=", "**=",
        ">>=", "-=", "/=", "^="};
    if (arg == 26) return "subscript";
    if (arg >= 0 && arg < 27) return ops[arg];
    return "?";
}

bool isFillerOp(const std::string& op) {
    return op == "EXTENDED_ARG" || op == "NOT_TAKEN" || op == "NOP"
        || op == "CACHE" || op == "RESUME" || op == "PRECALL"
        || op == "MAKE_CELL" || op == "COPY_FREE_VARS"
        || op == "RETURN_GENERATOR" || op == "POP_TOP"
        || op == "INTERPRETER_EXIT" || op == "INSTRUMENTED_RETURN"
        || op == "SETUP_ANNOTATIONS";
}

bool isJumpOp(const std::string& op) {
    return op == "JUMP_FORWARD" || op == "JUMP_BACKWARD"
        || op == "JUMP_BACKWARD_NO_INTERRUPT"
        || op == "POP_JUMP_IF_FALSE" || op == "POP_JUMP_IF_TRUE"
        || op == "POP_JUMP_IF_NONE" || op == "POP_JUMP_IF_NOT_NONE"
        || op == "JUMP_IF_TRUE_OR_POP" || op == "JUMP_IF_FALSE_OR_POP"
        || op == "FOR_ITER" || op == "SEND" || op == "JUMP_IF_NOT_EXC_MATCH";
}

int scoreBytes(const std::vector<unsigned char>& code, const OpVer& v) {
    int bad = 0;
    size_t i = 0;
    size_t m = 0;
    while (v.names[m] != nullptr && m < 256) m++;
    while (i < code.size()) {
        int op = code[i];
        if (op >= 256 || v.names[op][0] == '<' || strcmp(v.names[op], "unknown") == 0
                || strcmp(v.names[op], "<i>") == 0)
            bad++;
        i += 2;
    }
    return bad;
}

std::pair<int, int> detectVersion(const std::vector<unsigned char>& code) {
    int bestBad = 1 << 30;
    int bestVer = 0;
    for (int k = 0; k < kNumOpVers; k++) {
        int bad = scoreBytes(code, kOpVers[k]);
        if (bad < bestBad) {
            bestBad = bad;
            bestVer = kOpVers[k].minor;
        }
    }
    if (bestBad >= (1 << 29)) return {0, 0};
    return {3, bestVer};
}

static int cacheWidth(const OpVer& v, const std::string& op) {
    return cacheEntries(v, op.c_str());
}

static long jumpTarget(const std::string& op, int off, long argint, int minor, int cw) {
    if (minor <= 10) {
        return argint;
    }
    long base = off + 2 + 2L * cw;
    if (op == "SEND") base = off + 2;
    if (op == "JUMP_BACKWARD" || op == "JUMP_BACKWARD_NO_INTERRUPT") {
        return base - argint * 2;
    }
    if (minor == 11 && op != "JUMP_FORWARD" && op != "FOR_ITER") {
        return argint;
    }
    return base + argint * 2;
}

std::vector<Ins> decodeInsns(const std::shared_ptr<PyCode>& co, int minor) {
    std::vector<Ins> out;
    const OpVer* v = opverFor(minor);
    if (!v) return out;
    const auto& code = co->bytecode;
    size_t i = 0;
    std::vector<int> lines;
    std::unordered_map<long, int> offIdx;
    int extAcc = 0;
    size_t n = code.size();
    while (i < n) {
        int opb = code[i];
        int argb = (i + 1 < n) ? code[i + 1] : 0;
        const char* nm = (opb < 256) ? v->names[opb] : "<bad>";
        if (strcmp(nm, "EXTENDED_ARG") == 0) {
            Ins e;
            e.off = (int)i;
            e.op = nm;
            e.arg = argb;
            e.argint = argb;
            e.argrepr = intArgReprPub(argb);
            out.push_back(e);
            extAcc = (extAcc << 8) | argb;
            i += 2;
            continue;
        }
        long argfull = (extAcc << 8) | argb;
        Ins x;
        x.off = (int)i;
        x.op = nm;
        x.arg = (int)argfull;
        x.argint = argfull;
        extAcc = 0;
        int cw = cacheWidth(*v, x.op);
        size_t nxt = i + 2 + (size_t)(2 * cw);
        const std::string& op = x.op;
        if (op == "KW_NAMES" && x.argint >= 0 && x.argint < (long)co->consts.size()) {
            x.constval = co->consts[(size_t)x.argint];
        } else if (op == "LOAD_CONST" || op == "RETURN_CONST" || op == "LOAD_SMALL_INT"
                || op == "LOAD_CONST_IMMORTAL" || op == "LOAD_CONST_MORTAL") {
            long ci = (minor >= 15) ? x.argint : (minor <= 10 ? x.argint : x.argint);
            if (op == "LOAD_SMALL_INT") {
                x.constval = Value::makeInt(argfull);
            } else if (ci >= 0 && ci < (long)co->consts.size()) {
                x.constval = co->consts[(size_t)ci];
            }
        } else if (op == "LOAD_NAME" || op == "STORE_NAME" || op == "DELETE_NAME"
                || op == "LOAD_GLOBAL" || op == "STORE_GLOBAL" || op == "DELETE_GLOBAL"
                || op == "LOAD_ATTR" || op == "STORE_ATTR" || op == "DELETE_ATTR"
                || op == "IMPORT_NAME" || op == "IMPORT_FROM" || op == "LOAD_FROM_DICT_OR_GLOBALS"
                || op == "LOAD_COMMON_CONSTANT") {
            long ni = x.argint;
            if ((op == "LOAD_GLOBAL" || op == "LOAD_ATTR") && minor >= 12) ni >>= 1;
            if (ni >= 0 && ni < (long)co->names.size()) x.nameval = co->names[(size_t)ni];
        } else if (op == "LOAD_FAST" || op == "STORE_FAST" || op == "DELETE_FAST"
                || op == "LOAD_FAST_CHECK" || op == "LOAD_FAST_BORROW"
                || op == "LOAD_FAST_AND_CLEAR" || op == "STORE_FAST_MAYBE_NULL"
                || op == "LOAD_FAST_LOAD_FAST" || op == "LOAD_FAST_BORROW_LOAD_FAST_BORROW"
                || op == "STORE_FAST_STORE_FAST" || op == "STORE_FAST_LOAD_FAST") {
            long vi = x.argint;
            bool dual = op == "LOAD_FAST_LOAD_FAST" || op == "LOAD_FAST_BORROW_LOAD_FAST_BORROW"
                || op == "STORE_FAST_STORE_FAST" || op == "STORE_FAST_LOAD_FAST";
            auto vn = [&](long q) -> std::string {
                return q < (long)co->varnames.size() ? co->varnames[(size_t)q] : "?";
            };
            if (dual) x.nameval = vn(vi >> 4) + "," + vn(vi & 15);
            else x.nameval = vn(vi);
        } else if (op == "LOAD_DEREF" || op == "STORE_DEREF" || op == "DELETE_DEREF"
                || op == "LOAD_CLOSURE" || op == "MAKE_CELL" || op == "LOAD_FROM_DICT_OR_DEREF") {
            long vi = x.argint;
            if (op == "LOAD_FROM_DICT_OR_DEREF") vi >>= 1;
            if (minor >= 11) {
                if (vi < (long)co->varnames.size()) x.nameval = co->varnames[(size_t)vi];
                else {
                    long c2 = vi - (long)co->varnames.size();
                    if (c2 < (long)co->cellvars.size()) x.nameval = co->cellvars[(size_t)c2];
                    else {
                        long f = c2 - (long)co->cellvars.size();
                        if (f >= 0 && f < (long)co->freevars.size()) x.nameval = co->freevars[(size_t)f];
                    }
                }
            } else {
                if (vi < (long)co->cellvars.size()) x.nameval = co->cellvars[(size_t)vi];
                else {
                    long f = vi - (long)co->cellvars.size();
                    if (f >= 0 && f < (long)co->freevars.size()) x.nameval = co->freevars[(size_t)f];
                }
            }
        } else if (op == "COMPARE_OP") {
            if (minor >= 13) {
                x.nameval = compareStr((int)(x.argint >> 5));
            } else if (minor == 12) {
                x.nameval = compareStr((int)(x.argint >> 4));
            } else {
                x.nameval = compareStr((int)x.argint);
            }
        } else if (op == "BINARY_OP") {
            x.nameval = binopStr((int)x.argint);
        } else if (op == "CONTAINS_OP") {
            x.nameval = (x.argint & 1) ? "not in" : "in";
        } else if (op == "IS_OP") {
            x.nameval = (x.argint & 1) ? "is not" : "is";
        }
        x.argrepr = argreprFor(x, *co, minor);
        if (isJumpOp(op)) {
            x.target = jumpTarget(op, x.off, x.argint, minor, cw);
            x.hasTarget = true;
        }
        if (op == "FOR_ITER" && minor <= 10) {
            x.target = x.argint;
            x.hasTarget = true;
        }
        out.push_back(x);
        i = nxt;
    }
    for (size_t k = 0; k < out.size(); k++) offIdx[out[k].off] = (int)k;
    for (size_t k = 0; k < out.size(); k++) {
        if (out[k].hasTarget) {
            auto it = offIdx.find(out[k].target);
            if (it != offIdx.end()) out[it->second].isJumpTarget = true;
        }
    }
    return out;
}

std::vector<ExcEnt> parseExctab(const std::shared_ptr<PyCode>& co) {
    std::vector<ExcEnt> out;
    size_t p = 0;
    const auto& b = co->exctable;
    auto uleb = [&]() -> unsigned long {
        unsigned long r = 0;
        int shift = 0;
        while (p < b.size()) {
            unsigned char c = b[p++];
            r |= (unsigned long)(c & 0x7f) << shift;
            if (!(c & 0x80)) break;
            shift += 7;
        }
        return r;
    };
    while (p < b.size()) {
        ExcEnt e;
        e.start = (int)uleb();
        e.end = (int)uleb();
        e.target = (int)uleb();
        unsigned long dl = uleb();
        e.depth = (int)(dl >> 1);
        e.lasti = (dl & 1) != 0;
        out.push_back(e);
    }
    return out;
}


std::vector<Ins> decodeInsnsClean(const std::shared_ptr<PyCode>& co, int minor) {
    std::vector<Ins> raw = decodeInsns(co, minor);
    std::vector<Ins> out;
    out.reserve(raw.size());
    for (auto& x : raw) {
        if (x.op == "EXTENDED_ARG" || x.op == "NOT_TAKEN" || x.op == "NOP" || x.op == "CACHE" || x.op == "RESUME") continue;
        out.push_back(x);
    }
    return out;
}

}
