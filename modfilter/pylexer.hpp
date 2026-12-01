#pragma once

#include <string>
#include <vector>

namespace unmeo {

enum TokKind {
    TokEnd = 0,
    TokName,
    TokInt,
    TokFloat,
    TokStr,
    TokBytes,
    TokOp,
    TokNewline,
    TokIndent,
    TokDedent,
    TokErr
};

struct Tok {
    TokKind kind;
    std::string text;
    std::string val;
    int line;
    int col;
    size_t pos;
    size_t endpos;

    Tok();
    Tok(TokKind k, const std::string& t, const std::string& v, int ln, int c);
};

class Lexer {
public:
    explicit Lexer(const std::string& src);
    std::vector<Tok> run();
    bool failed;
    const std::string& source() const;

private:
    std::string src_;
    size_t pos_;
    int line_;
    std::vector<int> indents_;
    std::vector<Tok> toks_;
    int depth_;

    int peekCh(size_t ahead);
    bool startsIdentifier(char c);
    bool continuesIdentifier(char c);
    void emit(TokKind k, const std::string& t, const std::string& v, int ln, int c, size_t p, size_t e);
    bool lineIsBlank(size_t p);
    void skipToEndOfLine();
    void handleIndent();
    void lexString(char q, TokKind kind, size_t start);
    bool isNumChar(char c, char prev);
    void lexNumber();
    void lexOperator();
    bool isStrPrefix(const std::string& t);
};

std::string pyJoin(const std::vector<std::string>& parts, const std::string& sep);

}
