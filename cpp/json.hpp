// Minimal JSON parser / writer (UTF-8). Object key order is preserved.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj };
    Type type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<std::string> keys;   // Obj only, parallel to items
    std::vector<Json> items;         // Arr and Obj

    Json() {}
    Json(bool v) : type(Bool), b(v) {}
    Json(double v) : type(Num), n(v) {}
    Json(int v) : type(Num), n(v) {}
    Json(long long v) : type(Num), n((double)v) {}
    Json(const std::string &v) : type(Str), s(v) {}
    Json(const char *v) : type(Str), s(v) {}
    static Json array() { Json j; j.type = Arr; return j; }
    static Json object() { Json j; j.type = Obj; return j; }

    static const Json &null() { static const Json j; return j; }

    // Lookups never fail: a missing key / index gives a null value.
    const Json &operator[](const std::string &key) const {
        if (type == Obj)
            for (size_t i = 0; i < keys.size(); i++)
                if (keys[i] == key) return items[i];
        return null();
    }
    const Json &at(size_t i) const { return (type == Arr && i < items.size()) ? items[i] : null(); }
    size_t size() const { return (type == Arr || type == Obj) ? items.size() : 0; }
    bool isNull() const { return type == Null; }

    std::string str(const std::string &fallback = "") const { return type == Str ? s : fallback; }
    std::optional<double> num() const { if (type == Num) return n; return std::nullopt; }
    std::optional<int> integer() const { if (type == Num) return (int)std::lround(n); return std::nullopt; }

    void set(const std::string &key, const Json &v) {
        if (type != Obj) { *this = object(); }
        for (size_t i = 0; i < keys.size(); i++)
            if (keys[i] == key) { items[i] = v; return; }
        keys.push_back(key);
        items.push_back(v);
    }
    void push(const Json &v) { if (type != Arr) { *this = array(); } items.push_back(v); }

    // ---- parsing
    static bool parse(const std::string &text, Json &out) {
        const char *p = text.c_str(), *end = p + text.size();
        if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0) p += 3;
        if (!parseValue(p, end, out, 0)) return false;
        skip(p, end);
        return p == end;
    }

    // ---- writing (indent 2)
    std::string dump(int depth = 0) const {
        switch (type) {
        case Null: return "null";
        case Bool: return b ? "true" : "false";
        case Num: {
            char buf[40];
            if (!std::isfinite(n)) return "null";
            if (n == std::floor(n) && std::fabs(n) < 1e15) snprintf(buf, sizeof buf, "%lld", (long long)n);
            else snprintf(buf, sizeof buf, "%.15g", n);
            return buf;
        }
        case Str: return quote(s);
        default: break;
        }
        const char open = type == Arr ? '[' : '{', close = type == Arr ? ']' : '}';
        if (items.empty()) return std::string() + open + close;
        std::string out(1, open), pad((depth + 1) * 2, ' ');
        for (size_t i = 0; i < items.size(); i++) {
            out += (i ? ",\n" : "\n") + pad;
            if (type == Obj) out += quote(keys[i]) + ": ";
            out += items[i].dump(depth + 1);
        }
        out += "\n" + std::string(depth * 2, ' ') + close;
        return out;
    }

private:
    static std::string quote(const std::string &v) {
        std::string o = "\"";
        for (unsigned char c : v) {
            if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
            else if (c == '\n') o += "\\n";
            else if (c == '\r') o += "\\r";
            else if (c == '\t') o += "\\t";
            else if (c < 0x20) { char buf[8]; snprintf(buf, sizeof buf, "\\u%04x", c); o += buf; }
            else o += (char)c;
        }
        return o + "\"";
    }
    static void skip(const char *&p, const char *end) {
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
    }
    static bool hex4(const char *&p, const char *end, unsigned &v) {
        if (end - p < 4) return false;
        v = 0;
        for (int i = 0; i < 4; i++, p++) {
            char c = *p;
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else return false;
        }
        return true;
    }
    static void utf8(std::string &o, unsigned c) {
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) {
            o += (char)(0xE0 | (c >> 12)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63));
        } else {
            o += (char)(0xF0 | (c >> 18)); o += (char)(0x80 | ((c >> 12) & 63));
            o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63));
        }
    }
    static bool parseString(const char *&p, const char *end, std::string &o) {
        if (p >= end || *p != '"') return false;
        for (p++; p < end; ) {
            char c = *p++;
            if (c == '"') return true;
            if (c != '\\') { o += c; continue; }
            if (p >= end) return false;
            char e = *p++;
            switch (e) {
            case 'n': o += '\n'; break;
            case 't': o += '\t'; break;
            case 'r': o += '\r'; break;
            case 'b': o += '\b'; break;
            case 'f': o += '\f'; break;
            case 'u': {
                unsigned u, lo;
                if (!hex4(p, end, u)) return false;
                if (u >= 0xD800 && u < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                    p += 2;
                    if (!hex4(p, end, lo)) return false;
                    u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                }
                utf8(o, u);
                break;
            }
            default: o += e;
            }
        }
        return false;
    }
    static bool parseValue(const char *&p, const char *end, Json &out, int depth) {
        skip(p, end);
        if (p >= end || depth > 64) return false;
        out = Json();
        if (*p == '"') { out.type = Str; return parseString(p, end, out.s); }
        if (*p == '{' || *p == '[') {
            const bool obj = *p++ == '{';
            const char close = obj ? '}' : ']';
            out.type = obj ? Obj : Arr;
            skip(p, end);
            if (p < end && *p == close) { p++; return true; }
            for (;;) {
                if (obj) {
                    std::string key;
                    skip(p, end);
                    if (!parseString(p, end, key)) return false;
                    skip(p, end);
                    if (p >= end || *p++ != ':') return false;
                    out.keys.push_back(key);
                }
                Json child;
                if (!parseValue(p, end, child, depth + 1)) return false;
                out.items.push_back(std::move(child));
                skip(p, end);
                if (p >= end) return false;
                if (*p == ',') { p++; continue; }
                if (*p == close) { p++; return true; }
                return false;
            }
        }
        auto word = [&](const char *w) {
            size_t len = strlen(w);
            if ((size_t)(end - p) >= len && strncmp(p, w, len) == 0) { p += len; return true; }
            return false;
        };
        if (word("null")) return true;
        if (word("true")) { out = Json(true); return true; }
        if (word("false")) { out = Json(false); return true; }
        char *stop = nullptr;
        double v = strtod(p, &stop);
        if (stop == p) return false;
        p = stop;
        out = Json(v);
        return true;
    }
};
