#include "pyparse.hpp"
#include <stdexcept>

namespace unmeo {

Node::Node(NodeKind k) : kind(k), isStore(false), level(0), s0(0), s1(0) {}

namespace {

struct ParseError : std::runtime_error {
    explicit ParseError(const std::string& m) : std::runtime_error(m) {}
};

class Parser {
public:
    Parser(const std::vector<Tok>& toks, const std::string& src) : t_(toks), src_(src), p_(0) {}

    NodePtr parseModule() {
        NodePtr m = std::make_shared<Node>(NModule);
        skipNewlines();
        while (!at(TokEnd)) {
            if (at(TokIndent)) fail("unexpected indent");
            NodePtr s = parseStatement();
            m->body.push_back(s);
            skipNewlines();
        }
        return m;
    }

private:
    const std::vector<Tok>& t_;
    const std::string& src_;
    size_t p_;

    const Tok& cur() const { return t_[p_]; }
    bool at(TokKind k) const { return cur().kind == k; }
    bool atOp(const char* o) const { return cur().kind == TokOp && cur().text == o; }
    bool atName(const char* n) const { return cur().kind == TokName && cur().text == n; }
    const Tok& peek(size_t a) const { return p_ + a < t_.size() ? t_[p_ + a] : t_.back(); }
    bool peekOp(size_t a, const char* o) const { return peek(a).kind == TokOp && peek(a).text == o; }

    [[noreturn]] void fail(const std::string& m) { throw ParseError(m + " at line " + std::to_string(cur().line)); }

    void advance() { if (p_ + 1 < t_.size()) p_++; }

    bool accept(TokKind k) {
        if (at(k)) {
            advance();
            return true;
        }
        return false;
    }

    bool acceptOp(const char* o) {
        if (atOp(o)) {
            advance();
            return true;
        }
        return false;
    }

    void expect(TokKind k, const char* what) {
        if (!at(k)) fail(std::string("expected ") + what);
        advance();
    }

    void expectOp(const char* o) {
        if (!atOp(o)) fail(std::string("expected '") + o + "'");
        advance();
    }

    void expectName(const char* n) {
        if (!atName(n)) fail(std::string("expected ") + n);
        advance();
    }

    void skipNewlines() {
        while (at(TokNewline)) advance();
    }

    void setSpan(NodePtr& n, size_t a, size_t b) {
        n->s0 = t_[a].pos;
        n->s1 = t_[b].endpos;
    }

    void startSpan(NodePtr& n) { n->s0 = cur().pos; }

    void endSpan(NodePtr& n) {
        n->s1 = p_ == 0 ? cur().endpos : t_[p_ - 1].endpos;
        if (n->s1 >= n->s0) n->text = src_.substr(n->s0, n->s1 - n->s0);
    }

    std::vector<NodePtr> parseSuite(const char* what) {
        std::vector<NodePtr> out;
        if (at(TokNewline)) {
            advance();
            if (!at(TokIndent)) fail(std::string("expected indented block after ") + what);
            advance();
            skipNewlines();
            while (!at(TokDedent) && !at(TokEnd)) {
                out.push_back(parseStatement());
                skipNewlines();
            }
            accept(TokDedent);
        } else {
            while (!at(TokNewline) && !at(TokEnd) && !at(TokDedent)) {
                out.push_back(parseStatement());
                if (!acceptOp(";")) break;
                if (at(TokNewline) || at(TokEnd)) break;
            }
            expect(TokNewline, "newline");
        }
        if (out.empty()) out.push_back(std::make_shared<Node>(NPass));
        return out;
    }

    NodePtr parseStatement() {
        if (atName("def")) return parseFuncDef(false);
        if (atName("class")) return parseClassDef();
        if (atName("if")) return parseIf();
        if (atName("while")) return parseWhile();
        if (atName("for")) return parseFor(false);
        if (atName("try")) return parseTry();
        if (atName("with")) return parseWith(false);
        if (atName("async")) {
            advance();
            if (atName("def")) return parseFuncDef(true);
            if (atName("for")) return parseFor(true);
            if (atName("with")) return parseWith(true);
            fail("bad async");
        }
        if (atName("return")) {
            NodePtr n = std::make_shared<Node>(NReturn);
            startSpan(n);
            advance();
            if (!at(TokNewline) && !atOp(";") && !at(TokEnd)) n->value = parseExprList(false);
            endSpan(n);
            return n;
        }
        if (atName("pass")) {
            NodePtr n = std::make_shared<Node>(NPass);
            startSpan(n);
            advance();
            endSpan(n);
            return n;
        }
        if (atName("break")) {
            NodePtr n = std::make_shared<Node>(NBreak);
            startSpan(n);
            advance();
            endSpan(n);
            return n;
        }
        if (atName("continue")) {
            NodePtr n = std::make_shared<Node>(NContinue);
            startSpan(n);
            advance();
            endSpan(n);
            return n;
        }
        if (atName("raise")) {
            NodePtr n = std::make_shared<Node>(NRaise);
            startSpan(n);
            advance();
            if (!at(TokNewline) && !atOp(";")) n->exc = n->value = parseExpr();
            endSpan(n);
            return n;
        }
        if (atName("import")) return parseImport();
        if (atName("from")) return parseImportFrom();
        if (atName("global") || atName("nonlocal")) {
            NodeKind k = atName("global") ? NGlobal : NNonlocal;
            NodePtr n = std::make_shared<Node>(k);
            startSpan(n);
            advance();
            while (at(TokName)) {
                NodePtr a = std::make_shared<Node>(NName);
                a->name = cur().text;
                n->names.push_back(a);
                advance();
                if (!acceptOp(",")) break;
            }
            endSpan(n);
            return n;
        }
        if (atName("assert")) {
            NodePtr n = std::make_shared<Node>(NAssert);
            startSpan(n);
            advance();
            n->test = parseExpr();
            endSpan(n);
            return n;
        }
        if (atName("del")) {
            NodePtr n = std::make_shared<Node>(NDelete);
            startSpan(n);
            advance();
            n->target = parseExpr();
            endSpan(n);
            return n;
        }
        if (atName("match")) {
            NodePtr n = std::make_shared<Node>(NMatch);
            startSpan(n);
            advance();
            n->subject = n->test = parseExpr();
            expect(TokNewline, "newline");
            if (!at(TokIndent)) fail("expected match cases");
            advance();
            skipNewlines();
            while (atName("case")) {
                std::vector<NodePtr> cs = parseSuite("case");
                for (auto& c : cs) n->body.push_back(c);
                skipNewlines();
            }
            accept(TokDedent);
            endSpan(n);
            return n;
        }
        return parseAssignOrExpr();
    }

