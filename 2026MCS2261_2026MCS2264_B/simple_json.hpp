#ifndef SIMPLE_JSON_HPP
#define SIMPLE_JSON_HPP

#include <cctype>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace simplejson {

class Value {
public:
    using Object = std::unordered_map<std::string, Value>;
    using Array = std::vector<Value>;
    using Storage = std::variant<std::nullptr_t, bool, long long, std::string, Object, Array>;

    Value() : value_(nullptr) {}
    explicit Value(Storage v) : value_(std::move(v)) {}

    bool is_object() const { return std::holds_alternative<Object>(value_); }
    bool is_array() const { return std::holds_alternative<Array>(value_); }
    bool is_string() const { return std::holds_alternative<std::string>(value_); }
    bool is_integer() const { return std::holds_alternative<long long>(value_); }
    const Object& object() const { return std::get<Object>(value_); }
    const Array& array() const { return std::get<Array>(value_); }
    const std::string& string() const { return std::get<std::string>(value_); }
    long long integer() const { return std::get<long long>(value_); }

    const Value* find(const std::string& key) const {
        if (!is_object()) return nullptr;
        const auto& o = object();
        auto it = o.find(key);
        return it == o.end() ? nullptr : &it->second;
    }

private:
    Storage value_;
};

class Parser {
public:
    explicit Parser(const std::string& text) : text_(text), pos_(0) {}

    Value parse() {
        skip_ws();
        Value v = parse_value();
        skip_ws();
        if (pos_ != text_.size()) throw error("unexpected trailing characters");
        return v;
    }

private:
    const std::string& text_;
    size_t pos_;

    std::runtime_error error(const std::string& msg) const {
        return std::runtime_error("JSON parse error at position " + std::to_string(pos_) + ": " + msg);
    }

    void skip_ws() {
        while (pos_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[pos_]))) ++pos_;
    }

    char take() {
        if (pos_ >= text_.size()) throw error("unexpected end of input");
        return text_[pos_++];
    }

    void expect(char c) {
        if (take() != c) throw error(std::string("expected '") + c + "'");
    }

    Value parse_value() {
        skip_ws();
        if (pos_ >= text_.size()) throw error("unexpected end of input");
        switch (text_[pos_]) {
            case '{': return parse_object();
            case '[': return parse_array();
            case '"': return Value(parse_string());
            case 't': consume_literal("true"); return Value(true);
            case 'f': consume_literal("false"); return Value(false);
            case 'n': consume_literal("null"); return Value(nullptr);
            default:
                if (text_[pos_] == '-' || std::isdigit(static_cast<unsigned char>(text_[pos_])))
                    return Value(parse_integer());
                throw error("unexpected token");
        }
    }

    void consume_literal(const char* literal) {
        while (*literal) {
            if (pos_ >= text_.size() || text_[pos_++] != *literal++) throw error("invalid literal");
        }
    }

    std::string parse_string() {
        expect('"');
        std::string out;
        while (pos_ < text_.size()) {
            char c = take();
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) throw error("control character in string");
            if (c != '\\') { out.push_back(c); continue; }
            char e = take();
            switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    // Config files used by the assignment contain ASCII strings. Reject
                    // Unicode escapes rather than silently producing incorrect bytes.
                    throw error("unicode escapes are not supported in configuration strings");
                }
                default: throw error("invalid string escape");
            }
        }
        throw error("unterminated string");
    }

    long long parse_integer() {
        size_t start = pos_;
        if (text_[pos_] == '-') ++pos_;
        if (pos_ >= text_.size() || !std::isdigit(static_cast<unsigned char>(text_[pos_])))
            throw error("invalid number");
        if (text_[pos_] == '0') {
            ++pos_;
        } else {
            while (pos_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[pos_]))) ++pos_;
        }
        // The assignment configuration expects integers only.
        if (pos_ < text_.size() && (text_[pos_] == '.' || text_[pos_] == 'e' || text_[pos_] == 'E'))
            throw error("floating-point numbers are not supported where an integer is required");
        try { return std::stoll(text_.substr(start, pos_ - start)); }
        catch (...) { throw error("integer out of range"); }
    }

    Value parse_object() {
        expect('{');
        Value::Object obj;
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == '}') { ++pos_; return Value(std::move(obj)); }
        while (true) {
            skip_ws();
            if (pos_ >= text_.size() || text_[pos_] != '"') throw error("object key must be a string");
            std::string key = parse_string();
            skip_ws();
            expect(':');
            Value value = parse_value();
            if (!obj.emplace(key, std::move(value)).second) throw error("duplicate object key");
            skip_ws();
            char c = take();
            if (c == '}') return Value(std::move(obj));
            if (c != ',') throw error("expected ',' or '}'");
        }
    }

    Value parse_array() {
        expect('[');
        Value::Array arr;
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == ']') { ++pos_; return Value(std::move(arr)); }
        while (true) {
            arr.push_back(parse_value());
            skip_ws();
            char c = take();
            if (c == ']') return Value(std::move(arr));
            if (c != ',') throw error("expected ',' or ']'");
        }
    }
};

inline Value parse_file(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open config file '" + path + "'");
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return Parser(text).parse();
}

inline const Value& required_object(const Value& parent, const std::string& key, const std::string& full) {
    const Value* v = parent.find(key);
    if (!v) throw std::runtime_error("error: missing required field '" + full + "'");
    if (!v->is_object()) throw std::runtime_error("error: wrong type for required field '" + full + "'");
    return *v;
}

inline const Value& required_array(const Value& parent, const std::string& key, const std::string& full) {
    const Value* v = parent.find(key);
    if (!v) throw std::runtime_error("error: missing required field '" + full + "'");
    if (!v->is_array()) throw std::runtime_error("error: wrong type for required field '" + full + "'");
    return *v;
}

inline std::string required_string(const Value& parent, const std::string& key, const std::string& full) {
    const Value* v = parent.find(key);
    if (!v) throw std::runtime_error("error: missing required field '" + full + "'");
    if (!v->is_string()) throw std::runtime_error("error: wrong type for required field '" + full + "'");
    return v->string();
}

inline int required_int(const Value& parent, const std::string& key, const std::string& full) {
    const Value* v = parent.find(key);
    if (!v) throw std::runtime_error("error: missing required field '" + full + "'");
    if (!v->is_integer()) throw std::runtime_error("error: wrong type for required field '" + full + "'");
    long long n = v->integer();
    if (n < -2147483648LL || n > 2147483647LL) throw std::runtime_error("error: integer out of range for required field '" + full + "'");
    return static_cast<int>(n);
}

} // namespace simplejson

#endif
