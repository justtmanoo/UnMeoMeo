#include "modfilterinternal.hpp"

namespace unmeo {

bool isScopeType(const NodePtr& n) {
    if (!n) return false;
    return n->kind == NFunctionDef || n->kind == NAsyncFunctionDef || n->kind == NLambda || n->kind == NClassDef;
}

static void addArgNames(const NodePtr& scope, std::set<std::string>& loc) {
    for (auto& a : scope->args) {
        if (!a || a->kind != NArguments) continue;
        for (auto& p : a->args) {
            if (!p || p->kind != NArg) continue;
            std::string nm = p->name;
            if (!nm.empty() && (nm[0] == '*' || nm[0] == '/')) nm = nm.substr(nm.rfind('*') + 1);
            if (!nm.empty()) loc.insert(nm);
        }
    }
}

static std::set<std::string> collectLocals(const NodePtr& scope) {
    std::set<std::string> loc;
    std::vector<NodePtr> st;
    for (auto& b : scope->body) st.push_back(b);
    std::vector<NodePtr> all;
    for (auto& s : st) walkNodes(s, all);
    for (auto& nd : all) {
        if (nd->kind == NName && nd->isStore) loc.insert(nd->name);
    }
    addArgNames(scope, loc);
    return loc;
}

static void compBound(const NodePtr& nd, std::set<std::string>& bound) {
    std::vector<NodePtr> kids;
    collectChildNodes(nd, kids);
    for (auto& ch : kids) {
        if (!ch) continue;
        if (ch->kind == NFunctionDef || ch->kind == NAsyncFunctionDef || ch->kind == NClassDef || ch->kind == NLambda) continue;
        if (ch->kind == NComprehension) {
            std::vector<NodePtr> tg;
            if (ch->target) walkNodes(ch->target, tg);
            for (auto& t : tg) if (t->kind == NName) bound.insert(t->name);
        }
        compBound(ch, bound);
    }
}

static void topNames(const NodePtr& nd, std::set<std::string>& acc, const std::set<std::string>& bound) {
    std::vector<NodePtr> kids;
    collectChildNodes(nd, kids);
    for (auto& ch : kids) {
        if (!ch) continue;
        if (ch->kind == NFunctionDef || ch->kind == NAsyncFunctionDef || ch->kind == NClassDef || ch->kind == NLambda) continue;
        if (ch->kind == NName && !bound.count(ch->name)) acc.insert(ch->name);
        topNames(ch, acc, bound);
    }
}

bool parseBlockTree(const std::string& txt, NodePtr& root);

void selfReadNames(const std::string& txt, std::set<std::string>& tnames) {
    NodePtr root;
    if (parseBlockTree(txt, root)) {
        std::set<std::string> bound;
        compBound(root, bound);
        topNames(root, tnames, bound);
    } else {
        for (auto& w : splitWords(txt)) tnames.insert(w);
    }
}

ScopeAnalysis analyzeTopNode(const NodePtr& node) {
    ScopeAnalysis r;
    if (!node) return r;
    if (isScopeType(node)) {
        std::set<std::string> loc0 = collectLocals(node);
        std::vector<NodePtr> all;
        walkNodes(node, all);
        for (auto& x : all) {
            if (x->kind == NName && !x->isStore && !loc0.count(x->name)) r.fnloads.insert(x->name);
        }
        r.defs.insert(node->kind == NLambda ? std::string("<lambda>") : node->name);
        return r;
    }
    std::vector<NodePtr> st;
    st.push_back(node);
    while (!st.empty()) {
        NodePtr nd = st.back();
        st.pop_back();
        if (!nd) continue;
        if (isScopeType(nd) && nd != node) {
            std::set<std::string> loc2 = collectLocals(nd);
            std::vector<NodePtr> inner;
            walkNodes(nd, inner);
            for (auto& x : inner) {
                if (x->kind == NName && !x->isStore && !loc2.count(x->name)) r.fnloads.insert(x->name);
            }
            continue;
        }
        if (nd->kind == NName) {
            if (nd->isStore) r.defs.insert(nd->name);
            else r.loads.insert(nd->name);
            continue;
        }
        if (nd->kind == NAlias) {
            std::string nm = nd->asname;
            if (nm.empty()) {
                nm = nd->name;
                size_t d = nm.find('.');
                if (d != std::string::npos) nm = nm.substr(0, d);
            }
            r.defs.insert(nm);
            continue;
        }
        std::vector<NodePtr> kids;
        collectChildNodes(nd, kids);
        for (auto& c : kids) st.push_back(c);
    }
    return r;
}

std::set<std::string> builtinsNames() {
    static const char* names[] = {
        "abs", "aiter", "all", "any", "anext", "ascii", "bin", "bool", "breakpoint", "bytearray", "bytes", "callable",
        "chr", "classmethod", "compile", "complex", "copyright", "credits", "delattr", "dict", "dir", "divmod", "enumerate",
        "eval", "exec", "exit", "filter", "float", "format", "frozenset", "getattr", "globals", "hasattr", "hash", "help",
        "hex", "id", "input", "int", "isinstance", "issubclass", "iter", "len", "license", "list", "locals", "map", "max",
        "memoryview", "min", "next", "object", "oct", "open", "ord", "pow", "print", "property", "quit", "range", "repr",
        "reversed", "round", "set", "setattr", "slice", "sorted", "staticmethod", "str", "sum", "super", "tuple", "type",
        "vars", "zip", "ArithmeticError", "AssertionError", "AttributeError", "BaseException", "BaseExceptionGroup",
        "BlockingIOError", "BrokenPipeError", "BufferError", "BytesWarning", "ChildProcessError", "ConnectionAbortedError",
        "ConnectionError", "ConnectionRefusedError", "ConnectionResetError", "DeprecationWarning", "EOFError", "Ellipsis",
        "EncodingWarning", "EnvironmentError", "Exception", "ExceptionGroup", "False", "FileExistsError",
        "FileNotFoundError", "FloatingPointError", "FutureWarning", "GeneratorExit", "IOError", "ImportError", "ImportWarning",
        "IndentationError", "IndexError", "InterruptedError", "IsADirectoryError", "KeyError", "KeyboardInterrupt",
        "LookupError", "MemoryError", "ModuleNotFoundError", "NameError", "None", "NotADirectoryError", "NotImplemented",
        "NotImplementedError", "OSError", "OverflowError", "PendingDeprecationWarning", "PermissionError",
        "ProcessLookupError", "PythonFinalizationError", "RecursionError", "ReferenceError", "ResourceWarning",
        "RuntimeError", "RuntimeWarning", "StopAsyncIteration", "StopIteration", "SyntaxError", "SyntaxWarning",
        "SystemError", "SystemExit", "TabError", "TimeoutError", "True", "TypeError", "UnboundLocalError",
        "UnicodeDecodeError", "UnicodeEncodeError", "UnicodeError", "UnicodeTranslateError", "UnicodeWarning",
        "UserWarning", "ValueError", "Warning", "WindowsError", "ZeroDivisionError", "_", "__build_class__",
        "__debug__", "__doc__", "__import__", "__loader__", "__name__", "__package__", "__spec__", "__builtins__", nullptr
    };
    std::set<std::string> s;
    for (int k = 0; names[k]; k++) s.insert(names[k]);
    return s;
}

}