    NodePtr parseAssignOrExpr() {
        size_t a = p_;
        NodePtr lhs = parseExprList(true);
        if (atOp("=")) {
            NodePtr n = std::make_shared<Node>(NAssign);
            n->s0 = t_[a].pos;
            n->targets.push_back(lhs);
            setStore(lhs);
            while (acceptOp("=")) {
                NodePtr v = parseExprList(true);
                if (atOp("=")) {
                    n->targets.push_back(v);
                    setStore(v);
                } else {
                    n->value = v;
                    break;
                }
            }
            if (!n->value) n->value = std::make_shared<Node>(NUnknown);
            endSpan(n);
            return n;
        }
        static const char* augs[] = {"+=", "-=", "*=", "/=", "//=", "%=", "@=", "&=", "|=", "^=", ">>=", "<<=", "**=", nullptr};
        for (int k = 0; augs[k]; k++) {
            if (atOp(augs[k])) {
                NodePtr n = std::make_shared<Node>(NAugAssign);
                n->s0 = t_[a].pos;
                n->target = lhs;
                n->op = augs[k];
                setStore(lhs);
                advance();
                n->value = parseExprList(true);
                endSpan(n);
                return n;
            }
        }
        if (atOp(":") && (lhs->kind == NName || lhs->kind == NAttribute || lhs->kind == NSubscript)) {
            NodePtr n = std::make_shared<Node>(NAnnAssign);
            n->s0 = t_[a].pos;
            n->target = lhs;
            advance();
            n->annotation = parseExpr();
            if (acceptOp("=")) {
                n->value = parseExprList(true);
                n->isStore = true;
            }
            endSpan(n);
            return n;
        }
        NodePtr n = std::make_shared<Node>(NExpr);
        n->s0 = t_[a].pos;
        n->value = lhs;
        endSpan(n);
        return n;
    }

    NodePtr parseFuncDef(bool isAsync) {
        NodePtr n = std::make_shared<Node>(isAsync ? NAsyncFunctionDef : NFunctionDef);
        startSpan(n);
        advance();
        if (!at(TokName)) fail("expected function name");
        n->name = cur().text;
        advance();
        if (atOp("(")) n->args.push_back(parseParenArgs());
        if (atOp("->")) {
            advance();
            n->returns = parseExpr();
        }
        if (acceptOp(":")) {
            std::vector<NodePtr> b = parseSuite("def");
            n->body = b;
        } else fail("expected ':' after def");
        endSpan(n);
        return n;
    }

    NodePtr parseClassDef() {
        NodePtr n = std::make_shared<Node>(NClassDef);
        startSpan(n);
        advance();
        if (!at(TokName)) fail("expected class name");
        n->name = cur().text;
        advance();
        if (atOp("(")) n->args.push_back(parseCallArgs());
        if (acceptOp(":")) {
            n->body = parseSuite("class");
        } else fail("expected ':' after class");
        endSpan(n);
        return n;
    }

    NodePtr parseIf() {
        NodePtr root = std::make_shared<Node>(NIf);
        startSpan(root);
        advance();
        root->test = parseExpr();
        expectOp(":");
        root->body = parseSuite("if");
        NodePtr n = root;
        skipNewlines();
        while (atName("elif")) {
            NodePtr e = std::make_shared<Node>(NIf);
            startSpan(e);
            advance();
            e->test = parseExpr();
            expectOp(":");
            e->body = parseSuite("elif");
            n->orelse = {e};
            n = e;
            skipNewlines();
        }
        if (atName("else")) {
            advance();
            expectOp(":");
            n->orelse = parseSuite("else");
        }
        endSpan(n);
        root->s1 = n->s1;
        return root;
    }

    NodePtr parseWhile() {
        NodePtr n = std::make_shared<Node>(NWhile);
        startSpan(n);
        advance();
        n->test = parseExpr();
        expectOp(":");
        n->body = parseSuite("while");
        skipNewlines();
        if (atName("else")) {
            advance();
            expectOp(":");
            n->orelse = parseSuite("else");
        }
        endSpan(n);
        return n;
    }

    NodePtr parseFor(bool isAsync) {
        NodePtr n = std::make_shared<Node>(isAsync ? NAsyncFor : NFor);
        startSpan(n);
        advance();
        n->target = parseTargetList();
        expectName("in");
        n->iter = parseExprList(false);
        expectOp(":");
        n->body = parseSuite("for");
        skipNewlines();
        if (atName("else")) {
            advance();
            expectOp(":");
            n->orelse = parseSuite("else");
        }
        endSpan(n);
        return n;
    }

