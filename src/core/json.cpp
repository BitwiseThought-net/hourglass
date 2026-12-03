#include "json.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "common.hpp"

namespace hg {

Json Json::boolean(bool v) {
    Json j;
    j.type_ = Type::Bool;
    j.bool_ = v;
    return j;
}
Json Json::number(double v) {
    Json j;
    j.type_ = Type::Number;
    j.num_ = v;
    return j;
}
Json Json::string(std::string v) {
    Json j;
    j.type_ = Type::String;
    j.str_ = std::move(v);
    return j;
}
Json Json::array() {
    Json j;
    j.type_ = Type::Array;
    return j;
}
Json Json::object() {
    Json j;
    j.type_ = Type::Object;
    return j;
}

const Json* Json::find(const std::string& key) const {
    for (const auto& kv : obj_)
        if (kv.first == key) return &kv.second;
    return nullptr;
}

Json& Json::set(const std::string& key, Json value) {
    for (auto& kv : obj_) {
        if (kv.first == key) {
            kv.second = std::move(value);
            return kv.second;
        }
    }
    obj_.emplace_back(key, std::move(value));
    return obj_.back().second;
}

Json& Json::push(Json value) {
    arr_.push_back(std::move(value));
    return arr_.back();
}

std::string Json::type_name(Type t) {
    switch (t) {
        case Type::Null: return "null";
        case Type::Bool: return "a boolean";
        case Type::Number: return "a number";
        case Type::String: return "text";
        case Type::Array: return "a list";
        case Type::Object: return "an object";
    }
    return "?";  // unreachable
}

// ------------------------------------------------------------------ dump
namespace {
void escape_to(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}
}  // namespace

void Json::dump_to(std::string& out, int indent, int level) const {
    const std::string pad(static_cast<size_t>(indent * (level + 1)), ' ');
    const std::string pad_end(static_cast<size_t>(indent * level), ' ');
    const char* nl = indent > 0 ? "\n" : "";
    switch (type_) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += bool_ ? "true" : "false"; break;
        case Type::Number: {
            char buf[64];
            if (num_ == std::floor(num_) && std::fabs(num_) < 1e15)
                std::snprintf(buf, sizeof buf, "%.0f", num_);
            else
                std::snprintf(buf, sizeof buf, "%.15g", num_);
            out += buf;
            break;
        }
        case Type::String: escape_to(out, str_); break;
        case Type::Array: {
            if (arr_.empty()) {
                out += "[]";
                break;
            }
            out += "[";
            for (size_t i = 0; i < arr_.size(); ++i) {
                out += (i ? "," : "");
                if (indent > 0) out += std::string(" ");
                arr_[i].dump_to(out, 0, 0);
            }
            out += " ]";
            break;
        }
        case Type::Object: {
            if (obj_.empty()) {
                out += "{}";
                break;
            }
            out += "{";
            out += nl;
            for (size_t i = 0; i < obj_.size(); ++i) {
                out += pad;
                escape_to(out, obj_[i].first);
                out += indent > 0 ? ": " : ":";
                obj_[i].second.dump_to(out, indent, level + 1);
                out += (i + 1 < obj_.size()) ? "," : "";
                out += nl;
            }
            out += pad_end;
            out += "}";
            break;
        }
    }
}

std::string Json::dump(int indent) const {
    std::string out;
    dump_to(out, indent, 0);
    return out;
}

// ------------------------------------------------------------------ parse
namespace {

class Parser {
public:
    explicit Parser(const std::string& s) : s_(s) {
        if (s_.size() >= 3 && static_cast<unsigned char>(s_[0]) == 0xEF &&
            static_cast<unsigned char>(s_[1]) == 0xBB && static_cast<unsigned char>(s_[2]) == 0xBF)
            i_ = 3;
    }

    Json parse_document() {
        Json v = value(0);
        skip_ws();
        if (i_ != s_.size()) fail("unexpected text after the top-level value");
        return v;
    }

private:
    const std::string& s_;
    size_t i_ = 0;

    [[noreturn]] void fail(const std::string& what) {
        int line = 1, col = 1;
        for (size_t k = 0; k < i_ && k < s_.size(); ++k) {
            if (s_[k] == '\n') {
                ++line;
                col = 1;
            } else {
                ++col;
            }
        }
        throw ConfigError(what + " (line " + std::to_string(line) + ", column " +
                          std::to_string(col) + ")");
    }

    bool at_end() const { return i_ >= s_.size(); }

