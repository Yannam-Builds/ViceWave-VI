#pragma once
// A small JSON reader: the whole text into one tree, members in their order. No writing, no numbers with care (they are
// kept as text). Anything malformed gives a Null.
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace json {

struct Value {
    enum class Type { Null, Bool, Number, Text, List, Object } type = Type::Null;
    std::string text;                                  // Text, Number, and "true" or "false"
    std::vector<Value> list;                           // List, and an Object's values
    std::vector<std::string> names;                    // an Object's

    const Value& operator[](const char* name) const {
        for (size_t i = 0; i < names.size(); ++i) if (names[i] == name) return list[i];
        return none();
    }
    const Value& operator[](size_t i) const { return type == Type::List && i < list.size() ? list[i] : none(); }
    const Value& operator[](int i) const { return (*this)[static_cast<size_t>(i)]; }
    explicit operator bool() const { return type != Type::Null; }
    const Value& back() const { return type == Type::List && !list.empty() ? list.back() : none(); }
    static const Value& none() { static const Value nothing; return nothing; }
    // Each member called `name`, wherever it is, in the text's order; f returns false to look inside it too.
    template <class F> void each(const char* name, F&& f) const {
        for (size_t i = 0; i < list.size(); ++i)
            if (!(i < names.size() && names[i] == name && f(list[i]))) list[i].each(name, f);
    }
    const Value& first(const char* name) const {
        const Value* found = &none();
        each(name, [&](const Value& v) { if (found == &none()) found = &v; return true; });
        return *found;
    }
};

namespace detail {
struct Reader {
    const char* at;
    const char* end;
    bool bad = false;

    void space() { while (at < end && (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t')) ++at; }
    bool take(char c) { space(); if (at < end && *at == c) { ++at; return true; } return false; }
    static void utf8(std::string& out, unsigned c) {
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) { out += static_cast<char>(0xC0 | c >> 6); out += static_cast<char>(0x80 | (c & 63)); }
        else if (c < 0x10000) { out += static_cast<char>(0xE0 | c >> 12); out += static_cast<char>(0x80 | (c >> 6 & 63)); out += static_cast<char>(0x80 | (c & 63)); }
        else { out += static_cast<char>(0xF0 | c >> 18); out += static_cast<char>(0x80 | (c >> 12 & 63)); out += static_cast<char>(0x80 | (c >> 6 & 63)); out += static_cast<char>(0x80 | (c & 63)); }
    }
    unsigned hex() {
        unsigned v = 0;
        for (int i = 0; i < 4; ++i, ++at) {
            const char c = at < end ? *at : 0;
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) { bad = true; return 0; }
            v = v * 16 + static_cast<unsigned>(d);
        }
        return v;
    }
    std::string quoted() {
        std::string out;
        if (!take('"')) { bad = true; return out; }
        while (at < end && *at != '"' && !bad) {
            if (*at != '\\') { out += *at++; continue; }
            if (++at >= end) break;
            const char c = *at++;
            if (c == 'u') {
                unsigned v = hex();
                if (v >= 0xD800 && v < 0xDC00 && end - at > 6 && at[0] == '\\' && at[1] == 'u') {
                    at += 2;
                    const unsigned low = hex();
                    v = low >= 0xDC00 && low < 0xE000 ? 0x10000 + ((v - 0xD800) << 10) + (low - 0xDC00) : 0xFFFD;
                } else if (v >= 0xD800 && v < 0xE000) v = 0xFFFD;
                utf8(out, v);
            } else out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
        }
        if (at >= end) bad = true; else ++at;
        return out;
    }
    Value value(int deep) {
        Value v;
        space();
        if (bad || at >= end || deep > 200) { bad = true; return v; }
        if (*at == '{' || *at == '[') {
            const bool object = *at++ == '{';
            v.type = object ? Value::Type::Object : Value::Type::List;
            const char close = object ? '}' : ']';
            if (take(close)) return v;
            do {
                if (object) { v.names.push_back(quoted()); if (!take(':')) bad = true; }
                if (bad) return v;
                v.list.push_back(value(deep + 1));
            } while (!bad && take(','));
            if (!take(close)) bad = true;
            return v;
        }
        if (*at == '"') { v.type = Value::Type::Text; v.text = quoted(); return v; }
        while (at < end && ((*at >= '0' && *at <= '9') || (*at >= 'a' && *at <= 'z') || *at == '-' || *at == '+' || *at == '.' || *at == 'E')) v.text += *at++;
        if (v.text == "null") v.text.clear();
        else if (v.text == "true" || v.text == "false") v.type = Value::Type::Bool;
        else if (!v.text.empty() && (v.text[0] == '-' || (v.text[0] >= '0' && v.text[0] <= '9'))) v.type = Value::Type::Number;
        else bad = true;
        return v;
    }
};
}  // namespace detail

inline Value read(const std::string& text) {
    detail::Reader r{text.data(), text.data() + text.size()};
    auto v = r.value(0);
    r.space();
    return r.bad || r.at != r.end ? Value{} : v;
}

}  // namespace json
