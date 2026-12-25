#include "Json.h"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace daw::json {
namespace {

struct Parser {
    const char* p;
    const char* end;
    std::string* error;

    bool fail(const char* msg) {
        if (error && error->empty()) *error = msg;
        return false;
    }
    void skipWs() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    }
    bool consume(char c) {
        skipWs();
        if (p < end && *p == c) { ++p; return true; }
        return false;
    }
    bool literal(const char* lit) {
        size_t n = std::string(lit).size();
        if ((size_t)(end - p) >= n && std::string(p, p + n) == lit) { p += n; return true; }
        return false;
    }
    static void appendUtf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) {
            out += (char)cp;
        } else if (cp < 0x800) {
            out += (char)(0xC0 | (cp >> 6));
            out += (char)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += (char)(0xE0 | (cp >> 12));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        } else {
            out += (char)(0xF0 | (cp >> 18));
            out += (char)(0x80 | ((cp >> 12) & 0x3F));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        }
    }
    bool hex4(uint32_t& out) {
        if (end - p < 4) return fail("bad \\u escape");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            char c = *p++;
            out <<= 4;
            if (c >= '0' && c <= '9') out += (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') out += (uint32_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out += (uint32_t)(c - 'A' + 10);
            else return fail("bad \\u escape");
        }
        return true;
    }
    bool parseString(std::string& out) {
        if (p >= end || *p != '"') return fail("expected string");
        ++p;
        out.clear();
        while (p < end) {
            char c = *p++;
            if (c == '"') return true;
            if (c == '\\') {
                if (p >= end) break;
                char e = *p++;
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        uint32_t cp;
                        if (!hex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && end - p >= 6 &&
                            p[0] == '\\' && p[1] == 'u') {
                            const char* save = p;
                            p += 2;
                            uint32_t lo;
                            if (hex4(lo) && lo >= 0xDC00 && lo <= 0xDFFF)
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            else
                                p = save;
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: return fail("bad escape");
                }
            } else {
                out += c;
            }
        }
        return fail("unterminated string");
    }
    bool parseValue(Value& out, int depth) {
        if (depth > 64) return fail("nesting too deep");
        skipWs();
        if (p >= end) return fail("unexpected end");
        char c = *p;
        if (c == '{') {
            ++p;
            out = Value::makeObject();
            if (consume('}')) return true;
            while (true) {
                skipWs();
                std::string key;
                if (!parseString(key)) return false;
                if (!consume(':')) return fail("expected ':'");
                Value v;
                if (!parseValue(v, depth + 1)) return false;
                out.set(key, std::move(v));
                if (consume('}')) return true;
                if (!consume(',')) return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            ++p;
            out = Value::makeArray();
            if (consume(']')) return true;
            while (true) {
                Value v;
                if (!parseValue(v, depth + 1)) return false;
                out.push(std::move(v));
                if (consume(']')) return true;
                if (!consume(',')) return fail("expected ',' or ']'");
            }
        }
        if (c == '"') {
            std::string s;
            if (!parseString(s)) return false;
            out = Value(std::move(s));
            return true;
        }
        if (literal("true")) { out = Value(true); return true; }
        if (literal("false")) { out = Value(false); return true; }
        if (literal("null")) { out = Value(); return true; }
        // Number
        const char* start = p;
        if (p < end && *p == '-') ++p;
        bool any = false;
        while (p < end && (std::isdigit((unsigned char)*p) || *p == '.' ||
                           *p == 'e' || *p == 'E' || *p == '+' || *p == '-')) {
            if (std::isdigit((unsigned char)*p)) any = true;
            ++p;
        }
        if (!any) return fail("bad value");
        out = Value(std::strtod(std::string(start, p).c_str(), nullptr));
        return true;
    }
};

void writeString(const std::string& s, std::string& out) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += (char)c; // UTF-8 passes through
                }
        }
    }
    out += '"';
}

void writeValue(const Value& v, std::string& out) {
    switch (v.type) {
        case Value::Type::Null: out += "null"; break;
        case Value::Type::Bool: out += v.boolean ? "true" : "false"; break;
        case Value::Type::Number: {
            if (!std::isfinite(v.number)) { out += "null"; break; }
            char buf[40];
            if (v.number == std::floor(v.number) && std::abs(v.number) < 1e15)
                std::snprintf(buf, sizeof buf, "%.0f", v.number);
            else
                std::snprintf(buf, sizeof buf, "%.10g", v.number);
            out += buf;
            break;
        }
        case Value::Type::String: writeString(v.str, out); break;
        case Value::Type::Array: {
            out += '[';
            bool first = true;
            for (auto& e : v.array) {
                if (!first) out += ',';
                first = false;
                writeValue(e, out);
            }
            out += ']';
            break;
        }
        case Value::Type::Object: {
            out += '{';
            bool first = true;
            for (auto& kv : v.object) {
                if (!first) out += ',';
                first = false;
                writeString(kv.first, out);
                out += ':';
                writeValue(kv.second, out);
            }
            out += '}';
            break;
        }
    }
}

} // namespace

bool parse(const std::string& input, Value& out, std::string* error) {
    Parser parser{input.data(), input.data() + input.size(), error};
    if (!parser.parseValue(out, 0)) return false;
    parser.skipWs();
    if (parser.p != parser.end) {
        if (error && error->empty()) *error = "trailing characters";
        return false;
    }
    return true;
}

std::string stringify(const Value& v) {
    std::string out;
    writeValue(v, out);
    return out;
}

} // namespace daw::json
