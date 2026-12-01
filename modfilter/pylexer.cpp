#include "pylexer.hpp"

namespace unmeo {

Tok::Tok() : kind(TokEnd), line(0), col(0), pos(0), endpos(0) {}

Tok::Tok(TokKind k, const std::string& t, const std::string& v, int ln, int c)
    : kind(k), text(t), val(v), line(ln), col(c), pos(0), endpos(0) {}

Lexer::Lexer(const std::string& src) : failed(false), src_(src), pos_(0), line_(1), depth_(0) {
    indents_.push_back(0);
}

const std::string& Lexer::source() const {
    return src_;
}

int Lexer::peekCh(size_t ahead) {
    size_t p = pos_ + ahead;
    return p < src_.size() ? (unsigned char)src_[p] : -1;
}

bool Lexer::startsIdentifier(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (unsigned char)c >= 0x80;
}

bool Lexer::continuesIdentifier(char c) {
    return startsIdentifier(c) || (c >= '0' && c <= '9');
}

void Lexer::emit(TokKind k, const std::string& t, const std::string& v, int ln, int c, size_t p, size_t e) {
    Tok tk(k, t, v, ln, c);
    tk.pos = p;
    tk.endpos = e;
    toks_.push_back(tk);
}

bool Lexer::lineIsBlank(size_t p) {
    while (p < src_.size() && (src_[p] == ' ' || src_[p] == '\t' || src_[p] == '\f' || src_[p] == '\r')) p++;
    return p >= src_.size() || src_[p] == '\n' || src_[p] == '#';
}

void Lexer::skipToEndOfLine() {
    while (pos_ < src_.size() && src_[pos_] != '\n') pos_++;
}

void Lexer::handleIndent() {
    if (lineIsBlank(pos_)) {
        skipToEndOfLine();
        return;
    }
    int width = 0;
    while (pos_ < src_.size() && (src_[pos_] == ' ' || src_[pos_] == '\t')) {
        width += src_[pos_] == '\t' ? 8 - (width % 8) : 1;
        pos_++;
    }
    int cur = indents_.back();
    if (width > cur) {
        indents_.push_back(width);
        emit(TokIndent, "", "", line_, 0, pos_, pos_);
    } else if (width < cur) {
        while (!indents_.empty() && indents_.back() > width) {
            indents_.pop_back();
            emit(TokDedent, "", "", line_, 0, pos_, pos_);
        }
        if (indents_.empty() || indents_.back() != width) failed = true;
    }
}

void Lexer::lexString(char q, TokKind kind, size_t start) {
    int ln = line_;
    pos_++;
    bool triple = peekCh(0) == q && peekCh(1) == q;
    if (triple) pos_ += 2;
    while (pos_ < src_.size()) {
        char c = src_[pos_];
        if (c == '\\' && pos_ + 1 < src_.size()) {
            if (src_[pos_ + 1] == '\n') line_++;
            pos_ += 2;
            continue;
        }
        if (c == '\n') {
            if (!triple) break;
            line_++;
        }
        if (c == q) {
            if (!triple) {
                pos_++;
                break;
            }
            if (peekCh(1) == q && peekCh(2) == q) {
                pos_ += 3;
                break;
            }
        }
        pos_++;
    }
    emit(kind, src_.substr(start, pos_ - start), "", ln, 0, start, pos_);
}

bool Lexer::isNumChar(char c, char prev) {
    if ((c >= '0' && c <= '9') || c == '.' || c == '_' || c == 'x' || c == 'X' || c == 'o' || c == 'O' || c == 'b' || c == 'B'
            || c == 'j' || c == 'J' || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == 'e' || c == 'E') return true;
    return (c == '+' || c == '-') && (prev == 'e' || prev == 'E');
}

void Lexer::lexNumber() {
    int ln = line_;
    size_t start = pos_;
    while (pos_ < src_.size() && isNumChar(src_[pos_], pos_ > start ? src_[pos_ - 1] : 0)) pos_++;
    std::string t = src_.substr(start, pos_ - start);
    emit(TokInt, t, t, ln, 0, start, pos_);
}

void Lexer::lexOperator() {
    static const char* ops3[] = {"**=", "//=", "<<=", ">>=", "...", nullptr};
    static const char* ops2[] = {"**", "//", "<<", ">>", "<=", ">=", "==", "!=", "->", "+=", "-=", "*=", "/=", "%=", "@=", "&=", "|=", "^=", ":=", nullptr};
    int ln = line_;
    size_t start = pos_;
    for (int k = 0; ops3[k]; k++) {
        if (src_.compare(pos_, 3, ops3[k]) == 0) {
            emit(TokOp, ops3[k], ops3[k], ln, 0, start, start + 3);
            pos_ += 3;
            return;
        }
    }
    for (int k = 0; ops2[k]; k++) {
        if (src_.compare(pos_, 2, ops2[k]) == 0) {
            emit(TokOp, ops2[k], ops2[k], ln, 0, start, start + 2);
            pos_ += 2;
            return;
        }
    }
    std::string t(1, src_[pos_]);
    if (t == "(" || t == "[" || t == "{") depth_++;
    if ((t == ")" || t == "]" || t == "}") && depth_ > 0) depth_--;
    emit(TokOp, t, t, ln, 0, start, start + 1);
    pos_++;
}

bool Lexer::isStrPrefix(const std::string& t) {
    if (t.size() > 2) return false;
    for (char c : t) {
        if (c != 'r' && c != 'R' && c != 'b' && c != 'B' && c != 'f' && c != 'F' && c != 'u' && c != 'U') return false;
    }
    return true;
}

std::vector<Tok> Lexer::run() {
    bool lineStart = true;
    bool needNewline = false;
    while (pos_ < src_.size()) {
        char c = src_[pos_];
        if (c == '\r') {
            pos_++;
            continue;
        }
        if (c == '\n') {
            pos_++;
            line_++;
            if (depth_ == 0 && needNewline) {
                emit(TokNewline, "\n", "\n", line_ - 1, 0, pos_ - 1, pos_);
                needNewline = false;
            }
            lineStart = true;
            continue;
        }
        if (lineStart && depth_ == 0) {
            lineStart = false;
            handleIndent();
            if (pos_ >= src_.size()) break;
            if (src_[pos_] == '\n') continue;
            if (src_[pos_] == '#') {
                skipToEndOfLine();
                continue;
            }
        }
        c = src_[pos_];
        if (c == ' ' || c == '\t' || c == '\f') {
            pos_++;
            continue;
        }
        if (c == '#') {
            skipToEndOfLine();
            continue;
        }
        if (c == '\\' && peekCh(1) == '\n') {
            pos_ += 2;
            line_++;
            continue;
        }
        if (c == '"' || c == '\'') {
            lexString(c, TokStr, pos_);
            needNewline = true;
            continue;
        }
        if ((c >= '0' && c <= '9') || (c == '.' && peekCh(1) >= '0' && peekCh(1) <= '9')) {
            lexNumber();
            needNewline = true;
            continue;
        }
        if (startsIdentifier(c)) {
            size_t start = pos_;
            while (pos_ < src_.size() && continuesIdentifier(src_[pos_])) pos_++;
            std::string t = src_.substr(start, pos_ - start);
            if (pos_ < src_.size() && (src_[pos_] == '"' || src_[pos_] == '\'') && isStrPrefix(t)) {
                char q = src_[pos_];
                bool isBytes = t.find('b') != std::string::npos || t.find('B') != std::string::npos;
                lexString(q, isBytes ? TokBytes : TokStr, start);
            } else {
                emit(TokName, t, t, line_, 0, start, pos_);
            }
            needNewline = true;
            continue;
        }
        lexOperator();
        const std::string& t = toks_.back().text;
        if (t == "(" || t == "[" || t == "{") needNewline = false;
        else if (t == ")" || t == "]" || t == "}") needNewline = true;
    }
    if (needNewline && depth_ == 0) emit(TokNewline, "\n", "\n", line_, 0, pos_, pos_);
    if (depth_ != 0) failed = true;
    while (indents_.size() > 1) {
        indents_.pop_back();
        emit(TokDedent, "", "", line_, 0, pos_, pos_);
    }
    emit(TokEnd, "", "", line_, 0, pos_, pos_);
    return toks_;
}

std::string pyJoin(const std::vector<std::string>& parts, const std::string& sep) {
    std::string out;
    for (size_t k = 0; k < parts.size(); k++) {
        if (k) out += sep;
        out += parts[k];
    }
    return out;
}

}
