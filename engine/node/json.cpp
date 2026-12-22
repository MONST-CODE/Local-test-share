// LDEVLINK237 — engine/node/json.cpp
#include "json.hpp"

#include <charconv>
#include <cmath>

namespace plpt::node {
namespace {

constexpr int kMaxDepth = 16;

void write_text(std::string& out, std::string_view text) {
    static constexpr char kHex[] = "0123456789abcdef";
    out.push_back('"');
    for (const char raw : text) {
        const auto c = static_cast<unsigned char>(raw);
        if (c == '"' || c == '\\') { out.push_back('\\'); out.push_back(raw); }
        else if (c == '\n') out += "\\n";
        else if (c < 0x20 || c == '<' || c == 0x7F) { out += "\\u00"; out.push_back(kHex[c >> 4]); out.push_back(kHex[c & 15]); }
        else out.push_back(raw);
    }
    out.push_back('"');
}

// Longueur de la séquence UTF-8 valide qui commence ici, 0 sinon.
std::size_t utf8_length(std::string_view s) {
    const auto at = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    const unsigned char a = at(0);
    if (a < 0x80) return 1;
    const std::size_t n = a >= 0xC2 && a <= 0xDF ? 2 : a >= 0xE0 && a <= 0xEF ? 3 : a >= 0xF0 && a <= 0xF4 ? 4 : 0;
    if (n == 0 || s.size() < n) return 0;
    for (std::size_t i = 1; i < n; ++i) if ((at(i) & 0xC0) != 0x80) return 0;
    if ((a == 0xE0 && at(1) < 0xA0) || (a == 0xED && at(1) > 0x9F) || (a == 0xF0 && at(1) < 0x90) || (a == 0xF4 && at(1) > 0x8F)) return 0;
    return n;
}

void append_utf8(std::string& out, std::uint32_t cp) {
    const auto put = [&](std::uint32_t v) { out.push_back(static_cast<char>(static_cast<unsigned char>(v))); };
    if (cp < 0x80) put(cp);
    else if (cp < 0x800) { put(0xC0 | (cp >> 6)); put(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { put(0xE0 | (cp >> 12)); put(0x80 | ((cp >> 6) & 63)); put(0x80 | (cp & 63)); }
    else { put(0xF0 | (cp >> 18)); put(0x80 | ((cp >> 12) & 63)); put(0x80 | ((cp >> 6) & 63)); put(0x80 | (cp & 63)); }
}

class Parser {
public:
    explicit Parser(std::string_view text) : rest_(text) {}
    std::optional<Json> document() {
        auto value = parse_value(0);
        space();
        if (!value || !rest_.empty()) return std::nullopt;
        return value;
    }
private:
    void space() { while (!rest_.empty() && (rest_[0] == ' ' || rest_[0] == '\n' || rest_[0] == '\r' || rest_[0] == '\t')) rest_.remove_prefix(1); }
    bool take(char c) { space(); if (rest_.empty() || rest_[0] != c) return false; rest_.remove_prefix(1); return true; }
    bool word(std::string_view w) { if (!rest_.starts_with(w)) return false; rest_.remove_prefix(w.size()); return true; }

    std::optional<Json> parse_value(int depth) {
        space();
        if (rest_.empty() || depth > kMaxDepth) return std::nullopt;
        switch (rest_[0]) {
        case '{': {
            rest_.remove_prefix(1);
            Json out = Json::map();
            if (take('}')) return out;
            do {
                space();
                auto key = parse_text();
                if (!key || !take(':')) return std::nullopt;
                if (!out[*key].is_null()) return std::nullopt; // clé répétée : ambiguïté refusée.
                auto value = parse_value(depth + 1);
                if (!value) return std::nullopt;
                out.set(std::move(*key), std::move(*value));
            } while (take(','));
            if (!take('}')) return std::nullopt;
            return out;
        }
        case '[': {
            rest_.remove_prefix(1);
            Json out = Json::list();
            if (take(']')) return out;
            do {
                auto value = parse_value(depth + 1);
                if (!value) return std::nullopt;
                out.push(std::move(*value));
            } while (take(','));
            if (!take(']')) return std::nullopt;
            return out;
        }
        case '"': {
            auto text = parse_text();
            if (!text) return std::nullopt;
            return Json(std::move(*text));
        }
        case 't': return word("true") ? std::optional(Json(true)) : std::nullopt;
        case 'f': return word("false") ? std::optional(Json(false)) : std::nullopt;
        case 'n': return word("null") ? std::optional(Json()) : std::nullopt;
        default: return parse_number();
        }
    }

    std::optional<Json> parse_number() {
        std::size_t n = 0;
        bool real = false;
        while (n < rest_.size() && std::string_view("+-0123456789.eE").find(rest_[n]) != std::string_view::npos) {
            real = real || rest_[n] == '.' || rest_[n] == 'e' || rest_[n] == 'E';
            ++n;
        }
        const char* begin = rest_.data();
        const char* end = begin + n;
        if (n == 0 || n > 40 || *begin == '+' || *begin == '.' || (n > 1 && begin[0] == '0' && begin[1] >= '0' && begin[1] <= '9')) return std::nullopt;
        rest_.remove_prefix(n);
        if (!real) {
            std::int64_t value = 0;
            const auto [stop, error] = std::from_chars(begin, end, value);
            if (error == std::errc{} && stop == end) return Json(value);
            return std::nullopt;
        }
        double value = 0;
        const auto [stop, error] = std::from_chars(begin, end, value);
        if (error != std::errc{} || stop != end || !std::isfinite(value)) return std::nullopt;
        return Json(value);
    }

    std::optional<std::uint32_t> hex4() {
        if (rest_.size() < 4) return std::nullopt;
        std::uint32_t value = 0;
        const auto [stop, error] = std::from_chars(rest_.data(), rest_.data() + 4, value, 16);
        if (error != std::errc{} || stop != rest_.data() + 4) return std::nullopt;
        rest_.remove_prefix(4);
        return value;
    }

    std::optional<std::string> parse_text() {
        if (rest_.empty() || rest_[0] != '"') return std::nullopt;
        rest_.remove_prefix(1);
        std::string out;
        while (!rest_.empty()) {
            const char c = rest_[0];
            if (c == '"') { rest_.remove_prefix(1); return out; }
            if (static_cast<unsigned char>(c) < 0x20) return std::nullopt;
            if (c != '\\') {
                const std::size_t n = utf8_length(rest_);
                if (n == 0) return std::nullopt;
                out.append(rest_.substr(0, n));
                rest_.remove_prefix(n);
                continue;
            }
            if (rest_.size() < 2) return std::nullopt;
            const char e = rest_[1];
            rest_.remove_prefix(2);
            switch (e) {
            case '"': case '\\': case '/': out.push_back(e); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                auto cp = hex4();
                if (!cp || (*cp >= 0xDC00 && *cp <= 0xDFFF)) return std::nullopt;
                if (*cp >= 0xD800 && *cp <= 0xDBFF) {
                    if (!word("\\u")) return std::nullopt;
                    const auto low = hex4();
                    if (!low || *low < 0xDC00 || *low > 0xDFFF) return std::nullopt;
                    *cp = 0x10000 + ((*cp - 0xD800) << 10) + (*low - 0xDC00);
                }
                append_utf8(out, *cp);
                break;
            }
            default: return std::nullopt;
            }
        }
        return std::nullopt;
    }
    std::string_view rest_;
};

} // namespace

const Json& Json::operator[](std::string_view key) const {
    static const Json kNull;
    for (const auto& [name, value] : map_) if (name == key) return value;
    return kNull;
}

Json& Json::set(std::string key, Json value) {
    type_ = Type::Map;
    for (auto& member : map_) if (member.first == key) { member.second = std::move(value); return *this; }
    map_.emplace_back(std::move(key), std::move(value));
    return *this;
}

void Json::write(std::string& out) const {
    switch (type_) {
    case Type::Null: out += "null"; break;
    case Type::Bool: out += int_ != 0 ? "true" : "false"; break;
    case Type::Int: out += std::to_string(int_); break;
    case Type::Real: {
        char buffer[40];
        const auto done = std::to_chars(buffer, buffer + sizeof(buffer), real_);
        std::isfinite(real_) ? out.append(buffer, done.ptr) : out.append("null");
        break;
    }
    case Type::Text: write_text(out, text_); break;
    case Type::List:
        out.push_back('[');
        for (std::size_t i = 0; i < list_.size(); ++i) { if (i != 0) out.push_back(','); list_[i].write(out); }
        out.push_back(']');
        break;
    case Type::Map:
        out.push_back('{');
        for (std::size_t i = 0; i < map_.size(); ++i) {
            if (i != 0) out.push_back(',');
            write_text(out, map_[i].first);
            out.push_back(':');
            map_[i].second.write(out);
        }
        out.push_back('}');
        break;
    }
}

std::string Json::dump() const { std::string out; write(out); return out; }
std::optional<Json> Json::parse(std::string_view text) { return Parser(text).document(); }

} // namespace plpt::node