    NodePtr parseTry() {
        NodePtr n = std::make_shared<Node>(NTry);
        startSpan(n);
        advance();
        if (acceptOp("*")) n->kind = NTryStar;
        expectOp(":");
        n->body = parseSuite("try");
        skipNewlines();
        while (atName("except")) {
            NodePtr h = std::make_shared<Node>(NExceptHandler);
            startSpan(h);
            advance();
            if (acceptOp("*")) n->kind = NTryStar;
            if (!atOp(":")) {
                h->type = h->value = parseExpr();
                if (atName("as")) {
                    advance();
                    if (!at(TokName)) fail("expected name after as");
                    NodePtr nm = std::make_shared<Node>(NName);
                    nm->name = cur().text;
                    nm->isStore = true;
                    h->name = cur().text;
                    h->names.push_back(nm);
                    advance();
                }
            }
            expectOp(":");
            h->body = parseSuite("except");
            endSpan(h);
            n->handlers.push_back(h);
            skipNewlines();
        }
        if (atName("else")) {
            advance();
            expectOp(":");
            n->orelse = parseSuite("else");
            skipNewlines();
        }
        if (atName("finally")) {
            advance();
            expectOp(":");
            n->finalbody = parseSuite("finally");
        }
        if (n->handlers.empty() && n->finalbody.empty()) fail("try without except/finally");
        endSpan(n);
        return n;
    }

    NodePtr parseWith(bool isAsync) {
        NodePtr n = std::make_shared<Node>(NWith);
        startSpan(n);
        if (isAsync) advance();
        advance();
        do {
            NodePtr item = std::make_shared<Node>(NWith);
            startSpan(item);
            item->contextExpr = item->value = parseExpr();
            if (atName("as")) {
                advance();
                item->optionalVars = item->target = parseTargetSingle();
            }
            n->items.push_back(item);
        } while (acceptOp(","));
        expectOp(":");
        n->body = parseSuite("with");
        endSpan(n);
        return n;
    }

    NodePtr parseImport() {
        NodePtr n = std::make_shared<Node>(NImport);
        startSpan(n);
        advance();
        do {
            NodePtr a = std::make_shared<Node>(NAlias);
            a->name = parseDottedName();
            if (atName("as")) {
                advance();
                if (!at(TokName)) fail("expected alias");
                a->asname = cur().text;
                advance();
            }
            n->names.push_back(a);
        } while (acceptOp(","));
        endSpan(n);
        return n;
    }

    NodePtr parseImportFrom() {
        NodePtr n = std::make_shared<Node>(NImportFrom);
        startSpan(n);
        advance();
        int lvl = 0;
        while (atOp(".") || atOp("...")) {
            lvl += atOp("...") ? 3 : 1;
            advance();
        }
        n->level = lvl;
        if (at(TokName)) n->module = parseDottedName();
        expectName("import");
        if (atOp("(")) advance();
        if (atOp("*")) {
            NodePtr a = std::make_shared<Node>(NAlias);
            a->name = "*";
            n->names.push_back(a);
            advance();
        } else {
            do {
                NodePtr a = std::make_shared<Node>(NAlias);
                if (!at(TokName)) fail("expected import name");
                a->name = cur().text;
                advance();
                if (atName("as")) {
                    advance();
                    if (!at(TokName)) fail("expected alias");
                    a->asname = cur().text;
                    advance();
                }
                n->names.push_back(a);
            } while (acceptOp(","));
        }
        acceptOp(")");
        endSpan(n);
        return n;
    }

    std::string parseDottedName() {
        if (!at(TokName)) fail("expected name");
        std::string s = cur().text;
        advance();
        while (atOp(".")) {
            advance();
            if (!at(TokName)) fail("expected name after dot");
            s += "." + cur().text;
            advance();
        }
        return s;
    }

    NodePtr parseTargetSingle() {
        NodePtr t = parseAtom();
        if (atOp("=") || atOp(":")) fail("bad target");
        setStore(t);
        return t;
    }

    NodePtr parseTargetList() {
        size_t a = p_;
        NodePtr t = parseTargetSingle();
        if (atOp(",")) {
            NodePtr tup = std::make_shared<Node>(NTuple);
            tup->s0 = t_[a].pos;
            tup->elts.push_back(t);
            while (acceptOp(",")) {
                if (atName("in")) break;
                tup->elts.push_back(parseTargetSingle());
            }
            endSpan(tup);
            setStore(tup);
            return tup;
        }
        return t;
    }

    NodePtr parseParenArgs() {
        NodePtr args = std::make_shared<Node>(NArguments);
        args->s0 = cur().pos;
        expectOp("(");
        if (!atOp(")")) {
            do {
                if (atOp("*")) {
                    advance();
                    NodePtr a = std::make_shared<Node>(NArg);
                    a->name = "*";
                    if (at(TokName)) {
                        a->name = "*" + cur().text;
                        advance();
                    }
                    args->args.push_back(a);
                } else if (atOp("**")) {
                    advance();
                    NodePtr a = std::make_shared<Node>(NArg);
                    a->name = "**";
                    if (at(TokName)) {
                        a->name = "**" + cur().text;
                        advance();
                    }
                    args->args.push_back(a);
                } else if (at(TokName) && (peekOp(1, ":") || peekOp(1, "="))) {
                    NodePtr a = std::make_shared<Node>(NArg);
                    a->name = cur().text;
                    advance();
                    if (acceptOp(":")) a->annotation = a->value = parseExpr();
                    if (acceptOp("=")) a->defaultValue = a->slice = parseExpr();
                    args->args.push_back(a);
                } else {
                    NodePtr a = std::make_shared<Node>(NArg);
                    a->name = cur().text;
                    advance();
                    args->args.push_back(a);
                }
            } while (acceptOp(","));
        }
        expectOp(")");
        return args;
    }