    void skip_ws() {
        while (!at_end()) {
            char c = s_[i_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++i_;
            } else if (c == '/' && i_ + 1 < s_.size() && s_[i_ + 1] == '/') {
                while (!at_end() && s_[i_] != '\n') ++i_;
            } else if (c == '/' && i_ + 1 < s_.size() && s_[i_ + 1] == '*') {
                i_ += 2;
                while (i_ + 1 < s_.size() && !(s_[i_] == '*' && s_[i_ + 1] == '/')) ++i_;
                i_ = (i_ + 1 < s_.size()) ? i_ + 2 : s_.size();
            } else {
                break;
            }
        }
    }

    Json value(int depth) {
        if (depth > 200) fail("nesting is too deep");
        skip_ws();
        if (at_end()) fail("unexpected end of input");
        char c = s_[i_];
        if (c == '{') return object(depth);
        if (c == '[') return array(depth);
        if (c == '"') return Json::string(string());
        if (c == '-' || (c >= '0' && c <= '9')) return number();
        if (literal("true")) return Json::boolean(true);
        if (literal("false")) return Json::boolean(false);
        if (literal("null")) return Json::null();
        fail(std::string("unexpected character '") + c + "'");
    }

    bool literal(const char* word) {
        size_t n = std::char_traits<char>::length(word);
        if (s_.compare(i_, n, word) == 0) {
            i_ += n;
            return true;
        }
        return false;
    }

    Json object(int depth) {
        Json obj = Json::object();
        ++i_;  // {
        skip_ws();
        if (!at_end() && s_[i_] == '}') {
            ++i_;
            return obj;
        }
        for (;;) {
            skip_ws();
            if (at_end() || s_[i_] != '"') fail("expected a quoted key");
            std::string key = string();
            skip_ws();
            if (at_end() || s_[i_] != ':') fail("expected ':' after key");
            ++i_;
            obj.set(key, value(depth + 1));
            skip_ws();
            if (at_end()) fail("unterminated object");
            if (s_[i_] == ',') {
                ++i_;
                continue;
            }
            if (s_[i_] == '}') {
                ++i_;
                return obj;
            }
            fail("expected ',' or '}'");
        }
    }

    Json array(int depth) {
        Json arr = Json::array();
        ++i_;  // [
        skip_ws();
        if (!at_end() && s_[i_] == ']') {
            ++i_;
            return arr;
        }
        for (;;) {
            arr.push(value(depth + 1));
            skip_ws();
            if (at_end()) fail("unterminated list");
            if (s_[i_] == ',') {
                ++i_;
                continue;
            }
            if (s_[i_] == ']') {
                ++i_;
                return arr;
            }
            fail("expected ',' or ']'");
        }
    }

    static void append_utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    unsigned hex4() {
        if (i_ + 4 > s_.size()) fail("bad \\u escape");
        unsigned v = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s_[i_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
            else fail("bad \\u escape");
        }
        return v;
    }

    std::string string() {
        std::string out;
        ++i_;  // opening quote
        for (;;) {
            if (at_end()) fail("unterminated string");
            char c = s_[i_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) fail("control character in string");
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at_end()) fail("unterminated string");
            char e = s_[i_++];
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
                    unsigned cp = hex4();
                    if (cp >= 0xD800 && cp < 0xDC00 && i_ + 1 < s_.size() && s_[i_] == '\\' &&
                        s_[i_ + 1] == 'u') {
                        i_ += 2;
                        unsigned lo = hex4();
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    append_utf8(out, cp);
                    break;
                }
                default: fail("bad escape sequence");
            }
        }
    }

    Json number() {
        size_t start = i_;
        if (s_[i_] == '-') ++i_;
        auto digits = [&] {
            size_t n = 0;
            while (!at_end() && s_[i_] >= '0' && s_[i_] <= '9') {
                ++i_;
                ++n;
            }
            return n;
        };
        if (digits() == 0) fail("bad number");
        if (!at_end() && s_[i_] == '.') {
            ++i_;
            if (digits() == 0) fail("bad number");
        }
        if (!at_end() && (s_[i_] == 'e' || s_[i_] == 'E')) {
            ++i_;
            if (!at_end() && (s_[i_] == '+' || s_[i_] == '-')) ++i_;
            if (digits() == 0) fail("bad number");
        }
        return Json::number(std::strtod(s_.substr(start, i_ - start).c_str(), nullptr));
    }
};

}  // namespace

Json Json::parse(const std::string& text) {
    Parser p(text);
    return p.parse_document();
}

}  // namespace hg
