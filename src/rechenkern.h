#pragma once
// Rechenkern (github.com/NEDOSTUPN0/Rechenkern), the natural language calculator the launcher can use instead of qalc: its JSON reply
// to one line (`rechenkern --serve`), read into what the launcher's answer card shows, and the fix it suggests for a misspelled word.

#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace rechenkern {

struct Side {
    std::string text, label;
};
struct Token {
    size_t start = 0, end = 0;  // in characters (code points), not bytes
    std::string kind;           // "number", "unit", "connector", "converter", "city", "comment"...
};
struct Reply {
    std::string input, answer, error, form, note, copy;
    bool clock = false;  // the answer follows the clock (`time in tokyo`): ask again while it shows
    bool hasSource = false, hasTarget = false;
    Side source, target;
    std::vector<Token> tokens;

    bool answered() const { return !answer.empty(); }
    // Two sides worked out from one another (a conversion, `time in paris`), not a line and what it came to. A date interval's sides
    // are its two ends instead.
    bool twoSided() const { return hasSource && hasTarget && form != "date_interval"; }
};

// ---- a small JSON reader: only what a reply holds --------------------------------------------------------------------------------------
struct Json {
    enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> a;
    std::vector<std::pair<std::string, Json>> o;
    const Json* get(const std::string& k) const {
        for (const auto& kv : o)
            if (kv.first == k) return &kv.second;
        return nullptr;
    }
    std::string str(const std::string& k) const {
        const Json* v = get(k);
        return v && v->kind == Str ? v->s : std::string();
    }
};

class Reader {
public:
    explicit Reader(const std::string& text) : t_(text) {}
    bool value(Json& j, int depth = 0) {
        ws();
        if (i_ >= t_.size() || depth > 32) return false;
        const char c = t_[i_];
        if (c == '"') { j.kind = Json::Str; return string(j.s); }
        if (c == '{' || c == '[') {
            const bool obj = c == '{';
            j.kind = obj ? Json::Obj : Json::Arr;
            i_++;
            ws();
            if (i_ < t_.size() && t_[i_] == (obj ? '}' : ']')) { i_++; return true; }
            while (true) {
                std::string key;
                if (obj) {
                    ws();
                    if (!string(key)) return false;
                    ws();
                    if (i_ >= t_.size() || t_[i_++] != ':') return false;
                }
                Json v;
                if (!value(v, depth + 1)) return false;
                if (obj) j.o.emplace_back(std::move(key), std::move(v));
                else j.a.push_back(std::move(v));
                ws();
                if (i_ < t_.size() && t_[i_] == ',') { i_++; continue; }
                if (i_ < t_.size() && t_[i_] == (obj ? '}' : ']')) { i_++; return true; }
                return false;
            }
        }
        if (t_.compare(i_, 4, "true") == 0) { i_ += 4; j.kind = Json::Bool; j.b = true; return true; }
        if (t_.compare(i_, 5, "false") == 0) { i_ += 5; j.kind = Json::Bool; return true; }
        if (t_.compare(i_, 4, "null") == 0) { i_ += 4; j.kind = Json::Null; return true; }
        char* end = nullptr;
        j.n = std::strtod(t_.c_str() + i_, &end);
        if (end == t_.c_str() + i_) return false;
        i_ = static_cast<size_t>(end - t_.c_str());
        j.kind = Json::Num;
        return true;
    }

private:
    const std::string& t_;
    size_t i_ = 0;
    void ws() { while (i_ < t_.size() && (t_[i_] == ' ' || t_[i_] == '\t' || t_[i_] == '\n' || t_[i_] == '\r')) i_++; }
    static void utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) out += static_cast<char>(cp);
        else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { out += static_cast<char>(0xE0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
        else { out += static_cast<char>(0xF0 | (cp >> 18)); out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
    }
    bool string(std::string& out) {
        if (i_ >= t_.size() || t_[i_] != '"') return false;
        i_++;
        while (i_ < t_.size() && t_[i_] != '"') {
            const char c = t_[i_++];
            if (c != '\\') { out += c; continue; }
            if (i_ >= t_.size()) return false;
            const char e = t_[i_++];
            if (e == 'n') out += '\n';
            else if (e == 't') out += '\t';
            else if (e == 'r') out += '\r';
            else if (e == 'b') out += '\b';
            else if (e == 'f') out += '\f';
            else if (e == 'u') {
                if (i_ + 4 > t_.size()) return false;
                unsigned cp = static_cast<unsigned>(std::strtoul(t_.substr(i_, 4).c_str(), nullptr, 16));
                i_ += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && i_ + 6 <= t_.size() && t_[i_] == '\\' && t_[i_ + 1] == 'u') {
                    const unsigned lo = static_cast<unsigned>(std::strtoul(t_.substr(i_ + 2, 4).c_str(), nullptr, 16));
                    if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i_ += 6; }
                }
                utf8(out, cp);
            } else out += e;
        }
        if (i_ >= t_.size()) return false;
        i_++;
        return true;
    }
};

