#pragma once

#include "pyvalue.hpp"
#include <vector>

namespace unmeo {

class MarshalReader {
public:
    explicit MarshalReader(const std::vector<unsigned char>& data, bool modern);
    Value load();
    bool ok() const;

private:
    const std::vector<unsigned char>& buf;
    size_t pos;
    bool good;
    bool modern;
    bool curFlag;
    std::vector<Value> refs;

    int readByte();
    long readLong32();
    unsigned long readUleb();
    std::vector<unsigned char> readRaw(size_t n);
    Value readObject();
    Value readCode();
    Value readLong();
    Value readStr(char type);
    Value readTuple(char type);
    void regRef(const Value& v);
    Value refFetch(long idx);
};

Value marshalParse(const std::vector<unsigned char>& raw, bool modern);

}
