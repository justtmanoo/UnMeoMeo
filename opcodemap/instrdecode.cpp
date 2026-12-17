#include "instrdecode.hpp"
#include <cstdio>
#include <cstring>

namespace unmeo {

Ins::Ins()
    : off(0), arg(0), argint(0), target(-1), hasTarget(false), line(-1) {}

const char* compareStr(int arg) {
    static const char* const ops[] = {"<", "<=", "==", "!=", ">", ">="};
    return (arg >= 0 && arg < 6) ? ops[arg] : "?";
}

const char* binopStr(int arg) {
    static const char* const ops[] = {
        "+", "&", "//", "<<", "@", "*", "%", "|", "**", ">>", "-", "/",
        "^", "+=", "&=", "//=", "<<=", "@=", "*=", "%=", "|=", "**=",
        ">>=", "-=", "/=", "^="};
    if (arg == 26) return "subscript";
    return (arg >= 0 && arg < 27) ? ops[arg] : "?";
}

bool isJumpOp(const std::string& op) {
    return op == "JUMP_FORWARD" || op == "JUMP_BACKWARD"
        || op == "JUMP_BACKWARD_NO_INTERRUPT"
        || op == "POP_JUMP_IF_FALSE" || op == "POP_JUMP_IF_TRUE"
        || op == "POP_JUMP_IF_NONE" || op == "POP_JUMP_IF_NOT_NONE"
        || op == "JUMP_IF_TRUE_OR_POP" || op == "JUMP_IF_FALSE_OR_POP"
        || op == "FOR_ITER" || op == "SEND" || op == "JUMP_IF_NOT_EXC_MATCH";
}

static long jumpTarget(const std::string& op, int off, long argint, int minor, int cw) {
    if (minor <= 10) return argint;
    long base = off + 2 + 2L * cw;
    if (op == "SEND") base = off + 2;
    if (op == "JUMP_BACKWARD" || op == "JUMP_BACKWARD_NO_INTERRUPT") return base - argint * 2;
    if (minor == 11 && op != "JUMP_FORWARD" && op != "FOR_ITER") return argint;
    return base + argint * 2;
}

static std::string varName(const PyCode& co, long q) {
    return q < (long)co.varnames.size() ? co.varnames[(size_t)q] : std::string("?");
}

static std::string derefName(const PyCode& co, long vi, int minor) {
    if (minor >= 11) {
        if (vi >= 0 && vi < (long)co.localsplus.size()) return co.localsplus[(size_t)vi];
        if (vi < (long)co.varnames.size()) return co.varnames[(size_t)vi];
        long c2 = vi - (long)co.varnames.size();
        if (c2 < (long)co.cellvars.size()) return co.cellvars[(size_t)c2];
        long f = c2 - (long)co.cellvars.size();
        return (f >= 0 && f < (long)co.freevars.size()) ? co.freevars[(size_t)f] : std::string();
    }
    if (vi < (long)co.cellvars.size()) return co.cellvars[(size_t)vi];
    long f = vi - (long)co.cellvars.size();
    return (f >= 0 && f < (long)co.freevars.size()) ? co.freevars[(size_t)f] : std::string();
}

std::vector<Ins> decodeInsns(const std::shared_ptr<PyCode>& co, int minor) {
    std::vector<Ins> out;
    const OpVer* v = opverFor(minor);
    if (!v) return out;
    const auto& code = co->bytecode;
    const size_t n = code.size();
    int extAcc = 0;
    size_t i = 0;
    while (i < n) {
        int opb = code[i];
        int argb = (i + 1 < n) ? code[i + 1] : 0;
        const char* nm = opName(*v, opb);
        if (strcmp(nm, "EXTENDED_ARG") == 0) {
            Ins e;
            e.off = (int)i;
            e.op = nm;
            e.arg = argb;
            e.argint = argb;
            char buf[32];
            snprintf(buf, sizeof(buf), "%d", argb);
            e.argrepr = buf;
            out.push_back(e);
            extAcc = (extAcc << 8) | argb;
            i += 2;
            continue;
        }
        Ins x;
        x.off = (int)i;
        x.op = nm;
        x.arg = (extAcc << 8) | argb;
        x.argint = x.arg;
        extAcc = 0;
        int cw = cacheEntries(*v, nm);
        size_t nxt = i + 2 + (size_t)(2 * cw);
        const std::string& op = x.op;
        long ai = x.argint;
        if (op == "KW_NAMES") {
            if (ai >= 0 && ai < (long)co->consts.size()) x.constval = co->consts[(size_t)ai];
        } else if (op == "LOAD_CONST" || op == "RETURN_CONST" || op == "LOAD_SMALL_INT"
                || op == "LOAD_CONST_IMMORTAL" || op == "LOAD_CONST_MORTAL") {
            if (op == "LOAD_SMALL_INT") x.constval = Value::makeInt(ai);
            else if (ai >= 0 && ai < (long)co->consts.size()) x.constval = co->consts[(size_t)ai];
        } else if (op == "LOAD_NAME" || op == "STORE_NAME" || op == "DELETE_NAME"
                || op == "LOAD_GLOBAL" || op == "STORE_GLOBAL" || op == "DELETE_GLOBAL"
                || op == "LOAD_ATTR" || op == "STORE_ATTR" || op == "DELETE_ATTR" || op == "LOAD_SUPER_ATTR"
                || op == "IMPORT_NAME" || op == "IMPORT_FROM" || op == "LOAD_FROM_DICT_OR_GLOBALS"
                || op == "LOAD_COMMON_CONSTANT") {
            long ni = ai;
            if ((op == "LOAD_GLOBAL" || op == "LOAD_ATTR") && minor >= 12) ni >>= 1;
            if (op == "LOAD_SUPER_ATTR" && minor >= 12) ni >>= 2;
            if (ni >= 0 && ni < (long)co->names.size()) x.nameval = co->names[(size_t)ni];
        } else if (op == "LOAD_FAST" || op == "STORE_FAST" || op == "DELETE_FAST"
                || op == "LOAD_FAST_CHECK" || op == "LOAD_FAST_BORROW"
                || op == "LOAD_FAST_AND_CLEAR" || op == "STORE_FAST_MAYBE_NULL"
                || op == "LOAD_FAST_LOAD_FAST" || op == "LOAD_FAST_BORROW_LOAD_FAST_BORROW"
                || op == "STORE_FAST_STORE_FAST" || op == "STORE_FAST_LOAD_FAST") {
            bool dual = op == "LOAD_FAST_LOAD_FAST" || op == "LOAD_FAST_BORROW_LOAD_FAST_BORROW"
                || op == "STORE_FAST_STORE_FAST" || op == "STORE_FAST_LOAD_FAST";
            x.nameval = dual ? varName(*co, ai >> 4) + "," + varName(*co, ai & 15) : varName(*co, ai);
        } else if (op == "LOAD_DEREF" || op == "STORE_DEREF" || op == "DELETE_DEREF"
                || op == "LOAD_CLOSURE" || op == "MAKE_CELL" || op == "LOAD_FROM_DICT_OR_DEREF") {
            if (op == "LOAD_FROM_DICT_OR_DEREF") ai >>= 1;
            x.nameval = derefName(*co, ai, minor);
        } else if (op == "COMPARE_OP") {
            x.nameval = compareStr((int)(minor >= 13 ? ai >> 5 : (minor == 12 ? ai >> 4 : ai)));
        } else if (op == "BINARY_OP") {
            x.nameval = binopStr((int)ai);
        } else if (op == "CONTAINS_OP") {
            x.nameval = (ai & 1) ? "not in" : "in";
        } else if (op == "IS_OP") {
            x.nameval = (ai & 1) ? "is not" : "is";
        }
        x.argrepr = argreprFor(x, *co, minor);
        if (isJumpOp(op)) {
            x.target = jumpTarget(op, x.off, ai, minor, cw);
            x.hasTarget = true;
        }
        if (op == "FOR_ITER" && minor <= 10) {
            x.target = ai;
            x.hasTarget = true;
        }
        out.push_back(x);
        i = nxt;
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