// One line of `rechenkern --serve`. False when it is not a reply at all.
inline bool parse(const std::string& line, Reply& out) {
    Json j;
    Reader r(line);
    if (!r.value(j) || j.kind != Json::Obj) return false;
    out = Reply{};
    out.input = j.str("input");
    out.answer = j.str("answer");
    out.error = j.str("error");
    out.form = j.str("form");
    out.note = j.str("note");
    out.copy = j.str("copy");
    if (const Json* c = j.get("clock")) out.clock = c->kind == Json::Bool && c->b;
    auto side = [&](const char* key, Side& s) {
        const Json* v = j.get(key);
        if (!v || v->kind != Json::Obj) return false;
        s.text = v->str("text");
        s.label = v->str("label");
        return true;
    };
    out.hasSource = side("source", out.source);
    out.hasTarget = side("target", out.target);
    if (const Json* t = j.get("tokens"); t && t->kind == Json::Arr)
        for (const Json& e : t->a) {
            const Json *a = e.get("start"), *b = e.get("end");
            if (!a || !b || a->kind != Json::Num || b->kind != Json::Num) continue;
            out.tokens.push_back({static_cast<size_t>(a->n), static_cast<size_t>(b->n), e.str("kind")});
        }
    return true;
}

// Byte offset of the n-th character of a UTF-8 string (its size past the end).
inline size_t byteAt(const std::string& s, size_t n) {
    size_t i = 0;
    while (i < s.size() && n > 0) {
        i++;
        while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) i++;
        n--;
    }
    return i;
}

// The line as typed, cut where the words that only join it (`in`, `to`, `after`) are, so they can be dimmed and the values read first.
struct Piece {
    std::string text;
    bool joiner = false;
};
inline std::vector<Piece> pieces(const std::string& input, const std::vector<Token>& tokens) {
    std::vector<Piece> out;
    size_t at = 0;  // characters
    for (const Token& t : tokens) {
        if (t.start < at || t.end <= t.start) continue;
        const bool joins = t.kind == "connector" || t.kind == "converter";
        if (!joins) continue;
        const size_t a = byteAt(input, at), b = byteAt(input, t.start), c = byteAt(input, t.end);
        if (b > a) out.push_back({input.substr(a, b - a), false});
        if (c > b) out.push_back({input.substr(b, c - b), true});
        at = t.end;
    }
    const size_t a = byteAt(input, at);
    if (a < input.size()) out.push_back({input.substr(a), false});
    return out;
}

// The query with the word Rechenkern tripped over swapped for the one it suggests (`unknown place "pariss", did you mean "Paris"?`),
// or "" when the error suggests nothing or the word is not in the query.
inline std::string suggestionFix(const std::string& query, const std::string& error) {
    const size_t q1 = error.find('"'), q2 = q1 == std::string::npos ? q1 : error.find('"', q1 + 1);
    const size_t mean = q2 == std::string::npos ? q2 : error.find("did you mean \"", q2);
    if (mean == std::string::npos) return "";
    const size_t s1 = mean + 14, s2 = error.find('"', s1);
    if (s2 == std::string::npos) return "";
    const std::string wrong = error.substr(q1 + 1, q2 - q1 - 1), right = error.substr(s1, s2 - s1);
    auto lower = [](std::string v) {
        for (char& ch : v) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        return v;
    };
    const size_t at = lower(query).rfind(lower(wrong));
    if (wrong.empty() || at == std::string::npos) return "";
    return query.substr(0, at) + right + query.substr(at + wrong.size());
}

}  // namespace rechenkern
