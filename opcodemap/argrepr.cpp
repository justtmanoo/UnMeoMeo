#include "instrdecode.hpp"
#include <cstdio>

namespace unmeo {

static bool opIn(const std::string& op, const char* const* lst, int n) {
    for (int k = 0; k < n; k++) {
        if (op == lst[k]) return true;
    }
    return false;
}

static std::string intArgRepr(long long v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", v);
    return buf;
}

std::string argreprFor(const Ins& x, const PyCode& co, int minor) {
    const std::string& op = x.op;
    static const char* const kNoneOps[] = {"NOP", "POP_TOP", "PUSH_NULL", "RESUME", "CACHE",
        "NOT_TAKEN", "GET_ITER", "POP_EXCEPT", "PUSH_EXC_INFO", "CHECK_EXC_MATCH", "RERAISE",
        "END_FOR", "POP_ITER", "RETURN_VALUE", "MAKE_FUNCTION", "SWAP", "COPY", "TO_BOOL",
        "RETURN_GENERATOR", "CLEANUP_THROW", "WITH_EXCEPT_START", "LOAD_SPECIAL",
        "LIST_TO_TUPLE", "COPY_FREE_VARS", "MAKE_CELL", "SET_FUNCTION_ATTRIBUTE",
        "LOAD_BUILD_CLASS", "UNPACK_SEQUENCE", "UNPACK_EX", "LIST_EXTEND", "LIST_APPEND",
        "SET_UPDATE", "DICT_UPDATE", "DICT_MERGE", "FORMAT_SIMPLE", "CONVERT_VALUE",
        "END_SEND", "SEND", "YIELD_VALUE", "GET_YIELD_FROM_ITER", "LOAD_FAST_AND_CLEAR",
        "STORE_FAST_MAYBE_NULL", "LOAD_FAST_CHECK", "BEFORE_WITH", "BEFORE_ASYNC_WITH",
        "INSTRUMENTED_RETURN_VALUE", "INTERPRETER_EXIT", "INTRINSIC_1_STAR"};
    if (opIn(op, kNoneOps, (int)(sizeof(kNoneOps) / sizeof(kNoneOps[0])))) {
        return "";
    }
    if (op == "LOAD_CONST" || op == "RETURN_CONST" || op == "LOAD_CONST_IMMORTAL"
            || op == "LOAD_CONST_MORTAL") {
        if (x.constval.isCode()) return "<code object " + x.constval.code->name + ">";
        return pyRepr(x.constval);
    }
    if (op == "LOAD_GLOBAL") {
        if (x.argint & 1) return "NULL + " + x.nameval;
        return x.nameval;
    }
    if (op == "LOAD_ATTR") {
        if (x.argint & 1) return "NULL|self + " + x.nameval;
        return x.nameval;
    }
    if (op == "CALL") return intArgRepr(x.argint) + " positional";
    if (op == "LOAD_FAST_LOAD_FAST" || op == "LOAD_FAST_BORROW_LOAD_FAST_BORROW") {
        size_t c = x.nameval.find(',');
        if (c != std::string::npos) return x.nameval.substr(0, c + 1) + " " + x.nameval.substr(c + 1);
    }
    if (op == "LOAD_GLOBAL" || op == "LOAD_NAME" || op == "LOAD_FAST" || op == "LOAD_DEREF"
            || op == "LOAD_FAST_BORROW" || op == "LOAD_CLOSURE" || op == "LOAD_FROM_DICT_OR_GLOBALS"
            || op == "LOAD_FROM_DICT_OR_DEREF" || op == "STORE_NAME" || op == "STORE_GLOBAL"
            || op == "STORE_FAST" || op == "STORE_DEREF" || op == "STORE_ATTR" || op == "LOAD_ATTR"
            || op == "IMPORT_NAME" || op == "IMPORT_FROM" || op == "DELETE_NAME"
            || op == "DELETE_FAST" || op == "DELETE_GLOBAL" || op == "DELETE_ATTR"
            || op == "DELETE_DEREF") {
        return x.nameval;
    }
    if (op == "LOAD_FAST_LOAD_FAST" || op == "LOAD_FAST_BORROW_LOAD_FAST_BORROW"
            || op == "STORE_FAST_STORE_FAST" || op == "STORE_FAST_LOAD_FAST") {
        return x.nameval;
    }
    if (op == "COMPARE_OP") return x.nameval;
    if (op == "BINARY_OP") {
        if (x.argint == 26) return "[]";
        return x.nameval;
    }
    if (op == "IS_OP") return x.nameval;
    if (op == "CONTAINS_OP") return x.nameval;
    if (op == "LOAD_COMMON_CONSTANT") {
        if (x.argint == 0) return "None";
        if (x.argint == 1) return "NotImplemented";
        if (x.argint == 2) return "Ellipsis";
        return intArgRepr(x.argint);
    }
    if (x.hasTarget) {
        return "to " + intArgRepr(x.target);
    }
    static const char* const kIntrin1[] = {
        "INTRINSIC_1_INVALID", "INTRINSIC_PRINT", "INTRINSIC_IMPORT_STAR", "INTRINSIC_STOPITERATION_ERROR",
        "INTRINSIC_ASYNC_GEN_WRAP", "INTRINSIC_UNARY_POSITIVE", "INTRINSIC_LIST_TO_TUPLE", "INTRINSIC_TYPEVAR",
        "INTRINSIC_PARAMSPEC", "INTRINSIC_TYPEVARTUPLE", "INTRINSIC_SUBSCRIPT_GENERIC", "INTRINSIC_TYPEALIAS",
    };
    if (op == "CALL_INTRINSIC_1") {
        if (x.argint >= 0 && x.argint < 12) return kIntrin1[(size_t)x.argint];
    }
    static const char* const kIntrin2[] = {
        "INTRINSIC_2_INVALID", "INTRINSIC_PREP_RERAISE_STAR", "INTRINSIC_TYPEVAR_WITH_BOUND",
        "INTRINSIC_TYPEVAR_WITH_CONSTRAINTS", "INTRINSIC_SET_FUNCTION_TYPE_PARAMS",
    };
    if (op == "CALL_INTRINSIC_2") {
        if (x.argint >= 0 && x.argint < 5) return kIntrin2[(size_t)x.argint];
    }
    if (op == "SWAP") return "TOS <-> TOS1";
    if (op == "RAISE_VARARGS") {
        if (x.argint == 1) return "exception instance";
        if (x.argint == 2) return "exception cause";
        return "";
    }
    return "";
}

}
