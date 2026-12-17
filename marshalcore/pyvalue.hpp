#pragma once

#include <string>
#include <vector>
#include <memory>
#include <cstdint>

namespace unmeo {

struct PyCode;
struct Value;
struct DictVal;

struct Seq {
    char kind;
    std::vector<Value> items;
};

struct Value {
    int tag;
    bool b;
    long long i;
    double d;
    std::string s;
    std::string nameval;
    std::vector<unsigned char> raw;
    std::shared_ptr<Seq> seq;
    std::shared_ptr<Value> recv;
    std::shared_ptr<DictVal> dict;
    std::shared_ptr<PyCode> code;

    Value();
    static Value none();
    static Value makeBool(bool v);
    static Value makeInt(long long v);
    static Value makeFloat(double v);
    static Value makeStr(const std::string& v);
    static Value makeBytes(const std::vector<unsigned char>& v);
    static Value makeSeq(char kind);
    static Value makeDict();
    static Value makeCode(const std::shared_ptr<PyCode>& c);
    bool isNone() const;
    bool isStr() const;
    bool isInt() const;
    bool isSeq() const;
    bool isDict() const;
    bool isCode() const;
    bool truth() const;
    std::string asStr() const;
    long long asInt() const;
};

struct Pair {
    Value first;
    Value second;
};

struct DictVal {
    std::vector<Pair> pairs;
};
std::string pyRepr(const Value& v);
std::string pyEscapeStr(const std::string& s);
bool valEqual(const Value& a, const Value& b);
long long utfLen(const std::string& s);
std::string utfAt(const std::string& s, long long idx);

struct PyCode {
    int argcount;
    int kwonly;
    int flags;
    std::vector<unsigned char> bytecode;
    std::vector<unsigned char> exctable;
    std::vector<Value> consts;
    std::vector<std::string> names;
    std::vector<std::string> varnames;
    std::vector<std::string> freevars;
    std::vector<std::string> cellvars;
    std::vector<std::string> localsplus;
    std::string filename;
    std::string name;
    std::string qualname;
    int minor;

    PyCode();
    int coArgc() const;
    bool coVarargs() const;
    bool coVarkw() const;
};

void walkCodes(const std::shared_ptr<PyCode>& root, std::vector<std::shared_ptr<PyCode>>& out);

}
