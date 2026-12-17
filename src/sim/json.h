// sim/json.h - a small, self-contained JSON value type with a
// recursive-descent parser and a pretty-printing serializer. Written
// by hand instead of pulling in a third-party JSON library (even a
// single-header one) because our schema is entirely our own
// (project files, scenario files) and this stays in the same
// "small executable, few dependencies" spirit as the rest of the
// project - no Docker, no Kafka, and no 24k-line JSON header either.
//
// Not a general-purpose JSON library: no comments, no trailing
// commas, best-effort (not fully spec-correct) \uXXXX handling. Good
// enough for files this app itself writes and reads back.

#ifndef HOMEORHESIS_SIM_JSON_H
#define HOMEORHESIS_SIM_JSON_H

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace homeorhesis {
namespace json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool bool_v = false;
    double num_v = 0.0;
    std::string str_v;
    std::vector<Value> arr_v;
    // Objects keep insertion order (a vector of pairs, not a map) -
    // our objects are always small and this makes output
    // deterministic and easy to read/diff.
    std::vector<std::pair<std::string, Value>> obj_v;

    Value() = default;
    static Value Null() { return Value(); }
    static Value Bool(bool b) { Value v; v.type = Type::Bool; v.bool_v = b; return v; }
    static Value Number(double d) { Value v; v.type = Type::Number; v.num_v = d; return v; }
    static Value String(std::string s) { Value v; v.type = Type::String; v.str_v = std::move(s); return v; }
    static Value Array() { Value v; v.type = Type::Array; return v; }
    static Value Object() { Value v; v.type = Type::Object; return v; }

    void Push(Value v) { arr_v.push_back(std::move(v)); }
    void Set(const std::string& key, Value v) { obj_v.emplace_back(key, std::move(v)); }

    const Value* Find(const std::string& key) const {
        for (const auto& kv : obj_v) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }

    double AsNumber(double fallback = 0.0) const { return type == Type::Number ? num_v : fallback; }
    int AsInt(int fallback = 0) const { return type == Type::Number ? static_cast<int>(num_v) : fallback; }
    bool AsBool(bool fallback = false) const { return type == Type::Bool ? bool_v : fallback; }
    std::string AsString(const std::string& fallback = "") const { return type == Type::String ? str_v : fallback; }
};

namespace detail {

inline void EscapeInto(const std::string& s, std::string& out) {
    out.push_back('"');
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(c);
                }
        }
    }
    out.push_back('"');
}

inline void WriteNumber(double d, std::string& out) {
    // Integral values print without a trailing ".0" - every number in
    // our schema is either a real integer (an id) or a float that's
    // fine either way, and ids reading back as "3" rather than "3.0"
    // matters more for a human skimming a saved project file.
    if (std::fabs(d - std::round(d)) < 1e-9 && std::fabs(d) < 1e15) {
        out += std::to_string(static_cast<long long>(std::llround(d)));
    } else {
        std::ostringstream oss;
        oss << d;
        out += oss.str();
    }
}

inline void SerializeInto(const Value& v, int indent, std::string& out) {
    std::string pad(static_cast<size_t>(indent) * 2, ' ');
    std::string pad_in(static_cast<size_t>(indent + 1) * 2, ' ');
    switch (v.type) {
        case Value::Type::Null: out += "null"; break;
        case Value::Type::Bool: out += v.bool_v ? "true" : "false"; break;
        case Value::Type::Number: WriteNumber(v.num_v, out); break;
        case Value::Type::String: EscapeInto(v.str_v, out); break;
        case Value::Type::Array: {
            if (v.arr_v.empty()) { out += "[]"; break; }
            out += "[\n";
            for (size_t i = 0; i < v.arr_v.size(); ++i) {
                out += pad_in;
                SerializeInto(v.arr_v[i], indent + 1, out);
                if (i + 1 < v.arr_v.size()) out += ",";
                out += "\n";
            }
            out += pad + "]";
            break;
        }
        case Value::Type::Object: {
            if (v.obj_v.empty()) { out += "{}"; break; }
            out += "{\n";
            for (size_t i = 0; i < v.obj_v.size(); ++i) {
                out += pad_in;
                EscapeInto(v.obj_v[i].first, out);
                out += ": ";
                SerializeInto(v.obj_v[i].second, indent + 1, out);
                if (i + 1 < v.obj_v.size()) out += ",";
                out += "\n";
            }
            out += pad + "}";
            break;
        }
    }
}

// A minimal recursive-descent parser. Advances `pos` as it consumes
// input; on any malformed input it sets `*ok = false` and returns
// Value::Null() from that point on rather than throwing - callers
// check `ok` once at the end instead of wrapping every call site.
class Parser {
public:
    Parser(const std::string& text) : s_(text) {}

    Value ParseDocument(bool* ok, std::string* error) {
        ok_ = true;
        SkipWs();
        Value v = ParseValue();
        SkipWs();
        if (ok_ && pos_ != s_.size()) Fail("trailing content after JSON value");
        *ok = ok_;
        if (error) *error = error_;
        return v;
    }

private:
    const std::string& s_;
    size_t pos_ = 0;
    bool ok_ = true;
    std::string error_;