    NodePtr parseCallArgs() {
        NodePtr args = std::make_shared<Node>(NArguments);
        args->s0 = cur().pos;
        expectOp("(");
        parseCallArgsRest(args);
        return args;
    }

    void parseCallArgsRest(NodePtr& args) {
        if (!atOp(")")) {
            do {
                if (atOp(")")) break;
                if (atOp("*")) {
                    advance();
                    NodePtr v = parseExpr();
                    NodePtr st = std::make_shared<Node>(NStarred);
                    st->value = v;
                    args->values.push_back(st);
                } else if (atOp("**")) {
                    advance();
                    NodePtr v = parseExpr();
                    NodePtr kw = std::make_shared<Node>(NKeyword);
                    kw->value = v;
                    args->values.push_back(kw);
                } else if (at(TokName) && peekOp(1, "=") && !peekOp(1, "==")) {
                    NodePtr kw = std::make_shared<Node>(NKeyword);
                    kw->name = cur().text;
                    advance();
                    advance();
                    kw->value = parseExpr();
                    args->values.push_back(kw);
                } else {
                    args->values.push_back(parseExpr());
                    if (atName("for")) {
                        NodePtr g = parseCompFor(args->values.back());
                        args->values.back() = g;
                    }
                }
            } while (acceptOp(","));
        }
        expectOp(")");
    }

    NodePtr setStoreRec(NodePtr n) {
        if (!n) return n;
        switch (n->kind) {
            case NName: case NSubscript: case NAttribute: case NStarred:
                n->isStore = true; break;
            case NTuple: case NList:
                n->isStore = true;
                for (auto& e : n->elts) setStoreRec(e);
                break;
            default: break;
        }
        return n;
    }

    void setStore(NodePtr n) { setStoreRec(n); }

    NodePtr parseExprList(bool allowStar) {
        size_t a = p_;
        NodePtr e = allowStar ? parseStarExpr() : parseExpr();
        if (atOp(",")) {
            NodePtr tup = std::make_shared<Node>(NTuple);
            tup->s0 = t_[a].pos;
            tup->elts.push_back(e);
            while (acceptOp(",")) {
                if (isEndOfExpr()) break;
                tup->elts.push_back(allowStar ? parseStarExpr() : parseExpr());
            }
            endSpan(tup);
            return tup;
        }
        return e;
    }

    bool isEndOfExpr() {
        return at(TokNewline) || atOp("=") || atOp(")") || atOp("]") || atOp("}") || atOp(":") || atOp(";") || at(TokEnd) || at(TokDedent)
                || atOp("==") || atOp("!=") || atOp("<=") || atOp(">=") || atOp("+=") || atOp("-=") || atOp("*=") || atOp("/=");
    }

    NodePtr parseStarExpr() {
        if (atOp("*")) {
            advance();
            NodePtr n = std::make_shared<Node>(NStarred);
            n->value = parseExpr();
            return n;
        }
        return parseExpr();
    }

    NodePtr parseExpr() {
        NodePtr e = parseOrTest();
        if (atName("if")) {
            NodePtr n = std::make_shared<Node>(NIfExp);
            n->s0 = e->s0;
            n->body.push_back(e);
            advance();
            n->test = parseOrTest();
            expectName("else");
            n->orelse.push_back(parseExpr());
            endSpan(n);
            return n;
        }
        if (atName("lambda")) return parseLambda();
        return e;
    }

    NodePtr parseLambda() {
        NodePtr n = std::make_shared<Node>(NLambda);
        startSpan(n);
        advance();
        NodePtr savedArgs;
        NodePtr args = std::make_shared<Node>(NArguments);
        args->s0 = cur().pos;
        if (!atOp(":")) {
            do {
                if (atOp("*")) {
                    advance();
                    NodePtr a = std::make_shared<Node>(NArg);
                    a->name = "*";
                    if (at(TokName)) {
                        a->name = "*" + cur().text;
                        advance();
                    }
                    args->args.push_back(a);
                } else if (atOp("**")) {
                    advance();
                    NodePtr a = std::make_shared<Node>(NArg);
                    a->name = "**";
                    if (at(TokName)) {
                        a->name = "**" + cur().text;
                        advance();
                    }
                    args->args.push_back(a);
                } else if (at(TokName) && (peekOp(1, ":") || peekOp(1, "="))) {
                    NodePtr a = std::make_shared<Node>(NArg);
                    a->name = cur().text;
                    advance();
                    if (acceptOp(":")) a->annotation = a->value = parseExpr();
                    if (acceptOp("=")) a->defaultValue = a->slice = parseExpr();
                    args->args.push_back(a);
                } else if (at(TokName)) {
                    NodePtr a = std::make_shared<Node>(NArg);
                    a->name = cur().text;
                    advance();
                    args->args.push_back(a);
                } else fail("bad lambda arg");
            } while (acceptOp(","));
        }
        n->args.push_back(args);
        expectOp(":");
        n->body.push_back(parseExpr());
        endSpan(n);
        return n;
    }

    NodePtr parseOrTest() {
        NodePtr e = parseAndTest();
        while (atName("or")) {
            NodePtr n = std::make_shared<Node>(NBoolOp);
            n->s0 = e->s0;
            n->op = "or";
            n->values.push_back(e);
            advance();
            n->values.push_back(parseAndTest());
            endSpan(n);
            e = n;
        }
        return e;
    }

