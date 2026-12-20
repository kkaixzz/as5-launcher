// Minimal JSON reader (see json_mini.h).
#include "json_mini.h"
#include <stdlib.h>
#include <string.h>

namespace as5 {
namespace json {

const Value* Value::get(const char* key) const {
    if (type != OBJ) return nullptr;
    for (const auto& kv : obj) if (kv.first == key) return &kv.second;
    return nullptr;
}

std::string Value::str(const char* key) const {
    const Value* v = get(key);
    return (v && v->type == STR) ? v->s : std::string();
}

double Value::num(const char* key, double def) const {
    const Value* v = get(key);
    return (v && v->type == NUM) ? v->n : def;
}

namespace {

struct Parser {
    const std::string& t;
    size_t i = 0;
    std::string err;
    explicit Parser(const std::string& text) : t(text) {}

    void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r')) i++; }
    bool fail(const char* m) { if (err.empty()) err = std::string(m) + " at byte " + std::to_string(i); return false; }

    static void utf8(std::string& o, unsigned cp) {
        if (cp < 0x80) o += (char)cp;
        else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
        else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
    }

    bool hex4(unsigned& v) {
        if (i + 4 > t.size()) return fail("short \\u escape");
        v = 0;
        for (int k = 0; k < 4; k++) {
            char h = t[i++];
            v <<= 4;
            if (h >= '0' && h <= '9') v |= (unsigned)(h - '0');
            else if (h >= 'a' && h <= 'f') v |= (unsigned)(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') v |= (unsigned)(h - 'A' + 10);
            else return fail("bad \\u escape");
        }
        return true;
    }

    bool str(std::string& o) {
        o.clear();
        if (i >= t.size() || t[i] != '"') return fail("expected a string");
        i++;
        while (i < t.size()) {
            char c = t[i++];
            if (c == '"') return true;
            if (c != '\\') { o += c; continue; }
            if (i >= t.size()) break;
            char e = t[i++];
            switch (e) {
            case 'n': o += '\n'; break;
            case 'r': o += '\r'; break;
            case 't': o += '\t'; break;
            case 'b': case 'f': break;
            case 'u': {
                unsigned cp;
                if (!hex4(cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= t.size() && t[i] == '\\' && t[i + 1] == 'u') {
                    i += 2;
                    unsigned lo;
                    if (!hex4(lo)) return false;
                    if (lo >= 0xDC00 && lo <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    else cp = '?';
                } else if (cp >= 0xD800 && cp <= 0xDFFF) {
                    cp = '?';
                }
                utf8(o, cp);
                break;
            }
            default: o += e; break;
            }
        }
        return fail("unterminated string");
    }

    bool value(Value& v, int depth) {
        if (depth > 64) return fail("nesting too deep");
        ws();
        if (i >= t.size()) return fail("unexpected end");
        char c = t[i];
        if (c == '{') {
            v.type = Value::OBJ;
            i++;
            ws();
            if (i < t.size() && t[i] == '}') { i++; return true; }
            for (;;) {
                ws();
                std::string k;
                if (!str(k)) return false;
                ws();
                if (i >= t.size() || t[i] != ':') return fail("expected ':'");
                i++;
                v.obj.push_back(std::make_pair(k, Value()));
                if (!value(v.obj.back().second, depth + 1)) return false;
                ws();
                if (i < t.size() && t[i] == ',') { i++; continue; }
                if (i < t.size() && t[i] == '}') { i++; return true; }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            v.type = Value::ARR;
            i++;
            ws();
            if (i < t.size() && t[i] == ']') { i++; return true; }
            for (;;) {
                v.arr.push_back(Value());
                if (!value(v.arr.back(), depth + 1)) return false;
                ws();
                if (i < t.size() && t[i] == ',') { i++; continue; }
                if (i < t.size() && t[i] == ']') { i++; return true; }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') { v.type = Value::STR; return str(v.s); }
        if (t.compare(i, 4, "true") == 0) { v.type = Value::BOOL; v.b = true; i += 4; return true; }
        if (t.compare(i, 5, "false") == 0) { v.type = Value::BOOL; v.b = false; i += 5; return true; }
        if (t.compare(i, 4, "null") == 0) { v.type = Value::NUL; i += 4; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) {
            size_t s = i;
            i++;
            while (i < t.size() && (strchr("0123456789+-.eE", t[i]) != nullptr)) i++;
            std::string num = t.substr(s, i - s);
            char* end = nullptr;
            v.type = Value::NUM;
            v.n = strtod(num.c_str(), &end);
            if (!end || *end != 0) return fail("bad number");
            return true;
        }
        return fail("unexpected character");
    }
};

} // namespace

bool parse(const std::string& text, Value& out, std::string& error) {
    out = Value();
    Parser p(text);
    if (!p.value(out, 0)) { error = p.err; out = Value(); return false; }
    p.ws();
    if (p.i != text.size()) { error = "extra data after the JSON value"; out = Value(); return false; }
    return true;
}

} // namespace json
} // namespace as5
