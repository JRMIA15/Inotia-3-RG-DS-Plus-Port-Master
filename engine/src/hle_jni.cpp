#include "hle_jni.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <unordered_map>
#include <variant>

namespace inotia3 {

namespace {

// Minimal recursive-descent JSON parser tailored for game_assets.json
class JsonParser {
public:
    explicit JsonParser(const std::string& src) : s_(src) {}

    bool skipWs() {
        while (p_ < s_.size() && (s_[p_] == ' ' || s_[p_] == '\t' || s_[p_] == '\r' || s_[p_] == '\n')) {
            p_++;
        }
        return p_ < s_.size();
    }

    bool consume(char ch) {
        if (!skipWs() || s_[p_] != ch) return false;
        p_++;
        return true;
    }

    bool parseString(std::string& out) {
        if (!consume('"')) return false;
        out.clear();
        while (p_ < s_.size()) {
            char ch = s_[p_++];
            if (ch == '"') return true;
            if (ch == '\\' && p_ < s_.size()) {
                char esc = s_[p_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (p_ + 4 <= s_.size()) {
                            uint32_t cp = 0;
                            for (int i = 0; i < 4; ++i) {
                                char h = s_[p_ + static_cast<size_t>(i)];
                                cp <<= 4;
                                if (h >= '0' && h <= '9') cp |= static_cast<uint32_t>(h - '0');
                                else if (h >= 'a' && h <= 'f') cp |= static_cast<uint32_t>(10 + h - 'a');
                                else if (h >= 'A' && h <= 'F') cp |= static_cast<uint32_t>(10 + h - 'A');
                            }
                            p_ += 4;
                            if (cp < 0x80u) {
                                out.push_back(static_cast<char>(cp));
                            } else if (cp < 0x800u) {
                                out.push_back(static_cast<char>(0xc0u | (cp >> 6)));
                                out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
                            } else {
                                out.push_back(static_cast<char>(0xe0u | (cp >> 12)));
                                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3fu)));
                                out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
                            }
                        }
                        break;
                    }
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(ch);
            }
        }
        return false;
    }

    bool parseUInt(uint32_t& out) {
        if (!skipWs()) return false;
        size_t start = p_;
        if (s_[p_] == '-') return false;
        uint64_t val = 0;
        while (p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9') {
            val = val * 10 + static_cast<uint64_t>(s_[p_] - '0');
            p_++;
        }
        if (p_ == start) return false;
        out = static_cast<uint32_t>(val);
        return true;
    }

    bool parseBool(bool& out) {
        if (!skipWs()) return false;
        if (s_.compare(p_, 4, "true") == 0) { p_ += 4; out = true; return true; }
        if (s_.compare(p_, 5, "false") == 0) { p_ += 5; out = false; return true; }
        return false;
    }

    bool skipValue() {
        if (!skipWs()) return false;
        char c = s_[p_];
        if (c == '"') { std::string dummy; return parseString(dummy); }
        if (c == '{') {
            p_++;
            if (consume('}')) return true;
            while (true) {
                std::string k;
                if (!parseString(k) || !consume(':') || !skipValue()) return false;
                if (consume(',')) continue;
                return consume('}');
            }
        }
        if (c == '[') {
            p_++;
            if (consume(']')) return true;
            while (true) {
                if (!skipValue()) return false;
                if (consume(',')) continue;
                return consume(']');
            }
        }
        while (p_ < s_.size() && s_[p_] != ',' && s_[p_] != '}' && s_[p_] != ']') p_++;
        return true;
    }

private:
    const std::string& s_;
    size_t p_ = 0;
};

struct PropGlyph {
    char ch;
    uint8_t width; // 1..5 px in 5-bit row mask (bit 4 = col 0 .. bit 0 = col 4)
    uint8_t rows[8];
};

const PropGlyph& lookupGlyphProp(char rawCh) {
    static constexpr PropGlyph kTable[] = {
        {' ', 2, {0, 0, 0, 0, 0, 0, 0, 0}},
        {'!', 1, {16, 16, 16, 16, 16, 0, 16, 0}},
        {'"', 3, {20, 20, 0, 0, 0, 0, 0, 0}},
        {'#', 5, {10, 31, 10, 10, 31, 10, 0, 0}},
        {'$', 5, {4, 15, 20, 14, 5, 30, 4, 0}},
        {'%', 5, {24, 25, 2, 4, 8, 19, 3, 0}},
        {'&', 5, {12, 18, 20, 8, 21, 18, 13, 0}},
        {'\'', 2, {16, 16, 8, 0, 0, 0, 0, 0}},
        {'(', 3, {4, 8, 16, 16, 16, 8, 4, 0}},
        {')', 3, {16, 8, 4, 4, 4, 8, 16, 0}},
        {'*', 5, {0, 4, 21, 14, 21, 4, 0, 0}},
        {'+', 5, {0, 4, 4, 31, 4, 4, 0, 0}},
        {',', 2, {0, 0, 0, 0, 0, 16, 16, 8}},
        {'-', 3, {0, 0, 0, 28, 0, 0, 0, 0}},
        {'.', 1, {0, 0, 0, 0, 0, 0, 16, 0}},
        {'/', 5, {1, 2, 2, 4, 8, 8, 16, 0}},
        {'0', 4, {12, 18, 18, 18, 18, 18, 12, 0}},
        {'1', 3, {8, 24, 8, 8, 8, 8, 28, 0}},
        {'2', 4, {28, 2, 2, 12, 16, 16, 30, 0}},
        {'3', 4, {28, 2, 2, 12, 2, 2, 28, 0}},
        {'4', 4, {4, 12, 20, 30, 4, 4, 4, 0}},
        {'5', 4, {30, 16, 28, 2, 2, 18, 12, 0}},
        {'6', 4, {12, 16, 16, 28, 18, 18, 12, 0}},
        {'7', 4, {30, 2, 4, 8, 8, 8, 8, 0}},
        {'8', 4, {12, 18, 18, 12, 18, 18, 12, 0}},
        {'9', 4, {12, 18, 18, 14, 2, 4, 24, 0}},
        {':', 1, {0, 16, 16, 0, 16, 16, 0, 0}},
        {';', 2, {0, 8, 8, 0, 8, 8, 16, 0}},
        {'<', 3, {4, 8, 16, 8, 4, 0, 0, 0}},
        {'=', 4, {0, 0, 30, 0, 30, 0, 0, 0}},
        {'>', 3, {16, 8, 4, 8, 16, 0, 0, 0}},
        {'?', 4, {12, 18, 2, 4, 8, 0, 8, 0}},
        {'@', 5, {14, 17, 23, 21, 23, 16, 14, 0}},
        {'[', 3, {28, 16, 16, 16, 16, 16, 28, 0}},
        {']', 3, {28, 4, 4, 4, 4, 4, 28, 0}},
        {'_', 4, {0, 0, 0, 0, 0, 0, 30, 0}},
        {'A', 5, {14, 17, 17, 31, 17, 17, 17, 0}},
        {'B', 5, {30, 17, 17, 30, 17, 17, 30, 0}},
        {'C', 4, {14, 16, 16, 16, 16, 16, 14, 0}},
        {'D', 5, {30, 17, 17, 17, 17, 17, 30, 0}},
        {'E', 4, {30, 16, 16, 28, 16, 16, 30, 0}},
        {'F', 4, {30, 16, 16, 28, 16, 16, 16, 0}},
        {'G', 5, {14, 17, 16, 23, 17, 17, 15, 0}},
        {'H', 5, {17, 17, 17, 31, 17, 17, 17, 0}},
        {'I', 3, {28, 8, 8, 8, 8, 8, 28, 0}},
        {'J', 4, {14, 4, 4, 4, 4, 20, 8, 0}},
        {'K', 5, {17, 18, 20, 24, 20, 18, 17, 0}},
        {'L', 4, {16, 16, 16, 16, 16, 16, 30, 0}},
        {'M', 5, {17, 27, 21, 21, 17, 17, 17, 0}},
        {'N', 5, {17, 25, 21, 19, 17, 17, 17, 0}},
        {'O', 5, {14, 17, 17, 17, 17, 17, 14, 0}},
        {'P', 5, {30, 17, 17, 30, 16, 16, 16, 0}},
        {'Q', 5, {14, 17, 17, 17, 21, 18, 13, 0}},
        {'R', 5, {30, 17, 17, 30, 20, 18, 17, 0}},
        {'S', 4, {14, 16, 16, 12, 2, 2, 28, 0}},
        {'T', 5, {31, 4, 4, 4, 4, 4, 4, 0}},
        {'U', 5, {17, 17, 17, 17, 17, 17, 14, 0}},
        {'V', 5, {17, 17, 17, 17, 17, 10, 4, 0}},
        {'W', 5, {17, 17, 17, 21, 21, 27, 17, 0}},
        {'X', 5, {17, 17, 10, 4, 10, 17, 17, 0}},
        {'Y', 5, {17, 17, 10, 4, 4, 4, 4, 0}},
        {'Z', 5, {31, 1, 2, 4, 8, 16, 31, 0}},
        {'a', 4, {0, 0, 12, 2, 14, 18, 14, 0}},
        {'b', 4, {16, 16, 28, 18, 18, 18, 28, 0}},
        {'c', 4, {0, 0, 14, 16, 16, 16, 14, 0}},
        {'d', 4, {2, 2, 14, 18, 18, 18, 14, 0}},
        {'e', 4, {0, 0, 12, 18, 30, 16, 14, 0}},
        {'f', 3, {12, 16, 28, 16, 16, 16, 16, 0}},
        {'g', 4, {0, 0, 14, 18, 18, 14, 2, 28}},
        {'h', 4, {16, 16, 28, 18, 18, 18, 18, 0}},
        {'i', 1, {16, 0, 16, 16, 16, 16, 16, 0}},
        {'j', 2, {8, 0, 8, 8, 8, 8, 8, 16}},
        {'k', 4, {16, 16, 18, 20, 24, 20, 18, 0}},
        {'l', 1, {16, 16, 16, 16, 16, 16, 16, 0}},
        {'m', 5, {0, 0, 26, 21, 21, 21, 17, 0}},
        {'n', 4, {0, 0, 28, 18, 18, 18, 18, 0}},
        {'o', 4, {0, 0, 12, 18, 18, 18, 12, 0}},
        {'p', 4, {0, 0, 28, 18, 18, 28, 16, 16}},
        {'q', 4, {0, 0, 14, 18, 18, 14, 2, 2}},
        {'r', 3, {0, 0, 24, 20, 16, 16, 16, 0}},
        {'s', 4, {0, 0, 14, 16, 12, 2, 28, 0}},
        {'t', 3, {8, 8, 28, 8, 8, 8, 4, 0}},
        {'u', 4, {0, 0, 18, 18, 18, 18, 14, 0}},
        {'v', 5, {0, 0, 17, 17, 17, 10, 4, 0}},
        {'w', 5, {0, 0, 17, 17, 21, 21, 10, 0}},
        {'x', 4, {0, 0, 18, 12, 12, 18, 18, 0}},
        {'y', 4, {0, 0, 18, 18, 18, 14, 2, 28}},
        {'z', 4, {0, 0, 30, 4, 8, 16, 30, 0}},
    };
    for (const auto& e : kTable) {
        if (e.ch == rawCh) return e;
    }
    char up = static_cast<char>(std::toupper(static_cast<unsigned char>(rawCh)));
    for (const auto& e : kTable) {
        if (e.ch == up) return e;
    }
    return kTable[0];
}

struct PropGlyph10 {
    char ch;
    uint8_t width; // 1..6 px in 7-bit row mask (bit 6 = col 0 .. bit 0 = col 6)
    uint8_t rows[12]; // rows 0..9 cap/x-height, rows 10..11 descenders
};

