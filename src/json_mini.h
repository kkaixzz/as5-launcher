#pragma once
// Minimal JSON reader for AS5 (RAWG responses). Plain C++, no console APIs,
// tested on the CI host by tests/library_tests.cpp. Nesting is limited to 64
// levels, so a hostile or broken response can't exhaust the stack.
#include <string>
#include <utility>
#include <vector>

namespace as5 {
namespace json {

struct Value {
    enum Type { NUL, BOOL, NUM, STR, ARR, OBJ };
    Type type = NUL;
    bool b = false;
    double n = 0.0;
    std::string s;
    std::vector<Value> arr;
    std::vector<std::pair<std::string, Value>> obj;

    const Value* get(const char* key) const;              // object member or nullptr
    std::string str(const char* key) const;               // "" unless a string member
    double num(const char* key, double def = 0.0) const;  // def unless a number member
};

bool parse(const std::string& text, Value& out, std::string& error);

} // namespace json
} // namespace as5
