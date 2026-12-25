#pragma once
// Minimal JSON value / parser / serializer for the Muse bridge and,
// later, project files. No external dependency, JUCE-free, so the core
// (and its tests) build anywhere. Supports objects, arrays, strings
// (with \u escapes incl. surrogate pairs), numbers, bool, null.
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace daw::json {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    std::vector<Value> array;
    // Insertion-ordered object (small; linear lookup is fine here).
    std::vector<std::pair<std::string, Value>> object;

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : type(Type::Bool), boolean(b) {}
    Value(double n) : type(Type::Number), number(n) {}
    Value(int n) : type(Type::Number), number((double)n) {}
    Value(long long n) : type(Type::Number), number((double)n) {}
    Value(const char* s) : type(Type::String), str(s) {}
    Value(std::string s) : type(Type::String), str(std::move(s)) {}

    static Value makeArray() { Value v; v.type = Type::Array; return v; }
    static Value makeObject() { Value v; v.type = Type::Object; return v; }

    bool isNull() const { return type == Type::Null; }
    bool isBool() const { return type == Type::Bool; }
    bool isNumber() const { return type == Type::Number; }
    bool isString() const { return type == Type::String; }
    bool isArray() const { return type == Type::Array; }
    bool isObject() const { return type == Type::Object; }

    const Value* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        for (auto& kv : object)
            if (kv.first == key) return &kv.second;
        return nullptr;
    }
    void set(const std::string& key, Value v) {
        if (type != Type::Object) { type = Type::Object; object.clear(); }
        for (auto& kv : object)
            if (kv.first == key) { kv.second = std::move(v); return; }
        object.emplace_back(key, std::move(v));
    }
    void push(Value v) {
        if (type != Type::Array) { type = Type::Array; array.clear(); }
        array.push_back(std::move(v));
    }

    // Convenience accessors with fallback.
    double num(const std::string& key, double fallback) const {
        const Value* v = find(key);
        return (v && v->isNumber()) ? v->number : fallback;
    }
    bool flag(const std::string& key, bool fallback) const {
        const Value* v = find(key);
        return (v && v->isBool()) ? v->boolean : fallback;
    }
    std::string text(const std::string& key, const std::string& fallback) const {
        const Value* v = find(key);
        return (v && v->isString()) ? v->str : fallback;
    }
};

// Parse; on failure returns false and (if given) an error message.
bool parse(const std::string& input, Value& out, std::string* error = nullptr);

// Serialize compactly. Numbers that are integral print without decimals.
std::string stringify(const Value& v);

} // namespace daw::json