const PropGlyph10& lookupGlyphProp10(char rawCh) {
    static constexpr PropGlyph10 kTable10[] = {
        {' ', 2, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {'!', 2, {48, 48, 48, 48, 48, 48, 48, 0, 48, 48, 0, 0}},
        {'"', 4, {52, 52, 52, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {'#', 6, {0, 20, 20, 63, 20, 20, 63, 20, 20, 0, 0, 0}},
        {'$', 5, {8, 30, 41, 40, 28, 10, 11, 30, 8, 0, 0, 0}},
        {'%', 6, {48, 49, 2, 4, 8, 16, 35, 3, 0, 0, 0, 0}},
        {'&', 6, {24, 36, 36, 24, 37, 34, 34, 29, 0, 0, 0, 0}},
        {'\'', 2, {48, 48, 32, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {'(', 3, {16, 32, 32, 64, 64, 64, 64, 32, 32, 16, 0, 0}},
        {')', 3, {32, 16, 16, 8, 8, 8, 8, 16, 16, 32, 0, 0}},
        {'*', 5, {0, 0, 8, 42, 28, 42, 8, 0, 0, 0, 0, 0}},
        {'+', 5, {0, 0, 8, 8, 62, 8, 8, 0, 0, 0, 0, 0}},
        {',', 2, {0, 0, 0, 0, 0, 0, 0, 0, 48, 48, 16, 0}},
        {'-', 4, {0, 0, 0, 0, 60, 0, 0, 0, 0, 0, 0, 0}},
        {'.', 2, {0, 0, 0, 0, 0, 0, 0, 0, 48, 48, 0, 0}},
        {'/', 5, {2, 2, 4, 4, 8, 8, 16, 16, 32, 32, 0, 0}},
        {'0', 5, {28, 34, 34, 34, 34, 34, 34, 34, 34, 28, 0, 0}},
        {'1', 4, {16, 48, 16, 16, 16, 16, 16, 16, 16, 56, 0, 0}},
        {'2', 5, {28, 34, 2, 2, 4, 8, 16, 32, 32, 62, 0, 0}},
        {'3', 5, {28, 34, 2, 2, 12, 2, 2, 2, 34, 28, 0, 0}},
        {'4', 5, {4, 12, 20, 36, 36, 62, 4, 4, 4, 4, 0, 0}},
        {'5', 5, {62, 32, 32, 60, 2, 2, 2, 2, 34, 28, 0, 0}},
        {'6', 5, {28, 34, 32, 32, 60, 34, 34, 34, 34, 28, 0, 0}},
        {'7', 5, {62, 2, 2, 4, 4, 8, 8, 16, 16, 16, 0, 0}},
        {'8', 5, {28, 34, 34, 34, 28, 34, 34, 34, 34, 28, 0, 0}},
        {'9', 5, {28, 34, 34, 34, 30, 2, 2, 2, 34, 28, 0, 0}},
        {':', 2, {0, 0, 0, 48, 48, 0, 0, 0, 48, 48, 0, 0}},
        {';', 2, {0, 0, 0, 48, 48, 0, 0, 0, 48, 48, 16, 0}},
        {'<', 4, {0, 8, 16, 32, 64, 32, 16, 8, 0, 0, 0, 0}},
        {'=', 5, {0, 0, 0, 62, 0, 0, 62, 0, 0, 0, 0, 0}},
        {'>', 4, {0, 64, 32, 16, 8, 16, 32, 64, 0, 0, 0, 0}},
        {'?', 5, {28, 34, 2, 2, 4, 8, 8, 0, 8, 8, 0, 0}},
        {'@', 6, {28, 34, 41, 45, 45, 46, 32, 32, 34, 28, 0, 0}},
        {'[', 3, {56, 32, 32, 32, 32, 32, 32, 32, 32, 56, 0, 0}},
        {'\\', 5, {32, 32, 16, 16, 8, 8, 4, 4, 2, 2, 0, 0}},
        {']', 3, {56, 8, 8, 8, 8, 8, 8, 8, 8, 56, 0, 0}},
        {'^', 5, {8, 20, 34, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {'_', 5, {0, 0, 0, 0, 0, 0, 0, 0, 0, 62, 0, 0}},
        {'`', 2, {32, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {'A', 5, {28, 34, 34, 34, 62, 34, 34, 34, 34, 34, 0, 0}},
        {'B', 5, {60, 34, 34, 34, 60, 34, 34, 34, 34, 60, 0, 0}},
        {'C', 5, {28, 34, 32, 32, 32, 32, 32, 32, 34, 28, 0, 0}},
        {'D', 5, {60, 34, 34, 34, 34, 34, 34, 34, 34, 60, 0, 0}},
        {'E', 5, {62, 32, 32, 32, 60, 32, 32, 32, 32, 62, 0, 0}},
        {'F', 5, {62, 32, 32, 32, 60, 32, 32, 32, 32, 32, 0, 0}},
        {'G', 5, {28, 34, 32, 32, 32, 46, 34, 34, 34, 30, 0, 0}},
        {'H', 5, {34, 34, 34, 34, 62, 34, 34, 34, 34, 34, 0, 0}},
        {'I', 3, {56, 16, 16, 16, 16, 16, 16, 16, 16, 56, 0, 0}},
        {'J', 5, {14, 4, 4, 4, 4, 4, 4, 36, 36, 24, 0, 0}},
        {'K', 5, {34, 34, 36, 40, 48, 40, 36, 34, 34, 34, 0, 0}},
        {'L', 5, {32, 32, 32, 32, 32, 32, 32, 32, 32, 62, 0, 0}},
        {'M', 6, {33, 51, 45, 45, 33, 33, 33, 33, 33, 33, 0, 0}},
        {'N', 5, {34, 50, 42, 42, 38, 38, 34, 34, 34, 34, 0, 0}},
        {'O', 5, {28, 34, 34, 34, 34, 34, 34, 34, 34, 28, 0, 0}},
        {'P', 5, {60, 34, 34, 34, 60, 32, 32, 32, 32, 32, 0, 0}},
        {'Q', 5, {28, 34, 34, 34, 34, 34, 34, 42, 36, 26, 0, 0}},
        {'R', 5, {60, 34, 34, 34, 60, 40, 36, 34, 34, 34, 0, 0}},
        {'S', 5, {28, 34, 32, 32, 28, 2, 2, 2, 34, 28, 0, 0}},
        {'T', 5, {62, 8, 8, 8, 8, 8, 8, 8, 8, 8, 0, 0}},
        {'U', 5, {34, 34, 34, 34, 34, 34, 34, 34, 34, 28, 0, 0}},
        {'V', 5, {34, 34, 34, 34, 34, 34, 20, 20, 8, 8, 0, 0}},
        {'W', 6, {33, 33, 33, 33, 33, 45, 45, 45, 51, 18, 0, 0}},
        {'X', 5, {34, 34, 20, 20, 8, 8, 20, 20, 34, 34, 0, 0}},
        {'Y', 5, {34, 34, 20, 20, 8, 8, 8, 8, 8, 8, 0, 0}},
        {'Z', 5, {62, 2, 2, 4, 8, 16, 32, 32, 32, 62, 0, 0}},
        {'a', 5, {0, 0, 0, 28, 2, 30, 34, 34, 34, 30, 0, 0}},
        {'b', 5, {32, 32, 32, 60, 34, 34, 34, 34, 34, 60, 0, 0}},
        {'c', 4, {0, 0, 0, 28, 32, 32, 32, 32, 32, 28, 0, 0}},
        {'d', 5, {2, 2, 2, 30, 34, 34, 34, 34, 34, 30, 0, 0}},
        {'e', 5, {0, 0, 0, 28, 34, 62, 32, 32, 34, 28, 0, 0}},
        {'f', 4, {12, 16, 16, 60, 16, 16, 16, 16, 16, 16, 0, 0}},
        {'g', 5, {0, 0, 0, 30, 34, 34, 34, 34, 30, 2, 34, 28}},
        {'h', 5, {32, 32, 32, 60, 34, 34, 34, 34, 34, 34, 0, 0}},
        {'i', 2, {48, 0, 0, 48, 48, 48, 48, 48, 48, 48, 0, 0}},
        {'j', 3, {16, 0, 0, 16, 16, 16, 16, 16, 16, 16, 48, 0}},
        {'k', 4, {32, 32, 32, 36, 40, 48, 40, 36, 34, 34, 0, 0}},
        {'l', 2, {48, 48, 48, 48, 48, 48, 48, 48, 48, 16, 0, 0}},
        {'m', 6, {0, 0, 0, 52, 42, 42, 42, 42, 42, 42, 0, 0}},
        {'n', 5, {0, 0, 0, 60, 34, 34, 34, 34, 34, 34, 0, 0}},
        {'o', 5, {0, 0, 0, 28, 34, 34, 34, 34, 34, 28, 0, 0}},
        {'p', 5, {0, 0, 0, 60, 34, 34, 34, 34, 60, 32, 32, 32}},
        {'q', 5, {0, 0, 0, 30, 34, 34, 34, 34, 30, 2, 2, 2}},
        {'r', 4, {0, 0, 0, 44, 48, 32, 32, 32, 32, 32, 0, 0}},
        {'s', 4, {0, 0, 0, 28, 32, 24, 4, 4, 36, 24, 0, 0}},
        {'t', 4, {16, 16, 16, 60, 16, 16, 16, 16, 18, 12, 0, 0}},
        {'u', 5, {0, 0, 0, 34, 34, 34, 34, 34, 34, 30, 0, 0}},
        {'v', 5, {0, 0, 0, 34, 34, 34, 20, 20, 8, 8, 0, 0}},
        {'w', 6, {0, 0, 0, 33, 33, 33, 45, 45, 45, 18, 0, 0}},
        {'x', 5, {0, 0, 0, 34, 20, 8, 8, 20, 34, 34, 0, 0}},
        {'y', 5, {0, 0, 0, 34, 34, 34, 34, 34, 30, 2, 34, 28}},
        {'z', 5, {0, 0, 0, 62, 4, 8, 16, 32, 32, 62, 0, 0}},
        {'{', 3, {24, 32, 32, 32, 64, 32, 32, 32, 32, 24, 0, 0}},
        {'|', 2, {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 0, 0}},
        {'}', 3, {48, 8, 8, 8, 4, 8, 8, 8, 8, 48, 0, 0}},
        {'~', 5, {0, 0, 0, 24, 38, 0, 0, 0, 0, 0, 0, 0}},
    };
    for (const auto& e : kTable10) {
        if (e.ch == rawCh) return e;
    }
    char up = static_cast<char>(std::toupper(static_cast<unsigned char>(rawCh)));
    for (const auto& e : kTable10) {
        if (e.ch == up) return e;
    }
    return kTable10[0];
}

void scaledGlyphMetrics(int safeSize, char ch, int& outW, int& outH, int& outGap) {
    if (safeSize >= 19) {
        int rawW = static_cast<int>(lookupGlyphProp10(ch).width);
        outW = (rawW * 3 + 1) / 2;
        outH = 15;
        outGap = 2;
    } else if (safeSize >= 11) {
        outW = static_cast<int>(lookupGlyphProp10(ch).width);
        outH = 12;
        outGap = 1;
    } else {
        outW = static_cast<int>(lookupGlyphProp(ch).width);
        outH = 7;
        outGap = 1;
    }
}

int fontScaleForSize(int safeSize) {
    return (safeSize >= 19) ? 2 : 1;
}

std::string normalizeDialogText(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c == 0xE2u && i + 2 < raw.size()) {
            unsigned char b1 = static_cast<unsigned char>(raw[i + 1]);
            unsigned char b2 = static_cast<unsigned char>(raw[i + 2]);
            if (b1 == 0x80u) {
                if (b2 == 0x98u || b2 == 0x99u) { out.push_back('\''); i += 2; continue; }
                if (b2 == 0x9Cu || b2 == 0x9Du) { out.push_back('"'); i += 2; continue; }
                if (b2 == 0x93u || b2 == 0x94u) { out.push_back('-'); i += 2; continue; }
                if (b2 == 0xA6u) { out += "..."; i += 2; continue; }
            }
        }
        if (c < 0x80u) {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

void md5Bytes(const uint8_t* input, size_t inputLen, uint8_t out[16]) {
    static constexpr uint32_t s[64] = {
        7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
        5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
        4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
        6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21
    };
    uint32_t K[64];
    for (int i = 0; i < 64; ++i) {
        K[i] = static_cast<uint32_t>(std::floor(std::abs(std::sin(static_cast<double>(i + 1))) * 4294967296.0));
    }
    uint64_t bitLen = static_cast<uint64_t>(inputLen) * 8ULL;
    size_t padLen = ((56u - ((inputLen + 1u) % 64u)) + 64u) % 64u;
    std::vector<uint8_t> msg(inputLen + 1u + padLen + 8u, 0);
    if (inputLen > 0 && input) std::memcpy(msg.data(), input, inputLen);
    msg[inputLen] = 0x80u;
    std::memcpy(msg.data() + msg.size() - 8u, &bitLen, 8);

    uint32_t a0 = 0x67452301u, b0 = 0xefcdab89u, c0 = 0x98badcfeu, d0 = 0x10325476u;
    uint32_t M[16];
    for (size_t off = 0; off < msg.size(); off += 64u) {
        std::memcpy(M, msg.data() + off, 64);
        uint32_t A = a0, B = b0, C = c0, D = d0;
        for (int i = 0; i < 64; ++i) {
            uint32_t F = 0;
            int g = 0;
            if (i < 16) { F = (B & C) | (~B & D); g = i; }
            else if (i < 32) { F = (D & B) | (~D & C); g = (5 * i + 1) % 16; }
            else if (i < 48) { F = B ^ C ^ D; g = (3 * i + 5) % 16; }
            else { F = C ^ (B | ~D); g = (7 * i) % 16; }
            F = F + A + K[i] + M[g];
            A = D; D = C; C = B;
            uint32_t sh = s[i];
            B = B + ((F << sh) | (F >> (32u - sh)));
        }
        a0 += A; b0 += B; c0 += C; d0 += D;
    }
    std::memcpy(out, &a0, 4);
    std::memcpy(out + 4, &b0, 4);
    std::memcpy(out + 8, &c0, 4);
    std::memcpy(out + 12, &d0, 4);
}

std::vector<std::string> parseMethodSigParams(const std::string& sig) {
    size_t close = sig.find(')');
    std::string paramStr = (close != std::string::npos && close > 1) ? sig.substr(1, close - 1) : std::string();
    std::vector<std::string> params;
    size_t i = 0;
    while (i < paramStr.size()) {
        char ch = paramStr[i];
        if (ch == '[') {
            size_t start = i;
            while (i < paramStr.size() && paramStr[i] == '[') i++;
            if (i < paramStr.size() && paramStr[i] == 'L') {
                size_t semi = paramStr.find(';', i);
                i = (semi != std::string::npos) ? semi + 1 : paramStr.size();
            } else if (i < paramStr.size()) {
                i++;
            }
            params.push_back(paramStr.substr(start, i - start));
        } else if (ch == 'L') {
            size_t semi = paramStr.find(';', i);
            size_t end = (semi != std::string::npos) ? semi + 1 : paramStr.size();
            params.push_back(paramStr.substr(i, end - i));
            i = end;
        } else {
            params.push_back(std::string(1, ch));
            i++;
        }
    }
    return params;
}

std::string stripJpgExt(std::string s) {
    if (s.size() >= 4) {
        std::string tail = s.substr(s.size() - 4);
        for (char& c : tail) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (tail == ".jpg") s.resize(s.size() - 4);
    }
    return s;
}

} // namespace

bool loadHleManifestJson(const std::string& jsonPath, HleManifest& out) {
    std::ifstream ifs(jsonPath);
    if (!ifs) return false;
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    JsonParser jp(content);
    if (!jp.consume('{')) return false;
    if (jp.consume('}')) return true;

    while (true) {
        std::string key;
        if (!jp.parseString(key) || !jp.consume(':')) return false;
        if (key == "version") { if (!jp.parseUInt(out.version)) return false; }
        else if (key == "binSize") { if (!jp.parseUInt(out.binSize)) return false; }
        else if (key == "totalFiles") { if (!jp.parseUInt(out.totalFiles)) return false; }
        else if (key == "audioFiles") { if (!jp.parseUInt(out.audioFiles)) return false; }
        else if (key == "files") {
            if (!jp.consume('{')) return false;
            if (!jp.consume('}')) {
                while (true) {
                    std::string fname;
                    if (!jp.parseString(fname) || !jp.consume(':') || !jp.consume('{')) return false;
                    AssetEntry ent;
                    if (!jp.consume('}')) {
                        while (true) {
                            std::string fkey;
                            if (!jp.parseString(fkey) || !jp.consume(':')) return false;
                            if (fkey == "offset") { if (!jp.parseUInt(ent.offset)) return false; }
                            else if (fkey == "length") { if (!jp.parseUInt(ent.length)) return false; }
                            else if (fkey == "isAudio") { if (!jp.parseBool(ent.isAudio)) return false; }
                            else { if (!jp.skipValue()) return false; }
                            if (jp.consume(',')) continue;
                            if (!jp.consume('}')) return false;
                            break;
                        }
                    }
                    out.files[std::move(fname)] = ent;
                    if (jp.consume(',')) continue;
                    if (!jp.consume('}')) return false;
                    break;
                }
            }
        } else if (key == "xmlStrings") {
            if (!jp.consume('{')) return false;
            if (!jp.consume('}')) {
                while (true) {
                    std::string tbl;
                    if (!jp.parseString(tbl) || !jp.consume(':') || !jp.consume('{')) return false;
                    auto& tblMap = out.xmlStrings[std::move(tbl)];
                    if (!jp.consume('}')) {
                        while (true) {
                            std::string xkey;
                            if (!jp.parseString(xkey) || !jp.consume(':') || !jp.consume('[')) return false;
                            std::vector<std::string> arr;
                            if (!jp.consume(']')) {
                                while (true) {
                                    std::string val;
                                    if (!jp.parseString(val)) return false;
                                    arr.push_back(std::move(val));
                                    if (jp.consume(',')) continue;
                                    if (!jp.consume(']')) return false;
                                    break;
                                }
                            }
                            tblMap[std::move(xkey)] = std::move(arr);
                            if (jp.consume(',')) continue;
                            if (!jp.consume('}')) return false;
                            break;
                        }
                    }
                    if (jp.consume(',')) continue;
                    if (!jp.consume('}')) return false;
                    break;
                }
            }
        } else {
            if (!jp.skipValue()) return false;
        }
        if (jp.consume(',')) continue;
        return jp.consume('}');
    }
}

JniHle::JniHle(ArmCpu& cpu, LibcHle& libc, Gles1Hle& gles, const JniOptions& options)
    : language(options.language.empty() ? "en" : options.language),
      userDir(options.userDir.empty() ? libc.userDir : options.userDir),
      apkPath(options.apkPath.empty() ? libc.apkPath : options.apkPath),
      packageName(options.packageName),
      opts(options),
      virtualStartMs(libc.virtualNowMs),
      cpu_(cpu),
      libc_(libc),
      gles_(gles) {
    if (options.xmlStrings) {
        xmlStrings = *options.xmlStrings;
    }

    jniVtablePtr_ = libc_.mallocGuest(240u * 4u);
    envPtr = libc_.mallocGuest(4u);
    cpu_.writeU32(envPtr, jniVtablePtr_);

    vmVtablePtr_ = libc_.mallocGuest(16u * 4u);
    javaVmPtr = libc_.mallocGuest(4u);
    cpu_.writeU32(javaVmPtr, vmVtablePtr_);

    installJniVtable();
    installVmVtable();

    preInitParamArrRef = allocArray('I', 4u, true);
    sysTimeArrRef = allocArray('J', 1u, true);
    appUpTimeArrRef = allocArray('I', 1u, true);
    pixelArrRef = allocArray('I', 1024u * 1024u, true);
    gyroArrRef = allocArray('F', 3u, true);

    activityRef = allocInstance("com/com2us/inotia3/normal/freefull/google/global/android/common/MainActivity", true);
    rendererClassRef = findOrCreateClass("com/com2us/wrapper/WrapperRenderer");
    soundMgrRef = allocInstance("com/com2us/wrapper/SoundManager", true);
    activeUserRef = allocInstance("com/com2us/module/activeuser/ActiveUser", true);
    userAgreeMgrRef = allocInstance("com/com2us/module/activeuser/useragree/UserAgreeManager", true);
    mercuryRef = allocInstance("com/com2us/module/mercury/Mercury", true);
    offerwallRef = allocInstance("com/com2us/module/offerwall/Offerwall", true);
    inAppRef = allocInstance("com/com2us/module/inapp/InApp", true);

    updateSystemClock();
}

void JniHle::updateSystemClock() {
    auto itSys = objects_.find(sysTimeArrRef);
    if (itSys != objects_.end()) {
        if (auto* arr = std::get_if<JArrayObj>(&itSys->second)) {
            cpu_.writeU64(arr->guestPtr, static_cast<uint64_t>(std::max(0.0, std::floor(libc_.virtualNowMs))));
        }
    }
    auto itUp = objects_.find(appUpTimeArrRef);
    if (itUp != objects_.end()) {
        if (auto* arr = std::get_if<JArrayObj>(&itUp->second)) {
            uint32_t up = static_cast<uint32_t>(std::max(0.0, std::floor(libc_.virtualNowMs - virtualStartMs)));
            cpu_.writeU32(arr->guestPtr, up);
        }
    }
}

void JniHle::trackLocal(uint32_t ref, bool global) {
    if (global) {
        globalRefs_.insert(ref);
        return;
    }
    if (!localFrames_.empty()) {
        localFrames_.back().push_back(ref);
    }
}

uint32_t JniHle::allocString(const std::string& val, bool global) {
    uint32_t ref = nextObjRef_++;
    objects_[ref] = JStringObj{val};
    trackLocal(ref, global);
    return ref;
}

uint32_t JniHle::allocInstance(const std::string& className, bool global) {
    uint32_t ref = nextObjRef_++;
    objects_[ref] = JInstanceObj{className, {}};
    trackLocal(ref, global);
    return ref;
}

uint32_t JniHle::allocArray(char elemType, uint32_t length, bool global) {
    uint32_t elemSize = (elemType == 'J') ? 8u
                      : (elemType == 'I' || elemType == 'F' || elemType == 'L') ? 4u
                      : (elemType == 'S' || elemType == 'C') ? 2u : 1u;
    uint32_t guestPtr = libc_.mallocGuest(std::max(4u, length * elemSize));
    uint32_t ref = nextObjRef_++;
    objects_[ref] = JArrayObj{elemType, length, guestPtr, elemSize};
    trackLocal(ref, global);
    return ref;
}

uint32_t JniHle::allocByteArray(const uint8_t* bytes, size_t len) {
    uint32_t ref = allocArray('B', static_cast<uint32_t>(len), false);
    auto it = objects_.find(ref);
    if (it != objects_.end() && len > 0 && bytes) {
        if (auto* arr = std::get_if<JArrayObj>(&it->second)) {
            cpu_.writeBytes(arr->guestPtr, bytes, len);
        }
    }
    return ref;
}

uint32_t JniHle::findOrCreateClass(const std::string& rawName) {
    std::string norm = rawName;
    std::replace(norm.begin(), norm.end(), '.', '/');
    auto it = classCache_.find(norm);
    if (it != classCache_.end()) return it->second;
    uint32_t ref = nextObjRef_++;
    objects_[ref] = JClassObj{norm};
    globalRefs_.insert(ref);
    classCache_[norm] = ref;
    return ref;
}

void JniHle::registerJniTrap(int slot, const std::string& name, TrapHandler handler) {
    uint32_t trapAddr = 0x03fc8000u + static_cast<uint32_t>(slot) * 4u;
    cpu_.registerTrap(trapAddr, "JNI:" + name, std::move(handler));
    cpu_.writeU32(jniVtablePtr_ + static_cast<uint32_t>(slot) * 4u, trapAddr);
}

void JniHle::registerVmTrap(int slot, const std::string& name, TrapHandler handler) {
    uint32_t trapAddr = 0x03fc9000u + static_cast<uint32_t>(slot) * 4u;
    cpu_.registerTrap(trapAddr, "JavaVM:" + name, std::move(handler));
    cpu_.writeU32(vmVtablePtr_ + static_cast<uint32_t>(slot) * 4u, trapAddr);
}

void JniHle::installVmVtable() {
    for (int i = 0; i < 16; ++i) {
        registerVmTrap(i, "slot" + std::to_string(i), [](ArmCpu& c) { c.r[0] = 0; });
    }
    registerVmTrap(4, "AttachCurrentThread", [this](ArmCpu& c) {
        if (c.r[1]) c.writeU32(c.r[1], envPtr);
        c.r[0] = 0;
    });
    registerVmTrap(6, "GetEnv", [this](ArmCpu& c) {
        if (c.r[1]) c.writeU32(c.r[1], envPtr);
        c.r[0] = 0;
    });
}

uint32_t JniHle::getMethodId(uint32_t classRef, const std::string& name, const std::string& sig, bool isStatic) {
    std::string className = "unknown";
    auto cit = objects_.find(classRef);
    if (cit != objects_.end()) {
        if (auto* cls = std::get_if<JClassObj>(&cit->second)) className = cls->name;
    }
    std::string key = className + "::" + name + sig + (isStatic ? ":S" : ":I");
    auto it = methodLookup_.find(key);
    if (it != methodLookup_.end()) return it->second;
    uint32_t id = nextMethodId_++;
    methods_[id] = MethodDef{id, className, name, sig, isStatic};
    methodLookup_[key] = id;
    return id;
}

uint32_t JniHle::getFieldId(uint32_t classRef, const std::string& name, const std::string& sig, bool isStatic) {
    std::string className = "unknown";
    auto cit = objects_.find(classRef);
    if (cit != objects_.end()) {
        if (auto* cls = std::get_if<JClassObj>(&cit->second)) className = cls->name;
    }
    std::string key = className + "::" + name + ":" + sig + (isStatic ? ":S" : ":I");
    auto it = fieldLookup_.find(key);
    if (it != fieldLookup_.end()) return it->second;
    uint32_t id = nextFieldId_++;
    fields_[id] = FieldDef{id, className, name, sig, isStatic};
    fieldLookup_[key] = id;
    return id;
}

std::vector<int64_t> JniHle::readJniArgs(ArmCpu& c, int style, const std::vector<std::string>& paramTypes) {
    std::vector<int64_t> values;
    auto read64Signed = [&](uint32_t loAddr, uint32_t hiAddr) -> int64_t {
        uint64_t lo = c.readU32(loAddr);
        uint64_t hi = c.readU32(hiAddr);
        return static_cast<int64_t>((hi << 32) | lo);
    };
    if (style == 2) { // arr (jvalue*)
        uint32_t arrPtr = c.r[3];
        for (size_t i = 0; i < paramTypes.size(); ++i) {
            if (paramTypes[i] == "J") {
                values.push_back(read64Signed(arrPtr + static_cast<uint32_t>(i * 8), arrPtr + static_cast<uint32_t>(i * 8 + 4)));
            } else {
                values.push_back(static_cast<int64_t>(c.readU32(arrPtr + static_cast<uint32_t>(i * 8))));
            }
        }
        return values;
    }
    if (style == 1) { // va_list
        uint32_t ap = c.r[3];
        for (const auto& p : paramTypes) {
            if (p == "J" || p == "D") {
                if ((ap & 7u) != 0) ap += 4u;
                values.push_back(read64Signed(ap, ap + 4u));
                ap += 8u;
            } else {
                values.push_back(static_cast<int64_t>(c.readU32(ap)));
                ap += 4u;
            }
        }
        return values;
    }
    // style == 0: varargs
    int regIdx = 3;
    uint32_t spOff = 0;
    for (const auto& p : paramTypes) {
        if (p == "J" || p == "D") {
            if (regIdx <= 3 && (regIdx & 1) == 1) regIdx++;
            if (regIdx <= 2) {
                uint64_t lo = c.r[static_cast<size_t>(regIdx)];
                uint64_t hi = c.r[static_cast<size_t>(regIdx + 1)];
                values.push_back(static_cast<int64_t>((hi << 32) | lo));
                regIdx += 2;
            } else {
                if ((spOff & 7u) != 0) spOff += 4u;
                values.push_back(read64Signed(c.r[13] + spOff, c.r[13] + spOff + 4u));
                spOff += 8u;
            }
        } else {
            if (regIdx <= 3) {
                values.push_back(static_cast<int64_t>(c.r[static_cast<size_t>(regIdx++)]));
            } else {
                values.push_back(static_cast<int64_t>(c.readU32(c.r[13] + spOff)));
                spOff += 4u;
            }
        }
    }
    return values;
}

std::string JniHle::getStringValue(uint32_t ref) const {
    auto it = objects_.find(ref);
    if (it == objects_.end()) return {};
    if (auto* s = std::get_if<JStringObj>(&it->second)) return s->value;
    return {};
}

std::string JniHle::getByteArrayText(uint32_t ref) const {
    auto it = objects_.find(ref);
    if (it == objects_.end()) return {};
    if (auto* arr = std::get_if<JArrayObj>(&it->second)) {
        std::string out = cpu_.readCString(arr->guestPtr, arr->length);
        return out;
    }
    return {};
}

int JniHle::measureLineWidth(const std::string& rawText, int fontSize) const {
    std::string text = normalizeDialogText(rawText);
    if (text.empty()) return 0;
    int safeSize = std::max(8, fontSize > 0 ? fontSize : 14);
    int w = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        int gw = 0, gh = 0, gap = 1;
        scaledGlyphMetrics(safeSize, text[i], gw, gh, gap);
        w += gw;
        if (i + 1 < text.size()) w += gap;
    }
    return std::max(1, w);
}

JniHle::TextLayout JniHle::layoutTextInRect(const std::string& rawText, int fontSize, int rectWidth, int isBreak) const {
    std::string text = normalizeDialogText(rawText);
    int safeSize = std::max(8, fontSize > 0 ? fontSize : 14);
    int scale = fontScaleForSize(safeSize);
    int lineHeight = (scale >= 2)
        ? std::max(18, static_cast<int>(std::ceil(safeSize * 1.1)))
        : (safeSize >= 11 ? std::max(12, safeSize) : std::clamp(safeSize - 2, 10, 12));
    if (lineHeight % 2 != 0) lineHeight++;
    if (text.empty() || rectWidth <= 0) return {{}, 0, 0, lineHeight};

    int maxW = std::min(1024, std::max(1, rectWidth));
    std::vector<std::string> paragraphs;
    {
        size_t pos = 0;
        while (true) {
            size_t nl = text.find('\n', pos);
            if (nl == std::string::npos) {
                paragraphs.push_back(text.substr(pos));
                break;
            }
            paragraphs.push_back(text.substr(pos, nl - pos));
            pos = nl + 1;
        }
    }

    std::vector<std::string> lines;
    int maxLineW = 0;

    for (const auto& para : paragraphs) {
        if (para.empty()) {
            lines.emplace_back();
            continue;
        }
        size_t start = 0;
        while (start < para.size()) {
            std::string remaining = para.substr(start);
            int remW = measureLineWidth(remaining, safeSize);
            if (remW <= maxW) {
                lines.push_back(remaining);
                maxLineW = std::max(maxLineW, remW);
                break;
            }
            size_t lo = 1, hi = remaining.size(), fit = 1;
            while (lo <= hi) {
                size_t mid = (lo + hi) >> 1;
                int w = measureLineWidth(remaining.substr(0, mid), safeSize);
                if (w <= maxW) {
                    fit = mid;
                    lo = mid + 1;
                } else {
                    hi = mid - 1;
                }
            }
            size_t end = fit;
            if (isBreak == 1 && end < remaining.size() && !std::isspace(static_cast<unsigned char>(remaining[end]))) {
                size_t back = end;
                while (back > 1 && !std::isspace(static_cast<unsigned char>(remaining[back - 1]))) back--;
                if (back > 1) end = back;
            }
            std::string seg = remaining.substr(0, end);
            while (!seg.empty() && std::isspace(static_cast<unsigned char>(seg.back()))) seg.pop_back();
            lines.push_back(seg);
            maxLineW = std::max(maxLineW, measureLineWidth(seg, safeSize));
            start += end;
            while (start < para.size() && para[start] == ' ') start++;
        }
    }

    int width = std::min(std::min(1024, std::max(1, rectWidth)), std::max(1, maxLineW + 2));
    int height = std::min(1024, std::max(lineHeight, static_cast<int>(lines.size()) * lineHeight));
    return {std::move(lines), width, height, lineHeight};
}

void JniHle::drawGlyphLine(uint32_t dst, int strideW, int maxH, const std::string& rawText,
                           int startX, int baseY, int safeSize) {
    std::string text = normalizeDialogText(rawText);
    int gx = startX;
    for (size_t ci = 0; ci < text.size(); ++ci) {
        int outW = 0, outH = 0, gap = 1;
        scaledGlyphMetrics(safeSize, text[ci], outW, outH, gap);
        if (gx >= 0 && gx + outW <= strideW) {
            if (safeSize >= 19) {
                const auto& g10 = lookupGlyphProp10(text[ci]);
                const int rw = static_cast<int>(g10.width);
                auto sample10 = [&](int sx, int sy) -> bool {
                    if (sx < 0 || sx >= rw || sy < 0 || sy >= 12) return false;
                    return (g10.rows[sy] & (1u << (5 - sx))) != 0;
                };
                for (int dy = 0; dy < outH; ++dy) {
                    int py = baseY + dy;
                    if (py < 0 || py >= maxH) continue;
                    int sy0 = (dy * 12) / outH;
                    int sy1 = std::min(11, sy0 + 1);
                    int fy = (dy * 12) % outH;
                    for (int dx = 0; dx < outW; ++dx) {
                        int px = gx + dx;
                        if (px >= strideW) continue;
                        int sx0 = (dx * rw) / outW;
                        int sx1 = std::min(rw - 1, sx0 + 1);
                        int fx = (dx * rw) % outW;
                        int c00 = sample10(sx0, sy0) ? 1 : 0;
                        int c10 = sample10(sx1, sy0) ? 1 : 0;
                        int c01 = sample10(sx0, sy1) ? 1 : 0;
                        int c11 = sample10(sx1, sy1) ? 1 : 0;
                        int w00 = (outW - fx) * (outH - fy);
                        int w10 = fx * (outH - fy);
                        int w01 = (outW - fx) * fy;
                        int w11 = fx * fy;
                        int cov = (c00 * w00 + c10 * w10 + c01 * w01 + c11 * w11) * 255 / (outW * outH);
                        if (cov >= 192) cov = 255;
                        else if (cov < 48) cov = 0;
                        if (cov > 0) {
                            uint32_t rgba = (static_cast<uint32_t>(cov) << 24) | 0x00ffffffu;
                            cpu_.writeU32(dst + static_cast<uint32_t>((py * strideW + px) * 4), rgba);
                        }
                    }
                }
            } else if (safeSize >= 11) {
                const auto& g10 = lookupGlyphProp10(text[ci]);
                const int rw = static_cast<int>(g10.width);
                auto lit = [&](int sx, int sy) -> bool {
                    if (sx < 0 || sx >= rw || sy < 0 || sy >= 12) return false;
                    return (g10.rows[sy] & (1u << (5 - sx))) != 0;
                };
                for (int dy = 0; dy < 12; ++dy) {
                    int py = baseY + dy;
                    if (py < 0 || py >= maxH) continue;
                    for (int dx = 0; dx < rw; ++dx) {
                        int px = gx + dx;
                        if (px >= strideW) continue;
                        if (lit(dx, dy)) {
                            cpu_.writeU32(dst + static_cast<uint32_t>((py * strideW + px) * 4), 0xffffffffu);
                        } else {
                            bool l = lit(dx - 1, dy), r = lit(dx + 1, dy);
                            bool u = lit(dx, dy - 1), d = lit(dx, dy + 1);
                            bool corner = (l && u && !r && !d) || (r && u && !l && !d) ||
                                          (l && d && !r && !u) || (r && d && !l && !u);
                            if (corner) {
                                cpu_.writeU32(dst + static_cast<uint32_t>((py * strideW + px) * 4), 0x58ffffffu);
                            }
                        }
                    }
                }
            } else {
                const auto& g = lookupGlyphProp(text[ci]);
                int rawW = static_cast<int>(g.width);
                for (int ry = 0; ry < 8; ++ry) {
                    uint8_t bits = g.rows[ry];
                    if (bits == 0) continue;
                    int py = baseY + ry;
                    if (py < 0 || py >= maxH) continue;
                    for (int rx = 0; rx < rawW; ++rx) {
                        if ((bits & (1u << (4 - rx))) == 0) continue;
                        int px = gx + rx;
                        if (px >= strideW) continue;
                        cpu_.writeU32(dst + static_cast<uint32_t>((py * strideW + px) * 4), 0xffffffffu);
                    }
                }
            }
        }
        gx += outW + gap;
    }
}

std::pair<int, int> JniHle::renderSingleText(const std::string& rawText, int fontSize) {
    std::string text = normalizeDialogText(rawText);
    auto it = objects_.find(pixelArrRef);
    if (it == objects_.end() || text.empty()) return {0, 0};
    auto* pxObj = std::get_if<JArrayObj>(&it->second);
    if (!pxObj) return {0, 0};

    int safeSize = std::max(8, fontSize > 0 ? fontSize : 14);
    int w = std::min(1024, std::max(1, measureLineWidth(text, safeSize) + 2));
    int minH = (safeSize >= 19) ? 17 : (safeSize >= 11 ? 14 : 11);
    int h = std::min(1024, std::max(minH, safeSize + 2));
    size_t clearBytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
    if (pxObj->guestPtr + clearBytes <= cpu_.mem.size()) {
        std::memset(&cpu_.mem[pxObj->guestPtr], 0, clearBytes);
    }
    drawGlyphLine(pxObj->guestPtr, w, h, text, 1, 1, safeSize);
    return {w, h};
}

std::pair<int, int> JniHle::renderTextInRect(const std::string& rawText, int fontSize, int align, int rectW, int isBreak) {
    std::string text = normalizeDialogText(rawText);
    auto it = objects_.find(pixelArrRef);
    if (it == objects_.end() || text.empty() || rectW <= 0) return {0, 0};
    auto* pxObj = std::get_if<JArrayObj>(&it->second);
    if (!pxObj) return {0, 0};

    int safeSize = std::max(8, fontSize > 0 ? fontSize : 14);
    const int strideW = std::min(1024, std::max(1, rectW));
    TextLayout layout = layoutTextInRect(text, safeSize, std::max(1, strideW - 2), isBreak);
    if (layout.lines.empty()) return {0, 0};

    int totalH = std::min(1024, std::max(1, layout.height + 2));
    size_t clearBytes = static_cast<size_t>(strideW) * static_cast<size_t>(totalH) * 4u;
    if (pxObj->guestPtr + clearBytes <= cpu_.mem.size()) {
        std::memset(&cpu_.mem[pxObj->guestPtr], 0, clearBytes);
    }

    for (size_t li = 0; li < layout.lines.size(); ++li) {
        const std::string& line = layout.lines[li];
        int baseY = 1 + static_cast<int>(li) * layout.lineHeight;
        if (baseY >= totalH) break;
        int lineW = measureLineWidth(line, safeSize);
        int startX = 1;
        if (align == 1) startX = std::max(1, (strideW - lineW) / 2);
        else if (align == 2) startX = std::max(1, strideW - lineW - 1);
        drawGlyphLine(pxObj->guestPtr, strideW, totalH, line, startX, baseY, safeSize);
    }
    return {strideW, totalH};
}

void JniHle::findCurSound(bool isStreaming) {
    if (isStreaming) {
        curBgmId_ = -1;
        for (const auto& kv : soundIds_) {
            if (kv.second.isStreaming && kv.second.state == 0) {
                curBgmId_ = kv.first;
                return;
            }
        }
        return;
    }
    curEftId_ = -1;
    for (const auto& kv : soundIds_) {
        if (!kv.second.isStreaming && kv.second.state == 0) {
            curEftId_ = kv.first;
            return;
        }
    }
}

uint32_t JniHle::invokeJavaMethod(uint32_t mid, uint32_t targetRef, const std::vector<int64_t>& args) {
    (void)targetRef;
    lastRet64_ = 0;
    auto mit = methods_.find(mid);
    if (mit == methods_.end()) return 0;
    const MethodDef& m = mit->second;
    auto argU32 = [&](size_t idx) -> uint32_t {
        return idx < args.size() ? static_cast<uint32_t>(args[idx]) : 0u;
    };
    auto argS32 = [&](size_t idx) -> int32_t {
        return idx < args.size() ? static_cast<int32_t>(args[idx]) : 0;
    };

    const std::string& n = m.name;
    if (n == "GetUserDir") return allocString(userDir);
    if (n == "GetApkFilePath") return allocString(apkPath);
    if (n == "GetPackageName") {
        if (m.sig == "()Ljava/lang/Object;") return allocByteArray(packageName);
        return allocString(packageName);
    }
    if (n == "GetTextEncodingType") return allocString("UTF-8");
    if (n == "GetLanguage") return allocString(language);
    if (n == "GetLanguageName") {
        if (language == "ko") return allocString("Korean");
        if (language == "ja") return allocString("Japanese");
        if (language == "zh" || language == "zh-Hans" || language == "zh-Hant") return allocString("Chinese");
        if (language == "fr") return allocString("French");
        if (language == "de") return allocString("German");
        if (language == "id") return allocString("Indonesian");
        return allocString("English");
    }
    if (n == "GetModel") return allocString("Anbernic-RGDS-Plus");
    if (n == "GetSystemversion") return allocString("A 4.4.4");
    if (n == "GetUDID") return allocString("123456789012345");
    if (n == "GetPhoneNumber") return allocString("01000000000");
    if (n == "GetMIN") return allocString("1000000000");
    if (n == "getMacAddress" || n == "getMacAddressEx") return allocString("02:00:00:00:00:00");

    if (n == "GetFileDescriptor" || n == "GetFileOffsetAndLength") {
        std::string filename = getStringValue(argU32(0));
        auto oit = objects_.find(argU32(1));
        JArrayObj* valArr = (oit != objects_.end()) ? std::get_if<JArrayObj>(&oit->second) : nullptr;
        bool closeDirectly = (n == "GetFileOffsetAndLength") || (argU32(2) != 0);
        auto slice = libc_.openAssetSlice(filename);
        if (!slice) {
            if (valArr) {
                cpu_.writeU32(valArr->guestPtr, 0xffffffffu);
                cpu_.writeU32(valArr->guestPtr + 4u, 0xffffffffu);
            }
            return 0u;
        }
        if (valArr) {
            cpu_.writeU32(valArr->guestPtr, slice->offset);
            cpu_.writeU32(valArr->guestPtr + 4u, slice->length);
        }
        if (closeDirectly) {
            libc_.closeFd(slice->fd);
            return 0u;
        }
        uint32_t fdRef = nextObjRef_++;
        objects_[fdRef] = JFdObj{slice->fd};
        return fdRef;
    }
    if (n == "CloseFileDescriptor") return 0u;
    if (n == "SetSourceSize") {
        int w = argS32(0), h = argS32(1);
        if (w > 0 && h > 0) gles_.resizeFramebuffer(w, h);
        return 0u;
    }
    if (n == "IsSystemFont") return 1u;
    if (n == "SetViewPort" || n == "ShowLogo" || n == "HideLogo" || n == "ShowSplash" || n == "HideSplash" ||
        n == "StartProgress" || n == "StopProgress" || n == "UseSystemFont" || n == "ReleaseSystemFont") {
        return 0u;
    }
    if (n == "SetCurrentTime") { updateSystemClock(); return 0u; }
    if (n == "KillTimer" || n == "UnsetTimer") {
        if (opts.onKillTimer) opts.onKillTimer(argS32(0));
        return 0u;
    }
    if (n == "Flush") { if (opts.onFlush) opts.onFlush(); return 0u; }
    if (n == "DestroyApplication" || n == "ExitGame") { if (opts.onExit) opts.onExit(); return 0u; }
    if (n == "GetAvailableMemory") return 64u * 1024u * 1024u;
    if (n == "IsNetworkAvailable" || n == "IsWifiAvailable" || n == "IsWifiConnected" ||
        n == "IsCracked" || n == "isExitAppIfCracked" || n == "getStatus") return 0u;
    if (n == "getTextViewHeight" || n == "getTextViewWidth") return 1024u;
    if (n == "getTextViewAdditionalLine" || n == "GetTexStoreEnable") return 1u;
    if (n == "GetStringWidth") {
        std::string str = getStringValue(argU32(0));
        if (str.empty()) str = getByteArrayText(argU32(0));
        if (str.empty()) return 0u;
        int fontSize = argS32(1) > 0 ? argS32(1) : 14;
        return static_cast<uint32_t>(std::min(1024, measureLineWidth(str, fontSize) + 2));
    }
    if (n == "GetStringWidthHeightInRect") {
        std::string str = getStringValue(argU32(0));
        if (str.empty()) str = getByteArrayText(argU32(0));
        int fontSize = argS32(1) > 0 ? argS32(1) : 14;
        int rectW = argS32(3);
        int isBreak = argS32(4);
        TextLayout layout = layoutTextInRect(str, fontSize, rectW, isBreak);
        auto oit = objects_.find(argU32(5));
        if (oit != objects_.end()) {
            if (auto* arr = std::get_if<JArrayObj>(&oit->second)) {
                if (arr->length >= 2u) {
                    cpu_.writeU32(arr->guestPtr, static_cast<uint32_t>(layout.width));
                    cpu_.writeU32(arr->guestPtr + 4u, static_cast<uint32_t>(layout.height));
                }
            }
        }
        return static_cast<uint32_t>(layout.width);
    }
    if (n == "DrawText") {
        std::string str = getByteArrayText(argU32(0));
        int fontSize = argS32(1) > 0 ? argS32(1) : 16;
        auto [w, h] = renderSingleText(str, fontSize);
        (void)h;
        return static_cast<uint32_t>(w) & 0xffffu;
    }
    if (n == "DrawTextInRect") {
        std::string str = getByteArrayText(argU32(0));
        int fontSize = argS32(1) > 0 ? argS32(1) : 16;
        renderTextInRect(str, fontSize, argS32(3), argS32(4), argS32(5));
        return 0u;
    }
    if (n == "GetScreenWidth" || n == "GetRealScreenWidth" ||
        n == "GetOriginSourceWidth" || n == "GetDeviceWidth") return static_cast<uint32_t>(gles_.width);
    if (n == "GetScreenHeight" || n == "GetRealScreenHeight" ||
        n == "GetOriginSourceHeight" || n == "GetDeviceHeight") return static_cast<uint32_t>(gles_.height);
    if (n == "GetZoomRate") { lastRet64_ = 0x3ff0000000000000ULL; return 0u; }
    if (n == "GetSystemCurrentTime") {
        lastRet64_ = static_cast<uint64_t>(std::max(0.0, std::floor(libc_.virtualNowMs)));
        return static_cast<uint32_t>(lastRet64_ & 0xffffffffULL);
    }
    if (n == "GetAppUpTime") {
        return static_cast<uint32_t>(std::max(0.0, std::floor(libc_.virtualNowMs - virtualStartMs)));
    }
    if (n == "GetPixelArray") return pixelArrRef;
    if (n == "GetGyroArray") return gyroArrRef;
    if (n == "UpdateCurTime" || n == "confirmQueueEvent") { updateSystemClock(); return 0u; }
    if (n == "GetTouchCount") return 0u;
    if (n == "SetTimer") {
        if (opts.onSetTimer && args.size() >= 3) {
            opts.onSetTimer(argS32(0), args[1], argS32(2));
        }
        return 0u;
    }
    if (n == "GetTotalMemory" || n == "GetFreeMemory" || n == "GetFreeDiskSpace" ||
        n == "GetExternalMemorySize" || n == "GetInternalMemorySize") return 64u * 1024u * 1024u;
    if (n == "getMaxMemory" || n == "getTotalMemory" ||
        n == "getNativeTotalMemory" || n == "getNativeMaxMemory") {
        lastRet64_ = 64ULL * 1024ULL * 1024ULL;
        return 64u * 1024u * 1024u;
    }
    if (n == "getFreeMemory" || n == "getAllocMemory" ||
        n == "getNativeAllocMemory" || n == "getNativeFreeMemory") {
        lastRet64_ = 32ULL * 1024ULL * 1024ULL;
        return 32u * 1024u * 1024u;
    }
    if (n == "GetStringFromXml") {
        auto tit = xmlStrings.find(getStringValue(argU32(0)));
        if (tit != xmlStrings.end()) {
            auto kit = tit->second.find(getStringValue(argU32(1)));
            if (kit != tit->second.end() && !kit->second.empty()) return allocByteArray(kit->second[0]);
        }
        return 0u;
    }
    if (n == "GetStringFromXmlEx") {
        auto tit = xmlStrings.find(getStringValue(argU32(0)));
        if (tit != xmlStrings.end()) {
            auto kit = tit->second.find(getStringValue(argU32(1)));
            if (kit != tit->second.end() && !kit->second.empty()) {
                int idx = argS32(2);
                const std::string& val = (idx >= 0 && static_cast<size_t>(idx) < kit->second.size())
                                         ? kit->second[static_cast<size_t>(idx)]
                                         : kit->second[0];
                return allocByteArray(val);
            }
        }
        return 0u;
    }
    if (n == "GetSerialno") return allocByteArray("INOTIA3RGDS01");
    if (n == "CheckFileExist") {
        std::string p = getStringValue(argU32(0));
        if (p.empty()) return 0u;
        if (libc_.vfiles.count(libc_.normalizePath(p)) > 0) return 1u;
        if (auto sl = libc_.openAssetSlice(p)) {
            libc_.closeFd(sl->fd);
            return 1u;
        }
        return 0u;
    }
    if (n == "GetTimeZone" || n == "GetGMTOffset") return 0u;
    if (n == "GetCountry") return allocString("US");
    if (n == "GetCountryName") return allocString("United States");
    if (n == "GetSimCountryIso") return allocString("us");
    if (n == "GetCom2usUDID" || n == "getDID") return allocString("123456789012345");
    if (n == "GetRoaming" || n == "GetActiveWifi" || n == "GetActiveNetwork" ||
        n == "GetActiveAirplaneMode" || n == "GetAvailable3gNetwork" || n == "isUsableNetwork") return 0u;
    if (n == "GetActiveUSIM" || n == "SetAppProperty" || n == "RemoveAppProperty" ||
        n == "ShowLicense" || n == "RequestAgreement") return 1u;
    if (n == "GetAppProperty") return 0u;

    // SoundManager
    if (n == "SoundCreate") {
        std::string clean = stripJpgExt(getStringValue(argU32(0)));
        bool isStreaming = (argU32(1) != 0);
        int id = nextSoundId_++;
        soundIds_[id] = SoundSlot{clean, isStreaming, -1, isStreaming ? volBgm_ : volEft_};
        if (opts.onSoundCreate) opts.onSoundCreate(id, clean, isStreaming);
        return static_cast<uint32_t>(id);
    }
    if (n == "SoundPrepare") return soundIds_.count(argS32(0)) ? 0u : static_cast<uint32_t>(-1);
    if (n == "SoundPlay") {
        int id = argS32(0);
        auto it = soundIds_.find(id);
        if (it == soundIds_.end()) return static_cast<uint32_t>(-1);
        it->second.state = 0;
        if (it->second.isStreaming) {
            std::string low = it->second.name;
            for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (low.rfind("ambience_", 0) != 0) {
                curBgmId_ = id;
                for (auto& kv : soundIds_) {
                    if (kv.first != id && kv.second.isStreaming && kv.second.state == 0) {
                        std::string olow = kv.second.name;
                        for (char& ch : olow) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                        if (olow.rfind("ambience_", 0) != 0) {
                            kv.second.state = 1;
                        }
                    }
                }
            }
        } else {
            curEftId_ = id;
        }
        if (opts.onSoundPlay) opts.onSoundPlay(id, argS32(1));
        return 0u;
    }
    if (n == "SoundPause") {
        int id = argS32(0);
        auto it = soundIds_.find(id);
        if (it == soundIds_.end()) return static_cast<uint32_t>(-1);
        it->second.state = 2;
        if (opts.onSoundPause) opts.onSoundPause(id);
        return 0u;
    }
    if (n == "SoundResume") {
        int id = argS32(0);
        auto it = soundIds_.find(id);
        if (it == soundIds_.end()) return static_cast<uint32_t>(-1);
        it->second.state = 0;
        if (opts.onSoundResume) opts.onSoundResume(id);
        return 0u;
    }
    if (n == "SoundStop") {
        int id = argS32(0);
        auto it = soundIds_.find(id);
        if (it == soundIds_.end()) return static_cast<uint32_t>(-1);
        it->second.state = 1;
        if (opts.onSoundStop) opts.onSoundStop(id);
        findCurSound(it->second.isStreaming);
        return 0u;
    }
    if (n == "SoundDestroy") {
        int id = argS32(0);
        auto it = soundIds_.find(id);
        if (it == soundIds_.end()) return static_cast<uint32_t>(-1);
        bool isStreaming = it->second.isStreaming;
        if (opts.onSoundDestroy) opts.onSoundDestroy(id);
        soundIds_.erase(it);
        if ((isStreaming && curBgmId_ == id) || (!isStreaming && curEftId_ == id)) findCurSound(isStreaming);
        return 0u;
    }
    if (n == "GetCurrentPlaying") return static_cast<uint32_t>(argU32(0) != 0 ? curBgmId_ : curEftId_);
    if (n == "GetCurrentState") {
        auto it = soundIds_.find(argS32(0));
        return static_cast<uint32_t>(it != soundIds_.end() ? it->second.state : -1);
    }
    if (n == "StopCurrent") {
        bool isStreaming = (argU32(0) != 0);
        int id = isStreaming ? curBgmId_ : curEftId_;
        if (id >= 0) {
            auto it = soundIds_.find(id);
            if (it != soundIds_.end()) it->second.state = 1;
            if (opts.onSoundStop) opts.onSoundStop(id);
            findCurSound(isStreaming);
        }
        return 0u;
    }
    if (n == "StopAll") {
        bool isStreaming = (argU32(0) != 0);
        for (auto& kv : soundIds_) {
            if (kv.second.isStreaming == isStreaming && kv.second.state == 0) {
                kv.second.state = 1;
                if (opts.onSoundStop) opts.onSoundStop(kv.first);
            }
        }
        if (isStreaming) curBgmId_ = -1;
        else curEftId_ = -1;
        if (opts.onSoundStopAll) opts.onSoundStopAll(isStreaming);
        return 0u;
    }
    if (n == "GetVolume") return static_cast<uint32_t>(argU32(0) != 0 ? volBgm_ : volEft_);
    if (n == "SetVolume") {
        int level = argS32(0);
        bool isStreaming = (argU32(1) != 0);
        if (isStreaming) volBgm_ = level;
        else volEft_ = level;
        for (auto& kv : soundIds_) {
            if (kv.second.isStreaming == isStreaming) kv.second.volume = level;
        }
        if (opts.onSoundStreamVolume) opts.onSoundStreamVolume(level, isStreaming);
        return 0u;
    }
    if (n == "SoundGetVolume") {
        auto it = soundIds_.find(argS32(0));
        return static_cast<uint32_t>(it != soundIds_.end() ? it->second.volume : -1);
    }
    if (n == "SoundSetVolume") {
        int id = argS32(0), level = argS32(1);
        auto it = soundIds_.find(id);
        if (it == soundIds_.end()) return static_cast<uint32_t>(-1);
        it->second.volume = level;
        if (opts.onSoundSetVolume) opts.onSoundSetVolume(id, level);
        return 0u;
    }
    if (n == "SoundVolume") {
        if (opts.onSoundVolume) opts.onSoundVolume(argS32(0));
        return 0u;
    }
    if (n == "CC_MD5") {
        uint8_t digest[16]{};
        auto oit = objects_.find(argU32(0));
        if (oit != objects_.end()) {
            if (auto* arr = std::get_if<JArrayObj>(&oit->second)) {
                if (arr->guestPtr + arr->length <= cpu_.mem.size()) {
                    md5Bytes(&cpu_.mem[arr->guestPtr], arr->length, digest);
                }
            }
        }
        return allocByteArray(digest, 16);
    }
    if (n == "setJNIUserAgreeNotifier") { userAgreeCbPtr = argU32(0); return 0u; }
    if (n == "setJNIActiveUserNotifier") { activeUserCbPtr = argU32(0); return 0u; }
    if (n == "start") {
        if (opts.onActiveUserStart) opts.onActiveUserStart(userAgreeCbPtr, activeUserCbPtr);
        return 0u;
    }
    if (n == "getSoundMgr") return soundMgrRef;
    if (n == "vibrate" || n == "StopVibrate" || n == "Vibrate" || n == "SetTexStoreEnable" ||
        n.rfind("hlpNoticeModule", 0) == 0 || n == "setEnable" || n == "showUserAgreeTerms" ||
        n == "resetUserAgree" || n == "mercuryShowEx" || n == "mercuryShow" || n == "setIsUsingStaging" ||
        n == "show" || n == "close" || n == "setUseTestServer" || n == "hubInit" || n == "initialize" ||
        n == "showPopup" || n == "setNativeIsUsingStaging" || n == "ActivityIndicatorClose" ||
        n == "ActivityIndicatorOpen" || n == "ShowCheckingProgressDialog" || n == "HideCheckingProgressDialog" ||
        n == "alertPopup" || n == "AndroidPopupOpen" || n == "OpenMarketSelectDialog" || n == "GotoCharge" ||
        n == "GotoMoreGames" || n == "GotoURL" || n == "GetNoticeHttp") {
        return 0u;
    }

    if (opts.onLog) {
        opts.onLog("[JNI] Unhandled call " + m.className + "." + m.name + m.sig);
    }
    return 0u;
}

void JniHle::installJniVtable() {
    for (int i = 0; i < 236; ++i) {
        registerJniTrap(i, "slot" + std::to_string(i), [](ArmCpu& c) { c.r[0] = 0; });
    }

    registerJniTrap(4, "GetVersion", [](ArmCpu& c) { c.r[0] = 0x00010006u; });
    registerJniTrap(6, "FindClass", [this](ArmCpu& c) {
        c.r[0] = findOrCreateClass(c.readCString(c.r[1]));
    });

    registerJniTrap(19, "PushLocalFrame", [this](ArmCpu& c) {
        localFrames_.emplace_back();
        c.r[0] = 0;
    });
    registerJniTrap(20, "PopLocalFrame", [this](ArmCpu& c) {
        uint32_t resultRef = c.r[1];
        if (!localFrames_.empty()) {
            auto frame = std::move(localFrames_.back());
            localFrames_.pop_back();
            if (resultRef != 0 && globalRefs_.count(resultRef) == 0 && !localFrames_.empty()) {
                localFrames_.back().push_back(resultRef);
            }
            for (uint32_t ref : frame) {
                if (ref == resultRef || globalRefs_.count(ref) > 0) continue;
                auto it = objects_.find(ref);
                if (it != objects_.end()) {
                    if (auto* arr = std::get_if<JArrayObj>(&it->second)) {
                        if (arr->guestPtr) libc_.freeGuest(arr->guestPtr);
                    }
                    objects_.erase(it);
                }
            }
        }
        c.r[0] = resultRef;
    });

    registerJniTrap(21, "NewGlobalRef", [this](ArmCpu& c) {
        if (c.r[1]) globalRefs_.insert(c.r[1]);
        c.r[0] = c.r[1];
    });
    registerJniTrap(22, "DeleteGlobalRef", [this](ArmCpu& c) {
        globalRefs_.erase(c.r[1]);
        c.r[0] = 0;
    });
    registerJniTrap(23, "DeleteLocalRef", [this](ArmCpu& c) {
        uint32_t ref = c.r[1];
        if (globalRefs_.count(ref) == 0) {
            auto it = objects_.find(ref);
            if (it != objects_.end()) {
                if (auto* arr = std::get_if<JArrayObj>(&it->second)) {
                    if (arr->guestPtr) libc_.freeGuest(arr->guestPtr);
                }
                objects_.erase(it);
            }
        }
        c.r[0] = 0;
    });
    registerJniTrap(24, "IsSameObject", [](ArmCpu& c) { c.r[0] = (c.r[1] == c.r[2]) ? 1u : 0u; });
    registerJniTrap(25, "NewLocalRef", [](ArmCpu& c) { c.r[0] = c.r[1]; });
    registerJniTrap(26, "EnsureLocalCapacity", [](ArmCpu& c) { c.r[0] = 0; });

    for (int s = 27; s <= 30; ++s) {
        registerJniTrap(s, "NewObject_" + std::to_string(s), [this](ArmCpu& c) {
            std::string name = "java/lang/Object";
            auto it = objects_.find(c.r[1]);
            if (it != objects_.end()) {
                if (auto* cls = std::get_if<JClassObj>(&it->second)) name = cls->name;
            }
            c.r[0] = allocInstance(name);
        });
    }

    registerJniTrap(31, "GetObjectClass", [this](ArmCpu& c) {
        auto it = objects_.find(c.r[1]);
        if (it != objects_.end()) {
            if (auto* inst = std::get_if<JInstanceObj>(&it->second)) {
                c.r[0] = findOrCreateClass(inst->className);
                return;
            }
            if (std::holds_alternative<JFdObj>(it->second)) {
                c.r[0] = findOrCreateClass("java/io/FileDescriptor");
                return;
            }
        }
        c.r[0] = findOrCreateClass("java/lang/Object");
    });

    registerJniTrap(33, "GetMethodID", [this](ArmCpu& c) {
        c.r[0] = getMethodId(c.r[1], c.readCString(c.r[2]), c.readCString(c.r[3]), false);
    });
    registerJniTrap(113, "GetStaticMethodID", [this](ArmCpu& c) {
        c.r[0] = getMethodId(c.r[1], c.readCString(c.r[2]), c.readCString(c.r[3]), true);
    });

    registerJniTrap(94, "GetFieldID", [this](ArmCpu& c) {
        c.r[0] = getFieldId(c.r[1], c.readCString(c.r[2]), c.readCString(c.r[3]), false);
    });
    registerJniTrap(144, "GetStaticFieldID", [this](ArmCpu& c) {
        c.r[0] = getFieldId(c.r[1], c.readCString(c.r[2]), c.readCString(c.r[3]), true);
    });

    auto getFieldVal = [this](ArmCpu& c) {
        auto oit = objects_.find(c.r[1]);
        auto fit = fields_.find(c.r[2]);
        if (oit != objects_.end() && fit != fields_.end()) {
            if (auto* fdObj = std::get_if<JFdObj>(&oit->second)) {
                if (fit->second.name == "descriptor") {
                    c.r[0] = static_cast<uint32_t>(fdObj->fd);
                    return;
                }
            }
            if (auto* inst = std::get_if<JInstanceObj>(&oit->second)) {
                auto vi = inst->intFields.find(fit->second.name);
                if (vi != inst->intFields.end()) {
                    c.r[0] = vi->second;
                    return;
                }
            }
        }
        c.r[0] = 0;
    };
    for (int slot : {95, 96, 97, 98, 99, 100, 145, 146, 147, 148, 149, 150}) {
        registerJniTrap(slot, "GetField_" + std::to_string(slot), getFieldVal);
    }

    auto registerMethodGroup = [this](int baseSlot, bool isStatic) {
        for (int group = 0; group < 10; ++group) {
            int s0 = baseSlot + group * 3;
            for (int style = 0; style < 3; ++style) {
                std::string tname = std::string(isStatic ? "CallStatic_" : "Call_") +
                                    std::to_string(group) + "_" + std::to_string(style);
                registerJniTrap(s0 + style, tname, [this, group, style](ArmCpu& c) {
                    auto mit = methods_.find(c.r[2]);
                    std::vector<std::string> params;
                    if (mit != methods_.end()) {
                        params = parseMethodSigParams(mit->second.sig);
                    }
                    auto args = readJniArgs(c, style, params);
                    uint32_t res = invokeJavaMethod(c.r[2], c.r[1], args);
                    if (group == 6 || group == 8) {
                        c.r[0] = static_cast<uint32_t>(lastRet64_ & 0xffffffffULL);
                        c.r[1] = static_cast<uint32_t>((lastRet64_ >> 32) & 0xffffffffULL);
                    } else {
                        c.r[0] = res;
                    }
                });
            }
        }
    };
    registerMethodGroup(34, false);
    registerMethodGroup(114, true);

    registerJniTrap(15, "ExceptionOccurred", [](ArmCpu& c) { c.r[0] = 0; });
    registerJniTrap(228, "ExceptionCheck", [](ArmCpu& c) { c.r[0] = 0; });

    registerJniTrap(163, "NewString", [this](ArmCpu& c) {
        uint32_t ptr = c.r[1], len = c.r[2];
        std::string s;
        s.reserve(len);
        for (uint32_t i = 0; i < len; ++i) {
            uint16_t ch = c.readU16(ptr + i * 2u);
            if (ch < 0x80u) s.push_back(static_cast<char>(ch));
            else s.push_back('?');
        }
        c.r[0] = allocString(s);
    });
    registerJniTrap(164, "GetStringLength", [this](ArmCpu& c) {
        c.r[0] = static_cast<uint32_t>(getStringValue(c.r[1]).size());
    });
    registerJniTrap(165, "GetStringChars", [this](ArmCpu& c) {
        if (c.r[2]) c.writeU8(c.r[2], 1u);
        std::string s = getStringValue(c.r[1]);
        uint32_t buf = libc_.mallocGuest(static_cast<uint32_t>((s.size() + 1u) * 2u));
        for (size_t i = 0; i < s.size(); ++i) {
            c.writeU16(buf + static_cast<uint32_t>(i * 2u), static_cast<uint8_t>(s[i]));
        }
        c.writeU16(buf + static_cast<uint32_t>(s.size() * 2u), 0);
        c.r[0] = buf;
    });
    registerJniTrap(166, "ReleaseStringChars", [this](ArmCpu& c) { libc_.freeGuest(c.r[2]); c.r[0] = 0; });
    registerJniTrap(167, "NewStringUTF", [this](ArmCpu& c) { c.r[0] = allocString(c.readCString(c.r[1])); });
    registerJniTrap(168, "GetStringUTFLength", [this](ArmCpu& c) {
        c.r[0] = static_cast<uint32_t>(getStringValue(c.r[1]).size());
    });
    registerJniTrap(169, "GetStringUTFChars", [this](ArmCpu& c) {
        if (c.r[2]) c.writeU8(c.r[2], 1u);
        c.r[0] = libc_.allocString(getStringValue(c.r[1]));
    });
    registerJniTrap(170, "ReleaseStringUTFChars", [this](ArmCpu& c) { libc_.freeGuest(c.r[2]); c.r[0] = 0; });

    registerJniTrap(171, "GetArrayLength", [this](ArmCpu& c) {
        auto it = objects_.find(c.r[1]);
        if (it != objects_.end()) {
            if (auto* arr = std::get_if<JArrayObj>(&it->second)) { c.r[0] = arr->length; return; }
        }
        c.r[0] = 0;
    });
    registerJniTrap(172, "NewObjectArray", [this](ArmCpu& c) { c.r[0] = allocArray('L', c.r[1]); });
    registerJniTrap(173, "GetObjectArrayElement", [this](ArmCpu& c) {
        auto it = objects_.find(c.r[1]);
        int idx = static_cast<int32_t>(c.r[2]);
        if (it != objects_.end()) {
            if (auto* arr = std::get_if<JArrayObj>(&it->second)) {
                if (idx >= 0 && static_cast<uint32_t>(idx) < arr->length) {
                    c.r[0] = c.readU32(arr->guestPtr + static_cast<uint32_t>(idx) * 4u);
                    return;
                }
            }
        }
        c.r[0] = 0;
    });
    registerJniTrap(174, "SetObjectArrayElement", [this](ArmCpu& c) {
        auto it = objects_.find(c.r[1]);
        int idx = static_cast<int32_t>(c.r[2]);
        if (it != objects_.end()) {
            if (auto* arr = std::get_if<JArrayObj>(&it->second)) {
                if (idx >= 0 && static_cast<uint32_t>(idx) < arr->length) {
                    c.writeU32(arr->guestPtr + static_cast<uint32_t>(idx) * 4u, c.r[3]);
                }
            }
        }
        c.r[0] = 0;
    });

    const std::pair<int, char> creators[] = {
        {175, 'Z'}, {176, 'B'}, {177, 'C'}, {178, 'S'}, {179, 'I'}, {180, 'J'}, {181, 'F'}
    };
    for (const auto& [slot, et] : creators) {
        registerJniTrap(slot, std::string("NewArray_") + et, [this, et](ArmCpu& c) {
            c.r[0] = allocArray(et, c.r[1]);
        });
    }

    for (int slot = 183; slot <= 190; ++slot) {
        registerJniTrap(slot, "GetArrayElements_" + std::to_string(slot), [this](ArmCpu& c) {
            if (c.r[2]) c.writeU8(c.r[2], 0);
            auto it = objects_.find(c.r[1]);
            if (it != objects_.end()) {
                if (auto* arr = std::get_if<JArrayObj>(&it->second)) { c.r[0] = arr->guestPtr; return; }
            }
            c.r[0] = 0;
        });
    }
    for (int slot = 191; slot <= 198; ++slot) {
        registerJniTrap(slot, "ReleaseArrayElements_" + std::to_string(slot), [](ArmCpu& c) { c.r[0] = 0; });
    }
    for (int slot = 199; slot <= 206; ++slot) {
        registerJniTrap(slot, "GetArrayRegion_" + std::to_string(slot), [this](ArmCpu& c) {
            auto it = objects_.find(c.r[1]);
            int start = static_cast<int32_t>(c.r[2]);
            int len = static_cast<int32_t>(c.r[3]);
            uint32_t buf = c.readU32(c.r[13]);
            if (it != objects_.end() && len > 0 && start >= 0) {
                if (auto* arr = std::get_if<JArrayObj>(&it->second)) {
                    if (static_cast<uint32_t>(start) < arr->length) {
                        uint32_t byteStart = arr->guestPtr + static_cast<uint32_t>(start) * arr->elemSize;
                        uint32_t byteLen = std::min<uint32_t>(static_cast<uint32_t>(len), arr->length - static_cast<uint32_t>(start)) * arr->elemSize;
                        if (buf + byteLen <= c.mem.size() && byteStart + byteLen <= c.mem.size()) {
                            std::memmove(&c.mem[buf], &c.mem[byteStart], byteLen);
                        }
                    }
                }
            }
            c.r[0] = 0;
        });
    }
    for (int slot = 207; slot <= 214; ++slot) {
        registerJniTrap(slot, "SetArrayRegion_" + std::to_string(slot), [this](ArmCpu& c) {
            auto it = objects_.find(c.r[1]);
            int start = static_cast<int32_t>(c.r[2]);
            int len = static_cast<int32_t>(c.r[3]);
            uint32_t buf = c.readU32(c.r[13]);
            if (it != objects_.end() && len > 0 && start >= 0) {
                if (auto* arr = std::get_if<JArrayObj>(&it->second)) {
                    if (static_cast<uint32_t>(start) < arr->length) {
                        uint32_t byteStart = arr->guestPtr + static_cast<uint32_t>(start) * arr->elemSize;
                        uint32_t byteLen = std::min<uint32_t>(static_cast<uint32_t>(len), arr->length - static_cast<uint32_t>(start)) * arr->elemSize;
                        if (buf + byteLen <= c.mem.size() && byteStart + byteLen <= c.mem.size()) {
                            std::memmove(&c.mem[byteStart], &c.mem[buf], byteLen);
                        }
                    }
                }
            }
            c.r[0] = 0;
        });
    }

    registerJniTrap(215, "RegisterNatives", [](ArmCpu& c) { c.r[0] = 0; });
    registerJniTrap(219, "GetJavaVM", [this](ArmCpu& c) {
        if (c.r[1]) c.writeU32(c.r[1], javaVmPtr);
        c.r[0] = 0;
    });
    registerJniTrap(222, "GetPrimitiveArrayCritical", [this](ArmCpu& c) {
        if (c.r[2]) c.writeU8(c.r[2], 0);
        auto it = objects_.find(c.r[1]);
        if (it != objects_.end()) {
            if (auto* arr = std::get_if<JArrayObj>(&it->second)) { c.r[0] = arr->guestPtr; return; }
        }
        c.r[0] = 0;
    });
    registerJniTrap(223, "ReleasePrimitiveArrayCritical", [](ArmCpu& c) { c.r[0] = 0; });
}

std::vector<uint8_t> JniHle::serializeAudioState() const {
    std::vector<uint8_t> out;
    auto pushPod = [&](const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    };
    int32_t cnt = static_cast<int32_t>(soundIds_.size());
    pushPod(&nextSoundId_, sizeof(int32_t));
    pushPod(&curBgmId_, sizeof(int32_t));
    pushPod(&curEftId_, sizeof(int32_t));
    pushPod(&volBgm_, sizeof(int32_t));
    pushPod(&volEft_, sizeof(int32_t));
    pushPod(&cnt, sizeof(int32_t));
    for (const auto& kv : soundIds_) {
        int32_t id = kv.first;
        const SoundSlot& s = kv.second;
        uint32_t nameLen = static_cast<uint32_t>(s.name.size());
        uint8_t isStr = s.isStreaming ? 1u : 0u;
        int32_t st = s.state;
        int32_t vol = s.volume;
        pushPod(&id, sizeof(int32_t));
        pushPod(&nameLen, sizeof(uint32_t));
        if (nameLen > 0) pushPod(s.name.data(), nameLen);
        pushPod(&isStr, 1);
        pushPod(&st, sizeof(int32_t));
        pushPod(&vol, sizeof(int32_t));
    }
    return out;
}

bool JniHle::deserializeAudioState(const uint8_t* data, size_t size) {
    if (!data || size < 6 * sizeof(int32_t)) return false;
    size_t pos = 0;
    auto pullPod = [&](void* dst, size_t n) -> bool {
        if (pos + n > size) return false;
        std::memcpy(dst, data + pos, n);
        pos += n;
        return true;
    };

    int32_t nextId = 1, curBgm = -1, curEft = -1, vBgm = 100, vEft = 100, cnt = 0;
    if (!pullPod(&nextId, sizeof(int32_t)) || !pullPod(&curBgm, sizeof(int32_t)) ||
        !pullPod(&curEft, sizeof(int32_t)) || !pullPod(&vBgm, sizeof(int32_t)) ||
        !pullPod(&vEft, sizeof(int32_t)) || !pullPod(&cnt, sizeof(int32_t)) ||
        cnt < 0 || cnt > 1024) {
        return false;
    }

    std::unordered_map<int, SoundSlot> restored;
    for (int32_t i = 0; i < cnt; ++i) {
        int32_t id = 0, st = -1, vol = 100;
        uint32_t nameLen = 0;
        uint8_t isStr = 0;
        if (!pullPod(&id, sizeof(int32_t)) || !pullPod(&nameLen, sizeof(uint32_t)) ||
            nameLen > 1024 || pos + nameLen > size) {
            return false;
        }
        std::string nm;
        if (nameLen > 0) {
            nm.assign(reinterpret_cast<const char*>(data + pos), nameLen);
            pos += nameLen;
        }
        if (!pullPod(&isStr, 1) || !pullPod(&st, sizeof(int32_t)) || !pullPod(&vol, sizeof(int32_t))) {
            return false;
        }
        restored[id] = SoundSlot{std::move(nm), isStr != 0u, st, vol};
    }

    if (opts.onSoundStopAll) {
        opts.onSoundStopAll(true);
        opts.onSoundStopAll(false);
    }
    if (opts.onSoundDestroy) {
        for (const auto& kv : soundIds_) {
            opts.onSoundDestroy(kv.first);
        }
    }

    nextSoundId_ = std::max(1, nextId);
    curBgmId_ = curBgm;
    curEftId_ = curEft;
    volBgm_ = std::clamp(vBgm, 0, 100);
    volEft_ = std::clamp(vEft, 0, 100);
    soundIds_ = std::move(restored);

    if (opts.onSoundStreamVolume) {
        opts.onSoundStreamVolume(volBgm_, true);
        opts.onSoundStreamVolume(volEft_, false);
    }
    for (const auto& kv : soundIds_) {
        int id = kv.first;
        const SoundSlot& s = kv.second;
        if (opts.onSoundCreate) opts.onSoundCreate(id, s.name, s.isStreaming);
        if (opts.onSoundSetVolume) opts.onSoundSetVolume(id, s.volume);
    }

    auto isAmbienceName = [](const std::string& nm) {
        std::string low = nm;
        for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return low.rfind("ambience_", 0) == 0;
    };

    int chosenBgmId = -1;
    if (curBgmId_ >= 0) {
        auto bit = soundIds_.find(curBgmId_);
        if (bit != soundIds_.end() && bit->second.isStreaming && bit->second.state == 0 &&
            !isAmbienceName(bit->second.name)) {
            chosenBgmId = curBgmId_;
        }
    }
    if (chosenBgmId < 0) {
        for (const auto& kv : soundIds_) {
            if (kv.second.isStreaming && kv.second.state == 0 && !isAmbienceName(kv.second.name)) {
                if (kv.first > chosenBgmId) chosenBgmId = kv.first;
            }
        }
    }

    for (const auto& kv : soundIds_) {
        if (kv.second.isStreaming && kv.second.state == 0 && isAmbienceName(kv.second.name)) {
            if (opts.onSoundPlay) opts.onSoundPlay(kv.first, -1);
        }
    }
    if (chosenBgmId >= 0 && opts.onSoundPlay) {
        opts.onSoundPlay(chosenBgmId, -1);
    }
    return true;
}

std::vector<uint8_t> JniHle::serializeState() const {
    std::vector<uint8_t> out;
    auto pushPod = [&](const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    };
    auto pushStr = [&](const std::string& s) {
        uint32_t n = static_cast<uint32_t>(s.size());
        pushPod(&n, 4);
        if (n > 0) pushPod(s.data(), n);
    };

    pushPod(&nextObjRef_, 4);
    pushPod(&nextMethodId_, 4);
    pushPod(&nextFieldId_, 4);
    pushPod(&userAgreeCbPtr, 4);
    pushPod(&activeUserCbPtr, 4);
    pushPod(&virtualStartMs, sizeof(double));
    pushPod(&lastRet64_, sizeof(uint64_t));

    pushPod(&preInitParamArrRef, 4);
    pushPod(&sysTimeArrRef, 4);
    pushPod(&appUpTimeArrRef, 4);
    pushPod(&pixelArrRef, 4);
    pushPod(&gyroArrRef, 4);
    pushPod(&activityRef, 4);
    pushPod(&rendererClassRef, 4);
    pushPod(&soundMgrRef, 4);
    pushPod(&activeUserRef, 4);
    pushPod(&userAgreeMgrRef, 4);
    pushPod(&mercuryRef, 4);
    pushPod(&offerwallRef, 4);
    pushPod(&inAppRef, 4);

    uint32_t objCnt = static_cast<uint32_t>(objects_.size());
    pushPod(&objCnt, 4);
    for (const auto& kv : objects_) {
        pushPod(&kv.first, 4);
        if (const auto* cls = std::get_if<JClassObj>(&kv.second)) {
            uint8_t tag = 0;
            pushPod(&tag, 1);
            pushStr(cls->name);
        } else if (const auto* str = std::get_if<JStringObj>(&kv.second)) {
            uint8_t tag = 1;
            pushPod(&tag, 1);
            pushStr(str->value);
        } else if (const auto* inst = std::get_if<JInstanceObj>(&kv.second)) {
            uint8_t tag = 2;
            pushPod(&tag, 1);
            pushStr(inst->className);
            uint32_t fCnt = static_cast<uint32_t>(inst->intFields.size());
            pushPod(&fCnt, 4);
            for (const auto& fk : inst->intFields) {
                pushStr(fk.first);
                pushPod(&fk.second, 4);
            }
        } else if (const auto* arr = std::get_if<JArrayObj>(&kv.second)) {
            uint8_t tag = 3;
            uint8_t et = static_cast<uint8_t>(arr->elemType);
            pushPod(&tag, 1);
            pushPod(&et, 1);
            pushPod(&arr->length, 4);
            pushPod(&arr->guestPtr, 4);
            pushPod(&arr->elemSize, 4);
        } else if (const auto* fdObj = std::get_if<JFdObj>(&kv.second)) {
            uint8_t tag = 4;
            int32_t fdVal = fdObj->fd;
            pushPod(&tag, 1);
            pushPod(&fdVal, 4);
        }
    }

    uint32_t globalCnt = static_cast<uint32_t>(globalRefs_.size());
    pushPod(&globalCnt, 4);
    for (uint32_t r : globalRefs_) pushPod(&r, 4);

    uint32_t clsCnt = static_cast<uint32_t>(classCache_.size());
    pushPod(&clsCnt, 4);
    for (const auto& kv : classCache_) {
        pushStr(kv.first);
        pushPod(&kv.second, 4);
    }

    uint32_t methCnt = static_cast<uint32_t>(methods_.size());
    pushPod(&methCnt, 4);
    for (const auto& kv : methods_) {
        const MethodDef& m = kv.second;
        uint8_t isSt = m.isStatic ? 1u : 0u;
        pushPod(&m.id, 4);
        pushStr(m.className);
        pushStr(m.name);
        pushStr(m.sig);
        pushPod(&isSt, 1);
    }

    uint32_t fldCnt = static_cast<uint32_t>(fields_.size());
    pushPod(&fldCnt, 4);
    for (const auto& kv : fields_) {
        const FieldDef& f = kv.second;
        uint8_t isSt = f.isStatic ? 1u : 0u;
        pushPod(&f.id, 4);
        pushStr(f.className);
        pushStr(f.name);
        pushStr(f.sig);
        pushPod(&isSt, 1);
    }
    return out;
}

bool JniHle::deserializeState(const uint8_t* data, size_t size) {
    if (!data || size < 64) return false;
    size_t pos = 0;
    auto pullPod = [&](void* dst, size_t n) -> bool {
        if (pos + n > size) return false;
        std::memcpy(dst, data + pos, n);
        pos += n;
        return true;
    };
    auto pullStr = [&](std::string& s) -> bool {
        uint32_t n = 0;
        if (!pullPod(&n, 4) || n > 65536u || pos + n > size) return false;
        s.assign(reinterpret_cast<const char*>(data + pos), n);
        pos += n;
        return true;
    };

    uint32_t nObjRef = 0, nMethId = 0, nFldId = 0, uAgree = 0, aUser = 0;
    double vStart = 0.0;
    uint64_t lRet = 0;
    uint32_t preInit = 0, sysTime = 0, appUp = 0, pix = 0, gyro = 0;
    uint32_t act = 0, renCls = 0, sndMgr = 0, actUser = 0, uAgreeMgr = 0, merc = 0, offer = 0, inApp = 0;

    if (!pullPod(&nObjRef, 4) || !pullPod(&nMethId, 4) || !pullPod(&nFldId, 4) ||
        !pullPod(&uAgree, 4) || !pullPod(&aUser, 4) ||
        !pullPod(&vStart, sizeof(double)) || !pullPod(&lRet, sizeof(uint64_t)) ||
        !pullPod(&preInit, 4) || !pullPod(&sysTime, 4) || !pullPod(&appUp, 4) ||
        !pullPod(&pix, 4) || !pullPod(&gyro, 4) || !pullPod(&act, 4) ||
        !pullPod(&renCls, 4) || !pullPod(&sndMgr, 4) || !pullPod(&actUser, 4) ||
        !pullPod(&uAgreeMgr, 4) || !pullPod(&merc, 4) || !pullPod(&offer, 4) || !pullPod(&inApp, 4)) {
        return false;
    }

    uint32_t objCnt = 0;
    if (!pullPod(&objCnt, 4) || objCnt > 262144u) return false;
    std::unordered_map<uint32_t, JObject> loadedObjs;
    loadedObjs.reserve(objCnt);
    for (uint32_t i = 0; i < objCnt; ++i) {
        uint32_t ref = 0;
        uint8_t tag = 0;
        if (!pullPod(&ref, 4) || !pullPod(&tag, 1)) return false;
        if (tag == 0) {
            JClassObj o;
            if (!pullStr(o.name)) return false;
            loadedObjs[ref] = std::move(o);
        } else if (tag == 1) {
            JStringObj o;
            if (!pullStr(o.value)) return false;
            loadedObjs[ref] = std::move(o);
        } else if (tag == 2) {
            JInstanceObj o;
            uint32_t fCnt = 0;
            if (!pullStr(o.className) || !pullPod(&fCnt, 4) || fCnt > 4096u) return false;
            for (uint32_t j = 0; j < fCnt; ++j) {
                std::string k;
                uint32_t v = 0;
                if (!pullStr(k) || !pullPod(&v, 4)) return false;
                o.intFields[std::move(k)] = v;
            }
            loadedObjs[ref] = std::move(o);
        } else if (tag == 3) {
            JArrayObj o;
            uint8_t et = 0;
            if (!pullPod(&et, 1) || !pullPod(&o.length, 4) || !pullPod(&o.guestPtr, 4) || !pullPod(&o.elemSize, 4)) {
                return false;
            }
            o.elemType = static_cast<char>(et);
            loadedObjs[ref] = o;
        } else if (tag == 4) {
            JFdObj o;
            int32_t fdVal = -1;
            if (!pullPod(&fdVal, 4)) return false;
            o.fd = fdVal;
            loadedObjs[ref] = o;
        } else {
            return false;
        }
    }

    uint32_t globalCnt = 0;
    if (!pullPod(&globalCnt, 4) || globalCnt > 262144u) return false;
    std::unordered_set<uint32_t> loadedGlobals;
    loadedGlobals.reserve(globalCnt);
    for (uint32_t i = 0; i < globalCnt; ++i) {
        uint32_t r = 0;
        if (!pullPod(&r, 4)) return false;
        loadedGlobals.insert(r);
    }

    uint32_t clsCnt = 0;
    if (!pullPod(&clsCnt, 4) || clsCnt > 65536u) return false;
    std::unordered_map<std::string, uint32_t> loadedClasses;
    loadedClasses.reserve(clsCnt);
    for (uint32_t i = 0; i < clsCnt; ++i) {
        std::string nm;
        uint32_t ref = 0;
        if (!pullStr(nm) || !pullPod(&ref, 4)) return false;
        loadedClasses[std::move(nm)] = ref;
    }

    uint32_t methCnt = 0;
    if (!pullPod(&methCnt, 4) || methCnt > 65536u) return false;
    std::unordered_map<uint32_t, MethodDef> loadedMethods;
    std::unordered_map<std::string, uint32_t> loadedMethodLookup;
    loadedMethods.reserve(methCnt);
    for (uint32_t i = 0; i < methCnt; ++i) {
        MethodDef m;
        uint8_t isSt = 0;
        if (!pullPod(&m.id, 4) || !pullStr(m.className) || !pullStr(m.name) || !pullStr(m.sig) || !pullPod(&isSt, 1)) {
            return false;
        }
        m.isStatic = (isSt != 0u);
        std::string key = m.className + "::" + m.name + m.sig + (m.isStatic ? ":S" : ":I");
        loadedMethodLookup[std::move(key)] = m.id;
        loadedMethods[m.id] = std::move(m);
    }

    uint32_t fldCnt = 0;
    if (!pullPod(&fldCnt, 4) || fldCnt > 65536u) return false;
    std::unordered_map<uint32_t, FieldDef> loadedFields;
    std::unordered_map<std::string, uint32_t> loadedFieldLookup;
    loadedFields.reserve(fldCnt);
    for (uint32_t i = 0; i < fldCnt; ++i) {
        FieldDef f;
        uint8_t isSt = 0;
        if (!pullPod(&f.id, 4) || !pullStr(f.className) || !pullStr(f.name) || !pullStr(f.sig) || !pullPod(&isSt, 1)) {
            return false;
        }
        f.isStatic = (isSt != 0u);
        std::string key = f.className + "::" + f.name + ":" + f.sig + (f.isStatic ? ":S" : ":I");
        loadedFieldLookup[std::move(key)] = f.id;
        loadedFields[f.id] = std::move(f);
    }

    nextObjRef_ = std::max(0x1000u, nObjRef);
    nextMethodId_ = std::max(0x50000u, nMethId);
    nextFieldId_ = std::max(0x70000u, nFldId);
    userAgreeCbPtr = uAgree;
    activeUserCbPtr = aUser;
    virtualStartMs = vStart;
    lastRet64_ = lRet;

    preInitParamArrRef = preInit;
    sysTimeArrRef = sysTime;
    appUpTimeArrRef = appUp;
    pixelArrRef = pix;
    gyroArrRef = gyro;
    activityRef = act;
    rendererClassRef = renCls;
    soundMgrRef = sndMgr;
    activeUserRef = actUser;
    userAgreeMgrRef = uAgreeMgr;
    mercuryRef = merc;
    offerwallRef = offer;
    inAppRef = inApp;

    objects_ = std::move(loadedObjs);
    globalRefs_ = std::move(loadedGlobals);
    localFrames_.clear();
    classCache_ = std::move(loadedClasses);
    methods_ = std::move(loadedMethods);
    methodLookup_ = std::move(loadedMethodLookup);
    fields_ = std::move(loadedFields);
    fieldLookup_ = std::move(loadedFieldLookup);
    return true;
}

} // namespace inotia3