    NodePtr parseAndTest() {
        NodePtr e = parseNotTest();
        while (atName("and")) {
            NodePtr n = std::make_shared<Node>(NBoolOp);
            n->s0 = e->s0;
            n->op = "and";
            n->values.push_back(e);
            advance();
            n->values.push_back(parseNotTest());
            endSpan(n);
            e = n;
        }
        return e;
    }

    NodePtr parseNotTest() {
        if (atName("not")) {
            NodePtr n = std::make_shared<Node>(NUnaryOp);
            startSpan(n);
            n->op = "not";
            advance();
            n->operand = parseNotTest();
            endSpan(n);
            return n;
        }
        return parseComparison();
    }

    NodePtr parseComparison() {
        NodePtr e = parseBitor();
        std::vector<NodePtr> ops;
        std::vector<NodePtr> cmps;
        for (;;) {
            std::string op;
            if (atOp("<") || atOp(">") || atOp("==") || atOp("!=") || atOp("<=") || atOp(">=")) op = cur().text;
            else if (atName("in") && !(peekOp(1, "="))) op = "in";
            else if (atName("not") && peek(1).kind == TokName && peek(1).text == "in") op = "not in";
            else if (atName("is")) op = peek(1).kind == TokName && peek(1).text == "not" ? "is not" : "is";
            else break;
            advance();
            if (op == "not in" || op == "is not") advance();
            ops.push_back(std::make_shared<Node>(NUnknown));
            ops.back()->op = op;
            cmps.push_back(parseBitor());
        }
        if (ops.empty()) return e;
        NodePtr n = std::make_shared<Node>(NCompare);
        n->s0 = e->s0;
        n->left = e;
        n->ops = ops;
        n->comparators = cmps;
        n->s1 = cmps.back()->s1;
        return n;
    }

    NodePtr parseBitor() {
        NodePtr e = parseBitxor();
        while (atOp("|")) {
            NodePtr n = std::make_shared<Node>(NBinOp);
            n->s0 = e->s0;
            n->left = e;
            n->op = "|";
            advance();
            n->right = parseBitxor();
            endSpan(n);
            e = n;
        }
        return e;
    }

    NodePtr parseBitxor() {
        NodePtr e = parseBitand();
        while (atOp("^")) {
            NodePtr n = std::make_shared<Node>(NBinOp);
            n->s0 = e->s0;
            n->left = e;
            n->op = "^";
            advance();
            n->right = parseBitand();
            endSpan(n);
            e = n;
        }
        return e;
    }

    NodePtr parseBitand() {
        NodePtr e = parseShift();
        while (atOp("&")) {
            NodePtr n = std::make_shared<Node>(NBinOp);
            n->s0 = e->s0;
            n->left = e;
            n->op = "&";
            advance();
            n->right = parseShift();
            endSpan(n);
            e = n;
        }
        return e;
    }

    NodePtr parseShift() {
        NodePtr e = parseArith();
        while (atOp("<<") || atOp(">>")) {
            NodePtr n = std::make_shared<Node>(NBinOp);
            n->s0 = e->s0;
            n->left = e;
            n->op = cur().text;
            advance();
            n->right = parseArith();
            endSpan(n);
            e = n;
        }
        return e;
    }

    NodePtr parseArith() {
        NodePtr e = parseTerm();
        while (atOp("+") || atOp("-")) {
            NodePtr n = std::make_shared<Node>(NBinOp);
            n->s0 = e->s0;
            n->left = e;
            n->op = cur().text;
            advance();
            n->right = parseTerm();
            endSpan(n);
            e = n;
        }
        return e;
    }

    NodePtr parseTerm() {
        NodePtr e = parseFactor();
        while (atOp("*") || atOp("/") || atOp("//") || atOp("%") || atOp("@")) {
            NodePtr n = std::make_shared<Node>(NBinOp);
            n->s0 = e->s0;
            n->left = e;
            n->op = cur().text;
            advance();
            n->right = parseFactor();
            endSpan(n);
            e = n;
        }
        return e;
    }

    NodePtr parseFactor() {
        if (atOp("+") || atOp("-") || atOp("~")) {
            NodePtr n = std::make_shared<Node>(NUnaryOp);
            startSpan(n);
            n->op = cur().text;
            advance();
            n->operand = parseFactor();
            endSpan(n);
            return n;
        }
        return parsePower();
    }

    NodePtr parsePower() {
        NodePtr e = parseAwaitUnary();
        if (atOp("**")) {
            NodePtr n = std::make_shared<Node>(NBinOp);
            n->s0 = e->s0;
            n->left = e;
            n->op = "**";
            advance();
            n->right = parseFactor();
            endSpan(n);
            return n;
        }
        return e;
    }

    NodePtr parseAwaitUnary() {
        if (atName("await")) {
            NodePtr n = std::make_shared<Node>(NAwait);
            startSpan(n);
            advance();
            n->value = parseAwaitUnary();
            endSpan(n);
            return n;
        }
        return parsePostfix();
    }

    NodePtr parsePostfix() {
        NodePtr e = parseAtom();
        for (;;) {
            if (atOp("(")) {
                NodePtr n = std::make_shared<Node>(NCall);
                n->s0 = e->s0;
                n->func = e;
                advance();
                NodePtr args = std::make_shared<Node>(NArguments);
                parseCallArgsRest(args);
                n->args.push_back(args);
                endSpan(n);
                e = n;
            } else if (atOp("[")) {
                advance();
                NodePtr n = std::make_shared<Node>(NSubscript);
                n->s0 = e->s0;
                n->value = e;
                n->slice = parseSubscriptList();
                expectOp("]");
                endSpan(n);
                e = n;
            } else if (atOp(".")) {
                advance();
                if (!at(TokName)) fail("expected attribute name");
                NodePtr n = std::make_shared<Node>(NAttribute);
                n->s0 = e->s0;
                n->value = e;
                n->name = cur().text;
                n->attr = n->name;
                advance();
                endSpan(n);
                e = n;
            } else break;
        }
        return e;
    }

