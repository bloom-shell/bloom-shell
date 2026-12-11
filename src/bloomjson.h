// A small JSON reader and writer for the documents the shell's scripts print (bloom_workshop.py, bloom_frames.py) and the state files of
// bloom-shell's parts. Values keep their object keys in order. Numbers are doubles. Not for untrusted megabytes: it is recursive.
#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace bloomjson {

struct Value {
    enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Value> items;                          // Array
    std::vector<std::pair<std::string, Value>> fields;  // Object

    bool isNull() const { return kind == Null; }
    const Value* find(const std::string& key) const {
        if (kind != Object) return nullptr;
        for (const auto& [k, v] : fields) if (k == key) return &v;
        return nullptr;
    }
    const Value& operator[](const std::string& key) const {
        static const Value none;
        const Value* v = find(key);
        return v ? *v : none;
    }
    Value& at(const std::string& key) {  // (adds the key when missing)
        kind = Object;
        for (auto& [k, v] : fields) if (k == key) return v;
        fields.emplace_back(key, Value{});
        return fields.back().second;
    }
    void erase(const std::string& key) {
        for (auto it = fields.begin(); it != fields.end(); ++it)
            if (it->first == key) { fields.erase(it); return; }
    }
    std::string str(const std::string& fallback = "") const {
        if (kind == String) return s;
        if (kind == Number) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%.10g", n);
            return buf;
        }
        if (kind == Bool) return b ? "true" : "false";
        return fallback;
    }
    double num(double fallback = 0) const {
        if (kind == Number) return n;
        if (kind == Bool) return b ? 1 : 0;
        if (kind == String && !s.empty()) {
            char* end = nullptr;
            const double v = std::strtod(s.c_str(), &end);
            if (end && *end == 0) return v;
        }
        return fallback;
    }
    bool truthy() const { return kind == Bool ? b : kind == Number ? n != 0 : kind == String ? (s == "1" || s == "true") : false; }

    static Value string(std::string v) { Value x; x.kind = String; x.s = std::move(v); return x; }
    static Value number(double v) { Value x; x.kind = Number; x.n = v; return x; }
    static Value boolean(bool v) { Value x; x.kind = Bool; x.b = v; return x; }
};

namespace detail {
struct Reader {
    const std::string& t;
    size_t i = 0;
    bool ok = true;
    void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) i++; }
    bool lit(const char* w) {
        size_t n = 0;
        while (w[n]) n++;
        if (t.compare(i, n, w) != 0) return false;
        i += n;
        return true;
    }
    static void utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) out += char(cp);
        else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
        else { out += char(0xF0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 0x3F)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
    }
    unsigned hex4() {
        if (i + 4 > t.size()) { ok = false; return 0; }
        const unsigned v = unsigned(std::strtoul(t.substr(i, 4).c_str(), nullptr, 16));
        i += 4;
        return v;
    }
    std::string str() {
        std::string out;
        i++;  // "
        while (i < t.size() && t[i] != '"') {
            char c = t[i++];
            if (c != '\\') { out += c; continue; }
            if (i >= t.size()) break;
            c = t[i++];
            switch (c) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    unsigned cp = hex4();
                    if (cp >= 0xD800 && cp < 0xDC00 && t.compare(i, 2, "\\u") == 0) {
                        i += 2;
                        const unsigned lo = hex4();
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    utf8(out, cp);
                    break;
                }
                default: out += c;
            }
        }
        if (i >= t.size()) ok = false;
        i++;
        return out;
    }
    Value value(int depth) {
        Value v;
        ws();
        if (i >= t.size() || depth > 64) { ok = false; return v; }
        const char c = t[i];
        if (c == '{') {
            v.kind = Value::Object;
            i++;
            ws();
            if (i < t.size() && t[i] == '}') { i++; return v; }
            while (ok && i < t.size()) {
                ws();
                if (i >= t.size() || t[i] != '"') { ok = false; break; }
                std::string k = str();
                ws();
                if (i >= t.size() || t[i] != ':') { ok = false; break; }
                i++;
                v.fields.emplace_back(std::move(k), value(depth + 1));
                ws();
                if (i < t.size() && t[i] == ',') { i++; continue; }
                if (i < t.size() && t[i] == '}') { i++; break; }
                ok = false;
            }
        } else if (c == '[') {
            v.kind = Value::Array;
            i++;
            ws();
            if (i < t.size() && t[i] == ']') { i++; return v; }
            while (ok && i < t.size()) {
                v.items.push_back(value(depth + 1));
                ws();
                if (i < t.size() && t[i] == ',') { i++; continue; }
                if (i < t.size() && t[i] == ']') { i++; break; }
                ok = false;
            }
        } else if (c == '"') {
            v.kind = Value::String;
            v.s = str();
        } else if (lit("true")) { v.kind = Value::Bool; v.b = true; }
        else if (lit("false")) { v.kind = Value::Bool; v.b = false; }
        else if (lit("null")) {}
        else {
            char* end = nullptr;
            v.n = std::strtod(t.c_str() + i, &end);
            if (end == t.c_str() + i) { ok = false; return v; }
            v.kind = Value::Number;
            i = size_t(end - t.c_str());
        }
        return v;
    }
};

inline void quote(std::string& out, const std::string& s) {
    out += '"';
    for (const unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else if (c == '\r') out += "\\r";
        else if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof buf, "\\u%04x", c); out += buf; }
        else out += char(c);
    }
    out += '"';
}
inline void write(std::string& out, const Value& v) {
    switch (v.kind) {
        case Value::Null: out += "null"; break;
        case Value::Bool: out += v.b ? "true" : "false"; break;
        case Value::Number: {
            if (!std::isfinite(v.n)) { out += "0"; break; }
            char buf[32];
            std::snprintf(buf, sizeof buf, "%.10g", v.n);
            out += buf;
            break;
        }
        case Value::String: quote(out, v.s); break;
        case Value::Array:
            out += '[';
            for (size_t k = 0; k < v.items.size(); k++) { if (k) out += ','; write(out, v.items[k]); }
            out += ']';
            break;
        case Value::Object:
            out += '{';
            for (size_t k = 0; k < v.fields.size(); k++) {
                if (k) out += ',';
                quote(out, v.fields[k].first);
                out += ':';
                write(out, v.fields[k].second);
            }
            out += '}';
            break;
    }
}
}  // namespace detail

// Parses `text`; on an error `ok` is false and the result is whatever was read before it.
inline Value parse(const std::string& text, bool* ok = nullptr) {
    detail::Reader r{text};
    Value v = r.value(0);
    if (ok) *ok = r.ok;
    return v;
}

inline std::string dump(const Value& v) {
    std::string out;
    detail::write(out, v);
    return out;
}

}  // namespace bloomjson