    void Fail(const std::string& msg) {
        if (ok_) {
            ok_ = false;
            error_ = msg + " at offset " + std::to_string(pos_);
        }
    }

    char Peek() const { return pos_ < s_.size() ? s_[pos_] : '\0'; }
    char Take() { return pos_ < s_.size() ? s_[pos_++] : '\0'; }
    void SkipWs() { while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) ++pos_; }

    bool Consume(char c) {
        if (Peek() == c) { ++pos_; return true; }
        return false;
    }

    bool ConsumeLiteral(const char* lit) {
        size_t len = std::strlen(lit);
        if (s_.compare(pos_, len, lit) == 0) { pos_ += len; return true; }
        return false;
    }

    Value ParseValue() {
        if (!ok_) return Value::Null();
        SkipWs();
        char c = Peek();
        if (c == '{') return ParseObject();
        if (c == '[') return ParseArray();
        if (c == '"') return Value::String(ParseString());
        if (c == 't') { if (ConsumeLiteral("true")) return Value::Bool(true); Fail("expected 'true'"); return Value::Null(); }
        if (c == 'f') { if (ConsumeLiteral("false")) return Value::Bool(false); Fail("expected 'false'"); return Value::Null(); }
        if (c == 'n') { if (ConsumeLiteral("null")) return Value::Null(); Fail("expected 'null'"); return Value::Null(); }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return ParseNumber();
        Fail(std::string("unexpected character '") + c + "'");
        return Value::Null();
    }

    Value ParseObject() {
        Value v = Value::Object();
        ++pos_;  // '{'
        SkipWs();
        if (Consume('}')) return v;
        while (ok_) {
            SkipWs();
            if (Peek() != '"') { Fail("expected string key"); return v; }
            std::string key = ParseString();
            SkipWs();
            if (!Consume(':')) { Fail("expected ':'"); return v; }
            Value val = ParseValue();
            v.Set(key, std::move(val));
            SkipWs();
            if (Consume(',')) continue;
            if (Consume('}')) break;
            Fail("expected ',' or '}'");
            break;
        }
        return v;
    }

    Value ParseArray() {
        Value v = Value::Array();
        ++pos_;  // '['
        SkipWs();
        if (Consume(']')) return v;
        while (ok_) {
            Value val = ParseValue();
            v.Push(std::move(val));
            SkipWs();
            if (Consume(',')) continue;
            if (Consume(']')) break;
            Fail("expected ',' or ']'");
            break;
        }
        return v;
    }

    std::string ParseString() {
        std::string out;
        ++pos_;  // opening quote
        while (true) {
            if (pos_ >= s_.size()) { Fail("unterminated string"); return out; }
            char c = s_[pos_++];
            if (c == '"') break;
            if (c == '\\') {
                if (pos_ >= s_.size()) { Fail("unterminated escape"); return out; }
                char e = s_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'n': out.push_back('\n'); break;
                    case 't': out.push_back('\t'); break;
                    case 'r': out.push_back('\r'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'u': {
                        // Best-effort: read 4 hex digits, emit as a
                        // single byte if in ASCII range, else '?' -
                        // full UTF-16-surrogate-pair decoding isn't
                        // worth it for files this app itself writes
                        // (which only ever emit plain ASCII labels).
                        if (pos_ + 4 > s_.size()) { Fail("bad \\u escape"); return out; }
                        unsigned code = 0;
                        for (int i = 0; i < 4; ++i) {
                            char h = s_[pos_++];
                            code <<= 4;
                            if (h >= '0' && h <= '9') code |= static_cast<unsigned>(h - '0');
                            else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned>(h - 'A' + 10);
                            else { Fail("bad \\u escape"); return out; }
                        }
                        out.push_back(code < 128 ? static_cast<char>(code) : '?');
                        break;
                    }
                    default: Fail("bad escape character"); return out;
                }
            } else {
                out.push_back(c);
            }
        }
        return out;
    }

    Value ParseNumber() {
        size_t start = pos_;
        if (Peek() == '-') ++pos_;
        while (std::isdigit(static_cast<unsigned char>(Peek()))) ++pos_;
        if (Peek() == '.') {
            ++pos_;
            while (std::isdigit(static_cast<unsigned char>(Peek()))) ++pos_;
        }
        if (Peek() == 'e' || Peek() == 'E') {
            ++pos_;
            if (Peek() == '+' || Peek() == '-') ++pos_;
            while (std::isdigit(static_cast<unsigned char>(Peek()))) ++pos_;
        }
        if (pos_ == start) { Fail("invalid number"); return Value::Null(); }
        try {
            return Value::Number(std::stod(s_.substr(start, pos_ - start)));
        } catch (...) {
            Fail("invalid number");
            return Value::Null();
        }
    }
};

}  // namespace detail

inline std::string Serialize(const Value& v) {
    std::string out;
    detail::SerializeInto(v, 0, out);
    return out;
}

inline bool Parse(const std::string& text, Value* out, std::string* error = nullptr) {
    detail::Parser p(text);
    bool ok = false;
    Value v = p.ParseDocument(&ok, error);
    if (out) *out = std::move(v);
    return ok;
}

}  // namespace json
}  // namespace homeorhesis

#endif  // HOMEORHESIS_SIM_JSON_H