    NodePtr parseSubscriptList() {
        size_t a = p_;
        NodePtr e = parseSubscriptItem();
        if (atOp(",")) {
            NodePtr tup = std::make_shared<Node>(NTuple);
            tup->s0 = t_[a].pos;
            tup->elts.push_back(e);
            while (acceptOp(",")) {
                if (atOp("]")) break;
                tup->elts.push_back(parseSubscriptItem());
            }
            endSpan(tup);
            return tup;
        }
        return e;
    }

    NodePtr parseSubscriptItem() {
        size_t a = p_;
        NodePtr lo;
        bool hasLo = !atOp(":");
        if (hasLo) lo = parseExpr();
        if (atOp(":")) {
            NodePtr s = std::make_shared<Node>(NSlice);
            s->s0 = t_[a].pos;
            s->lower = lo;
            advance();
            if (!atOp(":") && !atOp("]") && !atOp(",")) s->upper = parseExpr();
            if (acceptOp(":")) {
                if (!atOp("]") && !atOp(",")) s->step = parseExpr();
            }
            endSpan(s);
            return s;
        }
        if (!hasLo) fail("bad subscript");
        return lo;
    }

    NodePtr parseAtom() {
        if (at(TokName)) {
            if (atName("lambda")) return parseLambda();
            if (atName("not")) return parseNotTest();
            if (atName("await")) return parseAwaitUnary();
            NodePtr n = std::make_shared<Node>(NName);
            startSpan(n);
            n->name = cur().text;
            advance();
            endSpan(n);
            return n;
        }
        if (at(TokInt) || at(TokStr) || at(TokBytes)) {
            NodePtr n = std::make_shared<Node>(NConstant);
            startSpan(n);
            bool str = at(TokStr) || at(TokBytes);
            std::string txt;
            while (at(TokInt) || at(TokStr) || at(TokBytes)) {
                if (str) {
                    if (!(at(TokStr) || at(TokBytes))) break;
                    if (cur().text.size() > 1 && (cur().text[0] == 'f' || cur().text[0] == 'F')) n->kind = NJoinedStr;
                } else {
                    if (!at(TokInt)) break;
                }
                txt += cur().text;
                n->s1 = cur().endpos;
                advance();
            }
            n->text = txt;
            return n;
        }
        if (atOp("(")) {
            advance();
            if (atOp(")")) {
                NodePtr n = std::make_shared<Node>(NTuple);
                startSpan(n);
                advance();
                endSpan(n);
                return n;
            }
            if (atName("yield")) {
                advance();
                NodePtr n = std::make_shared<Node>(NYield);
                n->s0 = t_[p_ - 1].pos;
                if (!atOp(")")) n->value = parseExpr();
                expectOp(")");
                return n;
            }
            size_t a = p_;
            NodePtr e = parseStarExpr();
            if (atName("for")) {
                e = parseCompFor(e);
                expectOp(")");
                return e;
            }
            if (atOp(",")) {
                NodePtr tup = std::make_shared<Node>(NTuple);
                tup->s0 = t_[a].pos;
                tup->elts.push_back(e);
                while (acceptOp(",")) {
                    if (atOp(")")) break;
                    tup->elts.push_back(parseStarExpr());
                }
                endSpan(tup);
                expectOp(")");
                return tup;
            }
            expectOp(")");
            return e;
        }
        if (atOp("[")) {
            advance();
            NodePtr n = std::make_shared<Node>(NList);
            n->s0 = t_[p_ - 1].pos;
            if (atOp("]")) {
                advance();
                endSpan(n);
                return n;
            }
            NodePtr e = parseStarExpr();
            if (atName("for")) {
                NodePtr g = parseCompFor(e);
                g->kind = NListComp;
                g->s0 = t_[p_ - 1].pos;
                g->s0 = n->s0;
                expectOp("]");
                g->s1 = t_[p_ - 1].endpos;
                return g;
            }
            n->elts.push_back(e);
            while (acceptOp(",")) {
                if (atOp("]")) break;
                n->elts.push_back(parseStarExpr());
            }
            expectOp("]");
            endSpan(n);
            return n;
        }
        if (atOp("{")) {
            advance();
            NodePtr n = std::make_shared<Node>(NDict);
            n->s0 = t_[p_ - 1].pos;
            if (atOp("}")) {
                advance();
                endSpan(n);
                return n;
            }
            if (atOp("**")) {
                advance();
                n->keys.push_back(NodePtr());
                n->values.push_back(parseExpr());
            } else {
                NodePtr k = parseStarExpr();
                if (atName("for")) {
                    NodePtr g = parseCompFor(k);
                    g->kind = NSetComp;
                    g->s0 = n->s0;
                    expectOp("}");
                    g->s1 = t_[p_ - 1].endpos;
                    return g;
                }
                if (!atOp(":")) {
                    n->kind = NSet;
                    n->elts.push_back(k);
                    while (acceptOp(",")) {
                        if (atOp("}")) break;
                        n->elts.push_back(parseStarExpr());
                    }
                    expectOp("}");
                    endSpan(n);
                    return n;
                }
                advance();
                NodePtr v = parseExpr();
                if (atName("for")) {
                    NodePtr g = parseCompFor(k);
                    g->kind = NDictComp;
                    g->key = k;
                    g->value = v;
                    g->s0 = n->s0;
                    expectOp("}");
                    g->s1 = t_[p_ - 1].endpos;
                    return g;
                }
                n->keys.push_back(k);
                n->values.push_back(v);
            }
            while (acceptOp(",")) {
                if (atOp("}")) break;
                if (atOp("**")) {
                    advance();
                    n->keys.push_back(NodePtr());
                    n->values.push_back(parseExpr());
                } else {
                    NodePtr k = parseExpr();
                    expectOp(":");
                    n->keys.push_back(k);
                    n->values.push_back(parseExpr());
                }
            }
            expectOp("}");
            endSpan(n);
            return n;
        }
        if (atName("yield")) {
            NodePtr n = std::make_shared<Node>(NYield);
            startSpan(n);
            advance();
            if (atName("from")) {
                n->kind = NYieldFrom;
                advance();
            }
            if (!isEndOfExpr()) n->value = parseExpr();
            endSpan(n);
            return n;
        }
        fail("unexpected token '" + cur().text + "'");
    }

