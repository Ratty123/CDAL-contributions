// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "json_module.hpp"
extern "C" {
#include <lauxlib.h>
}
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bsx::lua {
namespace {
constexpr std::size_t json_max_bytes = 256u * 1024u;
constexpr int json_max_depth = 16;

int json_fail(lua_State* L, const char* msg) {
    lua_pushnil(L);
    lua_pushstring(L, msg);
    return 2;
}

void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

struct JsonWriter {
    std::string out;
    bool pretty = false;
    int max_depth = json_max_depth;
    std::vector<const void*> seen;
    std::size_t total_key_bytes = 0;
    std::size_t total_keys = 0;
    std::string err;

    bool push_bytes(std::string_view sv) {
        if (out.size() + sv.size() > json_max_bytes) {
            err = "JSON output exceeds 256 KiB limit";
            return false;
        }
        out.append(sv);
        return true;
    }

    bool push_char(char c) {
        if (out.size() + 1 > json_max_bytes) {
            err = "JSON output exceeds 256 KiB limit";
            return false;
        }
        out.push_back(c);
        return true;
    }

    bool push_indent(int depth) {
        if (!pretty) return true;
        if (!push_char('\n')) return false;
        for (int i = 0; i < depth * 2; ++i) {
            if (!push_char(' ')) return false;
        }
        return true;
    }

    bool write_string(std::string_view s) {
        if (!push_char('"')) return false;
        for (unsigned char c : s) {
            switch (c) {
            case '"':  if (!push_bytes("\\\"")) return false; break;
            case '\\': if (!push_bytes("\\\\")) return false; break;
            case '\b': if (!push_bytes("\\b"))  return false; break;
            case '\f': if (!push_bytes("\\f"))  return false; break;
            case '\n': if (!push_bytes("\\n"))  return false; break;
            case '\r': if (!push_bytes("\\r"))  return false; break;
            case '\t': if (!push_bytes("\\t"))  return false; break;
            default:
                if (c < 0x20u) {
                    char buf[7];
                    std::snprintf(buf, sizeof buf, "\\u%04x", unsigned(c));
                    if (!push_bytes(buf)) return false;
                } else {
                    if (!push_char(static_cast<char>(c))) return false;
                }
                break;
            }
        }
        return push_char('"');
    }

    bool write_value(lua_State* L, int idx, int depth) {
        const int abs_idx = idx < 0 ? (lua_gettop(L) + idx + 1) : idx;
        switch (lua_type(L, abs_idx)) {
        case LUA_TNIL:
            return push_bytes("null");
        case LUA_TBOOLEAN:
            return push_bytes(lua_toboolean(L, abs_idx) ? "true" : "false");
        case LUA_TNUMBER: {
            const double v = lua_tonumber(L, abs_idx);
            if (!std::isfinite(v)) {
                err = "cannot encode non-finite number in JSON";
                return false;
            }
            char buf[64];
            if (v == 0.0) {
                return push_bytes("0");
            }
            if (std::floor(v) == v && std::abs(v) <= 9007199254740992.0) {
                std::snprintf(buf, sizeof buf, "%.0f", v);
            } else {
                std::snprintf(buf, sizeof buf, "%.15g", v);
            }
            return push_bytes(buf);
        }
        case LUA_TSTRING: {
            std::size_t n = 0;
            const char* s = lua_tolstring(L, abs_idx, &n);
            return write_string({s, n});
        }
        case LUA_TTABLE: {
            if (depth >= max_depth) {
                err = "JSON nesting depth exceeded";
                return false;
            }
            const void* ptr = lua_topointer(L, abs_idx);
            if (std::find(seen.begin(), seen.end(), ptr) != seen.end()) {
                err = "cannot encode cyclic table in JSON";
                return false;
            }
            seen.push_back(ptr);
            bool has_int = false, has_str = false;
            std::size_t int_count = 0, max_index = 0;
            std::vector<std::string> str_keys;
            lua_pushnil(L);
            while (lua_next(L, abs_idx) != 0) {
                lua_pop(L, 1); // keep key
                const int kt = lua_type(L, -1);
                if (kt == LUA_TNUMBER) {
                    const double kd = lua_tonumber(L, -1);
                    if (!std::isfinite(kd) || kd != std::floor(kd) || kd < 1.0 || kd > 65536.0) {
                        lua_pop(L, 1);
                        seen.pop_back();
                        err = "unsupported numeric key in JSON table";
                        return false;
                    }
                    has_int = true;
                    const auto idx_k = static_cast<std::size_t>(kd);
                    ++int_count;
                    if (idx_k > max_index) max_index = idx_k;
                } else if (kt == LUA_TSTRING) {
                    has_str = true;
                    std::size_t kn = 0;
                    const char* ks = lua_tolstring(L, -1, &kn);
                    if (++total_keys > 4096) {
                        lua_pop(L, 1);
                        seen.pop_back();
                        err = "JSON table exceeds 4096 string key limit";
                        return false;
                    }
                    if (kn > json_max_bytes || total_key_bytes > json_max_bytes - kn) {
                        lua_pop(L, 1);
                        seen.pop_back();
                        err = "JSON key bytes exceed 256 KiB limit";
                        return false;
                    }
                    total_key_bytes += kn;
                    str_keys.emplace_back(ks, kn);
                } else {
                    lua_pop(L, 1);
                    seen.pop_back();
                    err = "unsupported key type in JSON table";
                    return false;
                }
            }
            if (has_int && has_str) {
                seen.pop_back();
                err = "mixed array and object keys in JSON table";
                return false;
            }
            if (has_int && int_count != max_index) {
                seen.pop_back();
                err = "sparse array in JSON table";
                return false;
            }
            bool ok = true;
            if (has_int) {
                ok = push_char('[');
                for (std::size_t i = 1; ok && i <= max_index; ++i) {
                    if (i > 1) ok = push_char(',');
                    if (ok) ok = push_indent(depth + 1);
                    if (!ok) break;
                    lua_rawgeti(L, abs_idx, static_cast<int>(i));
                    ok = write_value(L, -1, depth + 1);
                    lua_pop(L, 1);
                }
                if (ok && max_index > 0) ok = push_indent(depth);
                if (ok) ok = push_char(']');
            } else {
                std::sort(str_keys.begin(), str_keys.end());
                ok = push_char('{');
                for (std::size_t i = 0; ok && i < str_keys.size(); ++i) {
                    if (i > 0) ok = push_char(',');
                    if (ok) ok = push_indent(depth + 1);
                    if (ok) ok = write_string(str_keys[i]);
                    if (ok) ok = push_bytes(pretty ? ": " : ":");
                    if (!ok) break;
                    lua_pushlstring(L, str_keys[i].data(), str_keys[i].size());
                    lua_rawget(L, abs_idx);
                    ok = write_value(L, -1, depth + 1);
                    lua_pop(L, 1);
                }
                if (ok && !str_keys.empty()) ok = push_indent(depth);
                if (ok) ok = push_char('}');
            }
            seen.pop_back();
            return ok;
        }
        default:
            err = "unsupported value type in JSON";
            return false;
        }
    }
};

struct JsonReader {
    const char* data = nullptr;
    std::size_t size = 0;
    std::size_t pos = 0;
    int max_depth = json_max_depth;
    std::string err;

    void skip_ws() noexcept {
        while (pos < size) {
            const char c = data[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos;
            else break;
        }
    }

    bool parse_hex4(uint32_t& out) noexcept {
        if (pos + 4 > size) return false;
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            const unsigned char c = static_cast<unsigned char>(data[pos + i]);
            v <<= 4;
            if (c >= '0' && c <= '9') v |= (c - '0');
            else if (c >= 'a' && c <= 'f') v |= (c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= (c - 'A' + 10);
            else return false;
        }
        pos += 4;
        out = v;
        return true;
    }

    bool parse_string(std::string& out) {
        if (pos >= size || data[pos] != '"') { err = "expected string"; return false; }
        ++pos;
        out.clear();
        while (pos < size) {
            const unsigned char c = static_cast<unsigned char>(data[pos++]);
            if (c == '"') return true;
            if (c < 0x20u) { err = "unescaped control character in JSON string"; return false; }
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (pos >= size) { err = "unterminated escape sequence"; return false; }
            const char esc = data[pos++];
            switch (esc) {
            case '"':  out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/':  out.push_back('/'); break;
            case 'b':  out.push_back('\b'); break;
            case 'f':  out.push_back('\f'); break;
            case 'n':  out.push_back('\n'); break;
            case 'r':  out.push_back('\r'); break;
            case 't':  out.push_back('\t'); break;
            case 'u': {
                uint32_t cp = 0;
                if (!parse_hex4(cp)) { err = "invalid \\uXXXX escape"; return false; }
                if (cp >= 0xD800u && cp <= 0xDBFFu) {
                    if (pos + 2 > size || data[pos] != '\\' || data[pos + 1] != 'u') {
                        err = "unpaired UTF-16 high surrogate"; return false;
                    }
                    pos += 2;
                    uint32_t low = 0;
                    if (!parse_hex4(low) || low < 0xDC00u || low > 0xDFFFu) {
                        err = "invalid UTF-16 low surrogate"; return false;
                    }
                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                    err = "unexpected UTF-16 low surrogate"; return false;
                }
                append_utf8(out, cp);
                break;
            }
            default:
                err = "invalid escape character";
                return false;
            }
        }
        err = "unterminated JSON string";
        return false;
    }

    bool parse_value(lua_State* L, int depth) {
        if (depth > max_depth) { err = "JSON nesting depth exceeded"; return false; }
        skip_ws();
        if (pos >= size) { err = "unexpected end of JSON"; return false; }
        const char c = data[pos];
        if (c == 'n') {
            if (pos + 4 <= size && std::string_view(data + pos, 4) == "null") {
                pos += 4;
                lua_pushnil(L);
                return true;
            }
            err = "invalid JSON literal";
            return false;
        }
        if (c == 't') {
            if (pos + 4 <= size && std::string_view(data + pos, 4) == "true") {
                pos += 4;
                lua_pushboolean(L, 1);
                return true;
            }
            err = "invalid JSON literal";
            return false;
        }
        if (c == 'f') {
            if (pos + 5 <= size && std::string_view(data + pos, 5) == "false") {
                pos += 5;
                lua_pushboolean(L, 0);
                return true;
            }
            err = "invalid JSON literal";
            return false;
        }
        if (c == '"') {
            std::string s;
            if (!parse_string(s)) return false;
            lua_pushlstring(L, s.data(), s.size());
            return true;
        }
        if (c == '[') {
            ++pos;
            lua_newtable(L);
            skip_ws();
            if (pos < size && data[pos] == ']') { ++pos; return true; }
            int idx = 1;
            while (pos < size) {
                if (!parse_value(L, depth + 1)) { lua_pop(L, 1); return false; }
                lua_rawseti(L, -2, idx++);
                skip_ws();
                if (pos < size && data[pos] == ',') { ++pos; continue; }
                if (pos < size && data[pos] == ']') { ++pos; return true; }
                lua_pop(L, 1);
                err = "expected ',' or ']' in JSON array";
                return false;
            }
            lua_pop(L, 1);
            err = "unterminated JSON array";
            return false;
        }
        if (c == '{') {
            ++pos;
            lua_newtable(L);
            skip_ws();
            if (pos < size && data[pos] == '}') { ++pos; return true; }
            std::string key;
            while (pos < size) {
                skip_ws();
                if (!parse_string(key)) { lua_pop(L, 1); return false; }
                skip_ws();
                if (pos >= size || data[pos] != ':') {
                    lua_pop(L, 1);
                    err = "expected ':' after JSON object key";
                    return false;
                }
                ++pos;
                lua_pushlstring(L, key.data(), key.size());
                if (!parse_value(L, depth + 1)) { lua_pop(L, 2); return false; }
                lua_rawset(L, -3);
                skip_ws();
                if (pos < size && data[pos] == ',') { ++pos; continue; }
                if (pos < size && data[pos] == '}') { ++pos; return true; }
                lua_pop(L, 1);
                err = "expected ',' or '}' in JSON object";
                return false;
            }
            lua_pop(L, 1);
            err = "unterminated JSON object";
            return false;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            const std::size_t start = pos;
            if (data[pos] == '-') ++pos;
            if (pos >= size) { err = "invalid JSON number"; return false; }
            if (data[pos] == '0') {
                ++pos;
                if (pos < size && data[pos] >= '0' && data[pos] <= '9') {
                    err = "leading zero in JSON number"; return false;
                }
            } else if (data[pos] >= '1' && data[pos] <= '9') {
                while (pos < size && data[pos] >= '0' && data[pos] <= '9') ++pos;
            } else {
                err = "invalid JSON number";
                return false;
            }
            if (pos < size && data[pos] == '.') {
                ++pos;
                if (pos >= size || data[pos] < '0' || data[pos] > '9') {
                    err = "invalid decimal in JSON number"; return false;
                }
                while (pos < size && data[pos] >= '0' && data[pos] <= '9') ++pos;
            }
            if (pos < size && (data[pos] == 'e' || data[pos] == 'E')) {
                ++pos;
                if (pos < size && (data[pos] == '+' || data[pos] == '-')) ++pos;
                if (pos >= size || data[pos] < '0' || data[pos] > '9') {
                    err = "invalid exponent in JSON number"; return false;
                }
                while (pos < size && data[pos] >= '0' && data[pos] <= '9') ++pos;
            }
            const std::string num_str(data + start, pos - start);
            char* end_p = nullptr;
            const double val = std::strtod(num_str.c_str(), &end_p);
            if (!end_p || end_p != num_str.c_str() + num_str.size() || !std::isfinite(val)) {
                err = "JSON number out of range";
                return false;
            }
            lua_pushnumber(L, val);
            return true;
        }
        err = "unexpected character in JSON";
        return false;
    }
};

int json_encode(lua_State* L) {
    if (lua_gettop(L) < 1) return json_fail(L, "json.encode requires a value");
    bool pretty = false;
    if (!lua_isnoneornil(L, 2)) {
        luaL_checktype(L, 2, LUA_TTABLE);
        lua_getfield(L, 2, "pretty");
        pretty = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
    }
    JsonWriter writer;
    writer.pretty = pretty;
    if (!writer.write_value(L, 1, 0)) {
        return json_fail(L, writer.err.empty() ? "JSON encode failed" : writer.err.c_str());
    }
    lua_pushlstring(L, writer.out.data(), writer.out.size());
    return 1;
}

int json_decode(lua_State* L) {
    if (lua_type(L, 1) != LUA_TSTRING) return json_fail(L, "json.decode requires a string");
    std::size_t n = 0;
    const char* s = lua_tolstring(L, 1, &n);
    if (n > json_max_bytes) return json_fail(L, "JSON input exceeds 256 KiB limit");
    JsonReader reader{s, n, 0, json_max_depth, {}};
    if (!reader.parse_value(L, 0)) {
        return json_fail(L, reader.err.empty() ? "invalid JSON" : reader.err.c_str());
    }
    reader.skip_ws();
    if (reader.pos != reader.size) {
        lua_pop(L, 1);
        return json_fail(L, "trailing characters after JSON");
    }
    return 1;
}
} // namespace

bool encode_lua_to_json(lua_State* L, int idx, std::string& out, std::string& err,
                        bool pretty, int max_depth) {
    out.clear();
    err.clear();
    JsonWriter writer;
    writer.pretty = pretty;
    writer.max_depth = max_depth > 0 ? max_depth : json_max_depth;
    if (!writer.write_value(L, idx, 0)) {
        err = writer.err.empty() ? "JSON encode failed" : std::move(writer.err);
        return false;
    }
    out = std::move(writer.out);
    return true;
}

bool decode_json_to_lua(lua_State* L, std::string_view json, std::string& err,
                        int max_depth) {
    err.clear();
    if (json.size() > json_max_bytes) {
        err = "JSON input exceeds 256 KiB limit";
        return false;
    }
    JsonReader reader{json.data(), json.size(), 0, max_depth > 0 ? max_depth : json_max_depth, {}};
    if (!reader.parse_value(L, 0)) {
        err = reader.err.empty() ? "invalid JSON" : std::move(reader.err);
        return false;
    }
    reader.skip_ws();
    if (reader.pos != reader.size) {
        lua_pop(L, 1);
        err = "trailing characters after JSON";
        return false;
    }
    return true;
}

void setup_json_module(lua_State* L) {
    // Expects bsx table at top of stack.
    lua_newtable(L);
    lua_pushcfunction(L, json_encode); lua_setfield(L, -2, "encode");
    lua_pushcfunction(L, json_decode); lua_setfield(L, -2, "decode");
    lua_setfield(L, -2, "json");
}
} // namespace bsx::lua