    NodePtr parseCompFor(NodePtr elt) {
        NodePtr g = std::make_shared<Node>(NGeneratorExp);
        g->elt = elt;
        g->generators = parseCompClauses();
        endSpan(g);
        return g;
    }

    std::vector<NodePtr> parseCompClauses() {
        std::vector<NodePtr> gens;
        while (atName("for") || atName("async")) {
            bool isAsync = false;
            if (atName("async")) {
                isAsync = true;
                advance();
            }
            if (!atName("for")) break;
            advance();
            NodePtr c = std::make_shared<Node>(NComprehension);
            startSpan(c);
            c->target = parseTargetSingle();
            if (atOp(",")) {
                NodePtr tup = std::make_shared<Node>(NTuple);
                tup->s0 = c->target->s0;
                tup->elts.push_back(c->target);
                while (acceptOp(",")) {
                    if (atName("in")) break;
                    tup->elts.push_back(parseTargetSingle());
                }
                setStore(tup);
                c->target = tup;
            }
            expectName("in");
            c->iter = parseOrTest();
            while (atName("if")) {
                advance();
                c->ifs.push_back(parseOrTest());
            }
            gens.push_back(c);
            (void)isAsync;
        }
        return gens;
    }
};

}

void collectChildNodes(const NodePtr& n, std::vector<NodePtr>& out) {
    if (!n) return;
    auto push = [&](const NodePtr& c) { if (c) out.push_back(c); };
    for (auto& b : n->body) push(b);
    for (auto& b : n->orelse) push(b);
    for (auto& b : n->finalbody) push(b);
    for (auto& b : n->handlers) push(b);
    for (auto& a : n->args) push(a);
    for (auto& a : n->values) push(a);
    for (auto& a : n->names) push(a);
    for (auto& a : n->elts) push(a);
    for (auto& k : n->keys) push(k);
    for (auto& g : n->generators) push(g);
    for (auto& c : n->ops) push(c);
    for (auto& c : n->comparators) push(c);
    push(n->target);
    push(n->value);
    push(n->test);
    push(n->iter);
    push(n->left);
    push(n->right);
    push(n->operand);
    push(n->func);
    push(n->slice);
    push(n->comprehension);
    push(n->mod);
    push(n->ctx);
    push(n->elt);
    push(n->key);
    push(n->lower);
    push(n->upper);
    push(n->step);
    push(n->exc);
    push(n->type);
    push(n->subject);
    push(n->contextExpr);
    push(n->optionalVars);
    for (auto& i : n->items) push(i);
    for (auto& t : n->targets) push(t);
    push(n->returns);
    push(n->annotation);
    push(n->defaultValue);
    for (auto& i : n->ifs) push(i);
}

void walkNodes(const NodePtr& n, std::vector<NodePtr>& out) {
    if (!n) return;
    out.push_back(n);
    std::vector<NodePtr> kids;
    collectChildNodes(n, kids);
    for (auto& k : kids) walkNodes(k, out);
}

ParseResult parsePythonModule(const std::string& src) {
    ParseResult r;
    r.ok = false;
    try {
        Lexer lx(src);
        std::vector<Tok> toks = lx.run();
        if (lx.failed) {
            r.error = "lex";
            return r;
        }
        Parser p(toks, src);
        r.root = p.parseModule();
        r.ok = true;
    } catch (const std::exception& e) {
        r.error = e.what();
    }
    return r;
}

std::string nodeSourceText(const NodePtr& n) {
    return n ? n->text : "";
}

static std::string cmpOpName(const std::string& op) {
    if (op == "==") return "Eq";
    if (op == "!=") return "NotEq";
    if (op == "<") return "Lt";
    if (op == "<=") return "LtE";
    if (op == ">") return "Gt";
    if (op == ">=") return "GtE";
    if (op == "is") return "Is";
    if (op == "is not") return "IsNot";
    if (op == "in") return "In";
    return "NotIn";
}

static std::string binOpName(const std::string& op) {
    if (op == "+") return "Add";
    if (op == "-") return "Sub";
    if (op == "*") return "Mult";
    if (op == "/") return "Div";
    if (op == "//") return "FloorDiv";
    if (op == "%") return "Mod";
    if (op == "**") return "Pow";
    if (op == "<<") return "LShift";
    if (op == ">>") return "RShift";
    if (op == "|") return "BitOr";
    if (op == "^") return "BitXor";
    if (op == "&") return "BitAnd";
    return "MatMult";
}

static std::string unOpName(const std::string& op) {
    if (op == "not") return "Not";
    if (op == "-") return "USub";
    if (op == "+") return "UAdd";
    return "Invert";
}

static std::string dumpRec(const NodePtr& n, int depth) {
    if (!n || depth > 60) return "...";
    std::string out;
    auto q = [](const std::string& v) { return "'" + v + "'"; };
    auto lst = [&](const std::vector<NodePtr>& v, int dd) {
        std::string s = "[";
        for (size_t k = 0; k < v.size(); k++) {
            if (k) s += ", ";
            s += dumpRec(v[k], dd + 1);
        }
        return s + "]";
    };
    switch (n->kind) {
        case NName:
            out = "Name(id=" + q(n->name) + ")";
            break;
        case NConstant:
            out = "Constant(value=" + (n->text.empty() ? "None" : n->text) + ")";
            break;
        case NAttribute:
            out = "Attribute(value=" + dumpRec(n->value, depth + 1) + ", attr=" + q(n->attr) + ")";
            break;
        case NSubscript:
            out = "Subscript(value=" + dumpRec(n->value, depth + 1) + ", slice=" + dumpRec(n->slice, depth + 1) + ")";
            break;
        case NCall: {
            std::string kw = "[";
            bool fk = true;
            for (auto& v : n->args) {
                if (!v || v->kind != NArguments) continue;
                for (auto& a : v->values) {
                    if (!a) continue;
                    if (a->kind == NKeyword) {
                        if (!fk) kw += ", ";
                        fk = false;
                        kw += "keyword(" + (a->name.empty() ? std::string("arg=None") : "arg=" + q(a->name)) + ", value=" + dumpRec(a->value, depth + 1) + ")";
                    }
                }
            }
            kw += "]";
            std::string ar = "[";
            fk = true;
            for (auto& v : n->args) {
                if (!v || v->kind != NArguments) continue;
                for (auto& a : v->values) {
                    if (!a || a->kind == NKeyword) continue;
                    if (!fk) ar += ", ";
                    fk = false;
                    ar += dumpRec(a, depth + 1);
                }
            }
            ar += "]";
            out = "Call(func=" + dumpRec(n->func, depth + 1) + ", args=" + ar + ", keywords=" + kw + ")";
            break;
        }
        case NCompare:
            out = "Compare(left=" + dumpRec(n->left, depth + 1) + ", ops=[";
            for (size_t k = 0; k < n->ops.size(); k++) {
                if (k) out += ", ";
                out += cmpOpName(n->ops[k]->op) + "()";
            }
            out += "], comparators=" + lst(n->comparators, depth) + ")";
            break;
        case NBinOp:
            out = "BinOp(left=" + dumpRec(n->left, depth + 1) + ", op=" + binOpName(n->op) + "(), right=" + dumpRec(n->right, depth + 1) + ")";
            break;
        case NBoolOp:
            out = "BoolOp(op=" + (n->op == "and" ? std::string("And") : std::string("Or")) + "(), values=" + lst(n->values, depth) + ")";
            break;
        case NUnaryOp:
            out = "UnaryOp(op=" + unOpName(n->op) + "(), operand=" + dumpRec(n->operand, depth + 1) + ")";
            break;
        case NIfExp:
            out = "IfExp(test=" + dumpRec(n->test, depth + 1) + ", body=" + dumpRec(n->body.empty() ? nullptr : n->body[0], depth + 1)
                    + ", orelse=" + dumpRec(n->orelse.empty() ? nullptr : n->orelse[0], depth + 1) + ")";
            break;
        case NTuple: case NList: case NSet:
            out = std::string(n->kind == NTuple ? "Tuple" : n->kind == NList ? "List" : "Set") + "(elts=" + lst(n->elts, depth) + ")";
            break;
        case NDict: {
            out = "Dict(keys=[";
            for (size_t k = 0; k < n->keys.size(); k++) {
                if (k) out += ", ";
                out += dumpRec(n->keys[k], depth + 1);
            }
            out += "], values=" + lst(n->values, depth) + ")";
            break;
        }
        case NStarred:
            out = "Starred(value=" + dumpRec(n->value, depth + 1) + ")";
            break;
        case NLambda:
            out = "Lambda(args=arguments(...), body=" + dumpRec(n->body.empty() ? nullptr : n->body[0], depth + 1) + ")";
            break;
        case NSlice:
            out = "Slice(lower=" + dumpRec(n->lower, depth + 1) + ", upper=" + dumpRec(n->upper, depth + 1) + ", step=" + dumpRec(n->step, depth + 1) + ")";
            break;
        default: {
            static const char* names[] = {"Module", "FunctionDef", "AsyncFunctionDef", "ClassDef", "Lambda", "Assign", "AugAssign", "AnnAssign", "If", "For", "AsyncFor", "While", "Try", "TryStar", "With", "Import", "ImportFrom", "Expr", "Return", "Pass", "Break", "Continue", "Raise", "Global", "Nonlocal", "Delete", "Assert", "Yield", "YieldFrom", "Await", "Call", "Name", "Attribute", "Subscript", "BinOp", "UnaryOp", "BoolOp", "Compare", "IfExp", "Tuple", "List", "Set", "Dict", "Starred", "Slice", "comprehension", "ListComp", "SetComp", "DictComp", "GeneratorExp", "JoinedStr", "FormattedValue", "Constant", "arguments", "arg", "keyword", "alias", "ExceptHandler", "Match", "Unknown"};
            int k = (int)n->kind;
            out = k >= 0 && k < (int)(sizeof(names) / sizeof(names[0])) ? names[k] : "Node";
            out += "(";
            bool first = true;
            std::vector<NodePtr> kids;
            collectChildNodes(n, kids);
            for (auto& c : kids) {
                if (!c) continue;
                if (!first) out += ", ";
                first = false;
                out += dumpRec(c, depth + 1);
            }
            out += ")";
            break;
        }
    }
    return out;
}

std::string nodeDumpText(const NodePtr& n) {
    return dumpRec(n, 0);
}

}
