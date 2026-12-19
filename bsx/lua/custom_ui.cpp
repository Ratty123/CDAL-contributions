// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "host_internal.hpp"
#include "json_module.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace bsx::lua {
namespace {
constexpr std::size_t custom_ui_max_id_bytes = 64;
constexpr std::size_t custom_ui_max_poll_bytes = 512u * 1024u;

Script& self(lua_State* L) {
    void* ud = nullptr;
    lua_getallocf(L, &ud);
    return *static_cast<Script*>(ud);
}

template <std::size_t N>
void copy_err(char (&dst)[N], std::string_view msg) noexcept {
    const auto n = (std::min)(msg.size(), N - 1);
    if (n) std::memcpy(dst, msg.data(), n);
    dst[n] = 0;
}

int push_ok_err(lua_State* L, bool ok, const char* err) {
    lua_pushboolean(L, ok ? 1 : 0);
    if (ok) return 1;
    lua_pushstring(L, (err && err[0]) ? err : "custom_ui error");
    return 2;
}

bool extract_safe_id(lua_State* L, int idx, char (&out)[custom_ui_max_id_bytes + 1], const char* label,
                     char (&err)[256]) noexcept {
    if (lua_type(L, idx) != LUA_TSTRING) {
        std::snprintf(err, sizeof err, "%s must be a string", label);
        return false;
    }
    std::size_t len = 0;
    const char* raw = lua_tolstring(L, idx, &len);
    if (!raw || len == 0 || len > custom_ui_max_id_bytes || std::memchr(raw, 0, len) != nullptr) {
        std::snprintf(err, sizeof err, "invalid %s", label);
        return false;
    }
    const std::string_view sv(raw, len);
    if (!valid_custom_ui_id(sv)) {
        std::snprintf(err, sizeof err, "invalid %s", label);
        return false;
    }
    std::memcpy(out, raw, len);
    out[len] = 0;
    return true;
}

void skip_ws(std::string_view s, std::size_t& i) noexcept {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
}

bool append_utf8(std::string& out, unsigned cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        return false;
    }
    return true;
}

bool parse_hex4(std::string_view s, std::size_t& i, unsigned& out) noexcept {
    if (i + 4 > s.size()) return false;
    unsigned v = 0;
    for (int k = 0; k < 4; ++k) {
        const char ch = s[i++];
        v <<= 4;
        if (ch >= '0' && ch <= '9') v |= static_cast<unsigned>(ch - '0');
        else if (ch >= 'a' && ch <= 'f') v |= static_cast<unsigned>(ch - 'a' + 10);
        else if (ch >= 'A' && ch <= 'F') v |= static_cast<unsigned>(ch - 'A' + 10);
        else return false;
    }
    out = v;
    return true;
}

bool parse_json_string(std::string_view s, std::size_t& i, std::string& out) {
    out.clear();
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    while (i < s.size()) {
        const char c = s[i++];
        if (c == '"') return true;
        if (c == '\\') {
            if (i >= s.size()) return false;
            const char e = s[i++];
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
                unsigned cp = 0;
                if (!parse_hex4(s, i, cp)) return false;
                if (cp >= 0xD800u && cp <= 0xDBFFu && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                    const std::size_t save = i;
                    i += 2;
                    unsigned low = 0;
                    if (parse_hex4(s, i, low) && low >= 0xDC00u && low <= 0xDFFFu) {
                        cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                    } else {
                        i = save;
                    }
                }
                if (!append_utf8(out, cp)) return false;
                break;
            }
            default: return false;
            }
        } else if (static_cast<unsigned char>(c) < 0x20u) {
            return false;
        } else {
            out.push_back(c);
        }
    }
    return false;
}

bool skip_json_value(std::string_view s, std::size_t& i) {
    skip_ws(s, i);
    if (i >= s.size()) return false;
    if (s[i] == '"') {
        std::string tmp;
        return parse_json_string(s, i, tmp);
    }
    if (s[i] == '{' || s[i] == '[') {
        std::vector<char> stack;
        stack.push_back(s[i] == '{' ? '}' : ']');
        ++i;
        while (i < s.size() && !stack.empty()) {
            if (s[i] == '"') {
                std::string tmp;
                if (!parse_json_string(s, i, tmp)) return false;
                continue;
            }
            if (s[i] == '{') {
                if (stack.size() >= 64) return false;
                stack.push_back('}');
            } else if (s[i] == '[') {
                if (stack.size() >= 64) return false;
                stack.push_back(']');
            } else if (s[i] == '}' || s[i] == ']') {
                if (stack.back() != s[i]) return false;
                stack.pop_back();
            }
            ++i;
        }
        return stack.empty();
    }
    const std::size_t start = i;
    while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']' &&
           s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n') {
        ++i;
    }
    return i > start;
}

struct PolledUiEvent {
    std::string owner;
    std::string doc_id;
    std::string surface_id;
    std::string node_id;
    std::string kind;
    std::string payload_json;
};

bool parse_polled_events(std::string_view json, std::vector<PolledUiEvent>& out) {
    out.clear();
    std::size_t i = 0;
    skip_ws(json, i);
    if (i >= json.size() || json[i] != '[') return false;
    ++i;
    skip_ws(json, i);
    if (i < json.size() && json[i] == ']') return true;
    while (i < json.size() && out.size() < BSX_CUSTOM_UI_MAX_EVENTS) {
        skip_ws(json, i);
        if (i >= json.size() || json[i] != '{') return false;
        ++i;
        PolledUiEvent ev;
        ev.payload_json = "{}";
        skip_ws(json, i);
        if (i < json.size() && json[i] == '}') {
            ++i;
        } else {
            while (i < json.size()) {
                skip_ws(json, i);
                std::string key;
                if (!parse_json_string(json, i, key)) return false;
                skip_ws(json, i);
                if (i >= json.size() || json[i] != ':') return false;
                ++i;
                skip_ws(json, i);
                if (key == "owner" || key == "doc" || key == "doc_id" ||
                    key == "surface" || key == "surface_id" ||
                    key == "node" || key == "node_id" ||
                    key == "kind" || key == "event_kind") {
                    std::string val;
                    if (i < json.size() && json.compare(i, 4, "null") == 0) {
                        i += 4;
                    } else if (!parse_json_string(json, i, val)) {
                        return false;
                    }
                    if (key == "owner") ev.owner = std::move(val);
                    else if (key == "doc" || key == "doc_id") ev.doc_id = std::move(val);
                    else if (key == "surface" || key == "surface_id") ev.surface_id = std::move(val);
                    else if (key == "node" || key == "node_id") ev.node_id = std::move(val);
                    else ev.kind = std::move(val);
                } else if (key == "payload") {
                    const std::size_t val_start = i;
                    if (i < json.size() && json[i] == '"') {
                        std::string decoded_str;
                        if (!parse_json_string(json, i, decoded_str)) return false;
                        std::size_t trim = 0;
                        skip_ws(decoded_str, trim);
                        if (trim < decoded_str.size() && (decoded_str[trim] == '{' || decoded_str[trim] == '[')) {
                            ev.payload_json = std::move(decoded_str);
                        } else {
                            ev.payload_json.assign(json.substr(val_start, i - val_start));
                        }
                    } else {
                        if (!skip_json_value(json, i)) return false;
                        ev.payload_json.assign(json.substr(val_start, i - val_start));
                    }
                } else {
                    if (!skip_json_value(json, i)) return false;
                }
                skip_ws(json, i);
                if (i >= json.size()) return false;
                if (json[i] == ',') { ++i; continue; }
                if (json[i] == '}') { ++i; break; }
                return false;
            }
        }
        out.push_back(std::move(ev));
        skip_ws(json, i);
        if (i >= json.size()) return false;
        if (json[i] == ',') { ++i; continue; }
        if (json[i] == ']') return true;
        return false;
    }
    return true;
}

__declspec(noinline) bool check_available_noinline(Script& s) noexcept {
    Watchdog::HostPause pause(s.owner.watchdog);
    return query_custom_ui_service(s.owner) != nullptr;
}

__declspec(noinline) bool mount_json_noinline(Script& s, const char* doc_id,
                                              const char* json_ptr, std::size_t json_len,
                                              char (&err_out)[256]) noexcept {
    try {
        if (s.stopping) { copy_err(err_out, "script is stopping"); return false; }
        if (s.console) { copy_err(err_out, "custom_ui is disabled in console"); return false; }
        if (!json_ptr || json_len == 0 || json_len > BSX_CUSTOM_UI_MAX_JSON_BYTES ||
            std::memchr(json_ptr, 0, json_len) != nullptr) {
            copy_err(err_out, "UI JSON must be 1..262144 non-null bytes");
            return false;
        }
        std::string json_copy(json_ptr, json_len);
        std::string asset_root = s.directory ? s.directory->path().u8string() : std::string();
        char svc_err[256]{};
        int rc = 0;
        {
            Watchdog::HostPause pause(s.owner.watchdog);
            const auto* svc = query_custom_ui_service(s.owner);
            if (!svc) {
                copy_err(err_out, "BSX.CustomUI/1 unavailable");
                return false;
            }
            rc = svc->mount_json(svc->context, s.folder.c_str(), doc_id,
                                 json_copy.c_str(), asset_root.c_str(),
                                 nullptr, nullptr, svc_err, sizeof svc_err);
        }
        if (rc == 0) {
            copy_err(err_out, svc_err[0] ? std::string_view(svc_err) : std::string_view("mount_json failed"));
            return false;
        }
        s.custom_ui_docs.insert(doc_id);
        s.custom_ui_used = true;
        return true;
    } catch (const std::exception& e) {
        copy_err(err_out, e.what());
        return false;
    } catch (...) {
        copy_err(err_out, "mount failed");
        return false;
    }
}

__declspec(noinline) bool mount_table_noinline(lua_State* L, int idx, Script& s, const char* doc_id,
                                               char (&err_out)[256]) noexcept {
    try {
        std::string encoded, enc_err;
        if (!encode_lua_to_json(L, idx, encoded, enc_err, false, 32)) {
            copy_err(err_out, enc_err.empty() ? "failed to serialize UI table to JSON" : enc_err);
            return false;
        }
        return mount_json_noinline(s, doc_id, encoded.data(), encoded.size(), err_out);
    } catch (const std::exception& e) {
        copy_err(err_out, e.what());
        return false;
    } catch (...) {
        copy_err(err_out, "mount table failed");
        return false;
    }
}

__declspec(noinline) bool mount_file_noinline(Script& s, const char* doc_id,
                                              const char* rel_ptr, std::size_t rel_len,
                                              char (&err_out)[256]) noexcept {
    try {
        if (s.stopping) { copy_err(err_out, "script is stopping"); return false; }
        if (s.console) { copy_err(err_out, "custom_ui is disabled in console"); return false; }
        if (!s.directory) { copy_err(err_out, "script directory unavailable"); return false; }
        if (!rel_ptr || rel_len == 0 || rel_len > 240 || std::memchr(rel_ptr, 0, rel_len) != nullptr) {
            copy_err(err_out, "unsafe relative path");
            return false;
        }
        const std::string_view rel(rel_ptr, rel_len);
        if (!safe_relative_path(rel)) {
            copy_err(err_out, "unsafe relative path");
            return false;
        }
        std::string bytes;
        {
            Watchdog::HostPause pause(s.owner.watchdog);
            bytes = s.directory->read(rel, BSX_CUSTOM_UI_MAX_JSON_BYTES, false);
        }
        if (bytes.empty()) {
            copy_err(err_out, "UI file is empty");
            return false;
        }
        return mount_json_noinline(s, doc_id, bytes.data(), bytes.size(), err_out);
    } catch (const std::exception& e) {
        copy_err(err_out, e.what());
        return false;
    } catch (...) {
        copy_err(err_out, "mount_file failed");
        return false;
    }
}

__declspec(noinline) bool unmount_noinline(Script& s, const char* doc_id,
                                           int (&dead_refs)[callback_limit], std::size_t& dead_count) noexcept {
    dead_count = 0;
    try {
        s.custom_ui_docs.erase(doc_id);
        for (auto& h : s.custom_ui_handlers) {
            if (h.active && h.doc_id == doc_id) {
                h.active = false;
                if (h.ref != LUA_NOREF && dead_count < callback_limit) {
                    dead_refs[dead_count++] = h.ref;
                }
                h.ref = LUA_NOREF;
            }
        }
        if (s.custom_ui_emit_depth == 0) {
            s.custom_ui_handlers.erase(
                std::remove_if(s.custom_ui_handlers.begin(), s.custom_ui_handlers.end(),
                               [](const Script::CustomUiHandler& h) { return !h.active; }),
                s.custom_ui_handlers.end());
        }
        Watchdog::HostPause pause(s.owner.watchdog);
        const auto* svc = query_custom_ui_service(s.owner);
        if (!svc) return false;
        return svc->unmount(svc->context, s.folder.c_str(), doc_id) != 0;
    } catch (...) {
        return false;
    }
}

__declspec(noinline) bool set_state_json_noinline(Script& s, const char* doc_id,
                                                  const char* json_ptr, std::size_t json_len,
                                                  char (&err_out)[256]) noexcept {
    try {
        if (s.stopping) { copy_err(err_out, "script is stopping"); return false; }
        if (!json_ptr || json_len == 0 || json_len > BSX_CUSTOM_UI_MAX_JSON_BYTES ||
            std::memchr(json_ptr, 0, json_len) != nullptr) {
            copy_err(err_out, "state JSON must be 1..262144 non-null bytes");
            return false;
        }
        const std::string_view sv(json_ptr, json_len);
        std::size_t pos = 0;
        skip_ws(sv, pos);
        if (pos >= sv.size() || sv[pos] != '{') {
            copy_err(err_out, "state must be a JSON object");
            return false;
        }
        std::string copy(json_ptr, json_len);
        int rc = 0;
        {
            Watchdog::HostPause pause(s.owner.watchdog);
            const auto* svc = query_custom_ui_service(s.owner);
            if (!svc) {
                copy_err(err_out, "BSX.CustomUI/1 unavailable");
                return false;
            }
            rc = svc->set_state_json(svc->context, s.folder.c_str(), doc_id, copy.c_str());
        }
        if (rc == 0) {
            copy_err(err_out, "set_state failed (document not found or invalid JSON)");
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        copy_err(err_out, e.what());
        return false;
    } catch (...) {
        copy_err(err_out, "set_state failed");
        return false;
    }
}

__declspec(noinline) bool set_state_table_noinline(lua_State* L, int idx, Script& s, const char* doc_id,
                                                   char (&err_out)[256]) noexcept {
    try {
        std::string encoded, enc_err;
        if (!encode_lua_to_json(L, idx, encoded, enc_err, false, 16)) {
            copy_err(err_out, enc_err.empty() ? "failed to serialize state table to JSON" : enc_err);
            return false;
        }
        return set_state_json_noinline(s, doc_id, encoded.data(), encoded.size(), err_out);
    } catch (const std::exception& e) {
        copy_err(err_out, e.what());
        return false;
    } catch (...) {
        copy_err(err_out, "set_state table failed");
        return false;
    }
}

__declspec(noinline) bool set_visible_noinline(Script& s, const char* doc_id, const char* surface_id,
                                               bool visible) noexcept {
    try {
        Watchdog::HostPause pause(s.owner.watchdog);
        const auto* svc = query_custom_ui_service(s.owner);
        if (!svc) return false;
        return svc->set_surface_visible(svc->context, s.folder.c_str(), doc_id, surface_id,
                                        visible ? 1u : 0u) != 0;
    } catch (...) {
        return false;
    }
}

__declspec(noinline) int get_visible_noinline(Script& s, const char* doc_id, const char* surface_id) noexcept {
    try {
        Watchdog::HostPause pause(s.owner.watchdog);
        const auto* svc = query_custom_ui_service(s.owner);
        if (!svc) return -1;
        return svc->get_surface_visible(svc->context, s.folder.c_str(), doc_id, surface_id);
    } catch (...) {
        return -1;
    }
}

__declspec(noinline) bool toggle_visible_noinline(Script& s, const char* doc_id, const char* surface_id,
                                                  bool& new_visible_out, char (&err_out)[256]) noexcept {
    new_visible_out = false;
    try {
        Watchdog::HostPause pause(s.owner.watchdog);
        const auto* svc = query_custom_ui_service(s.owner);
        if (!svc) {
            copy_err(err_out, "BSX.CustomUI/1 unavailable");
            return false;
        }
        const int cur = svc->get_surface_visible(svc->context, s.folder.c_str(), doc_id, surface_id);
        if (cur < 0) {
            copy_err(err_out, "surface not found");
            return false;
        }
        const uint8_t next = (cur == 0) ? 1u : 0u;
        if (svc->set_surface_visible(svc->context, s.folder.c_str(), doc_id, surface_id, next) == 0) {
            copy_err(err_out, "surface not found");
            return false;
        }
        new_visible_out = (next != 0);
        return true;
    } catch (...) {
        copy_err(err_out, "toggle failed");
        return false;
    }
}

__declspec(noinline) bool add_handler_noinline(Script& s, const char* doc_id, int ref,
                                               uint64_t& id_out, char (&err_out)[256]) noexcept {
    id_out = 0;
    try {
        if (s.stopping) { copy_err(err_out, "script is stopping"); return false; }
        if (s.console) { copy_err(err_out, "custom_ui is disabled in console"); return false; }
        std::size_t active = 0;
        for (const auto& h : s.custom_ui_handlers) if (h.active) ++active;
        if (active >= callback_limit) {
            copy_err(err_out, "custom_ui handler limit");
            return false;
        }
        id_out = s.next_handle_id++;
        s.custom_ui_handlers.push_back({id_out, std::string(doc_id), ref, true});
        return true;
    } catch (...) {
        copy_err(err_out, "failed to register custom_ui handler");
        return false;
    }
}

int custom_ui_available(lua_State* L) {
    auto& s = self(L);
    lua_pushboolean(L, check_available_noinline(s) ? 1 : 0);
    return 1;
}

int custom_ui_mount(lua_State* L) {
    char doc_id[custom_ui_max_id_bytes + 1]{};
    char err[256]{};
    if (!extract_safe_id(L, 1, doc_id, "doc_id", err)) {
        return push_ok_err(L, false, err);
    }
    auto& s = self(L);
    const int t = lua_type(L, 2);
    bool ok = false;
    if (t == LUA_TSTRING) {
        std::size_t len = 0;
        const char* raw = lua_tolstring(L, 2, &len);
        ok = mount_json_noinline(s, doc_id, raw, len, err);
    } else if (t == LUA_TTABLE) {
        ok = mount_table_noinline(L, 2, s, doc_id, err);
    } else {
        copy_err(err, "mount expects a JSON string or table");
    }
    return push_ok_err(L, ok, err);
}

int custom_ui_mount_file(lua_State* L) {
    char doc_id[custom_ui_max_id_bytes + 1]{};
    char err[256]{};
    if (!extract_safe_id(L, 1, doc_id, "doc_id", err)) {
        return push_ok_err(L, false, err);
    }
    const char* rel_ptr = "ui.json";
    std::size_t rel_len = 7;
    if (!lua_isnoneornil(L, 2)) {
        if (lua_type(L, 2) != LUA_TSTRING) {
            return push_ok_err(L, false, "rel_path must be a string");
        }
        rel_ptr = lua_tolstring(L, 2, &rel_len);
    }
    auto& s = self(L);
    const bool ok = mount_file_noinline(s, doc_id, rel_ptr, rel_len, err);
    return push_ok_err(L, ok, err);
}

int custom_ui_unmount(lua_State* L) {
    char doc_id[custom_ui_max_id_bytes + 1]{};
    char err[256]{};
    if (!extract_safe_id(L, 1, doc_id, "doc_id", err)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    auto& s = self(L);
    int dead_refs[callback_limit]{};
    std::size_t dead_count = 0;
    const bool removed = unmount_noinline(s, doc_id, dead_refs, dead_count);
    for (std::size_t i = 0; i < dead_count; ++i) {
        if (dead_refs[i] != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, dead_refs[i]);
    }
    lua_pushboolean(L, removed ? 1 : 0);
    return 1;
}

int custom_ui_set_state(lua_State* L) {
    char doc_id[custom_ui_max_id_bytes + 1]{};
    char err[256]{};
    if (!extract_safe_id(L, 1, doc_id, "doc_id", err)) {
        return push_ok_err(L, false, err);
    }
    auto& s = self(L);
    const int t = lua_type(L, 2);
    bool ok = false;
    if (t == LUA_TTABLE) {
        ok = set_state_table_noinline(L, 2, s, doc_id, err);
    } else if (t == LUA_TSTRING) {
        std::size_t len = 0;
        const char* raw = lua_tolstring(L, 2, &len);
        ok = set_state_json_noinline(s, doc_id, raw, len, err);
    } else {
        copy_err(err, "set_state expects a table or JSON string");
    }
    return push_ok_err(L, ok, err);
}

int custom_ui_show(lua_State* L) {
    char doc_id[custom_ui_max_id_bytes + 1]{};
    char surface_id[custom_ui_max_id_bytes + 1]{};
    char err[256]{};
    if (!extract_safe_id(L, 1, doc_id, "doc_id", err) ||
        !extract_safe_id(L, 2, surface_id, "surface_id", err)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, set_visible_noinline(self(L), doc_id, surface_id, true) ? 1 : 0);
    return 1;
}

int custom_ui_hide(lua_State* L) {
    char doc_id[custom_ui_max_id_bytes + 1]{};
    char surface_id[custom_ui_max_id_bytes + 1]{};
    char err[256]{};
    if (!extract_safe_id(L, 1, doc_id, "doc_id", err) ||
        !extract_safe_id(L, 2, surface_id, "surface_id", err)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, set_visible_noinline(self(L), doc_id, surface_id, false) ? 1 : 0);
    return 1;
}

int custom_ui_toggle(lua_State* L) {
    char doc_id[custom_ui_max_id_bytes + 1]{};
    char surface_id[custom_ui_max_id_bytes + 1]{};
    char err[256]{};
    if (!extract_safe_id(L, 1, doc_id, "doc_id", err) ||
        !extract_safe_id(L, 2, surface_id, "surface_id", err)) {
        return push_ok_err(L, false, err);
    }
    bool visible = false;
    if (!toggle_visible_noinline(self(L), doc_id, surface_id, visible, err)) {
        return push_ok_err(L, false, err);
    }
    lua_pushboolean(L, visible ? 1 : 0);
    return 1;
}

int custom_ui_is_visible(lua_State* L) {
    char doc_id[custom_ui_max_id_bytes + 1]{};
    char surface_id[custom_ui_max_id_bytes + 1]{};
    char err[256]{};
    if (!extract_safe_id(L, 1, doc_id, "doc_id", err) ||
        !extract_safe_id(L, 2, surface_id, "surface_id", err)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, get_visible_noinline(self(L), doc_id, surface_id) == 1 ? 1 : 0);
    return 1;
}

int custom_ui_on_event(lua_State* L) {
    char doc_id[custom_ui_max_id_bytes + 1]{};
    char err[256]{};
    if (!extract_safe_id(L, 1, doc_id, "doc_id", err)) {
        return luaL_error(L, "%s", err);
    }
    luaL_checktype(L, 2, LUA_TFUNCTION);
    auto& s = self(L);
    lua_pushvalue(L, 2);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    uint64_t id = 0;
    if (!add_handler_noinline(s, doc_id, ref, id, err)) {
        luaL_unref(L, LUA_REGISTRYINDEX, ref);
        return luaL_error(L, "%s", err);
    }
    push_lua_handle(L, s, HandleRef::cb_custom_ui, id);
    return 1;
}

struct CustomUiEventCall {
    int ref = LUA_NOREF;
    const PolledUiEvent* ev = nullptr;
};

int custom_ui_event_body(lua_State* L) {
    const auto* call = static_cast<const CustomUiEventCall*>(lua_touserdata(L, 1));
    lua_settop(L, 0);
    if (!call || call->ref == LUA_NOREF || !call->ev) return 0;
    const auto& ev = *call->ev;
    lua_rawgeti(L, LUA_REGISTRYINDEX, call->ref);
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 1);
        return 0;
    }
    lua_newtable(L);
    const int ev_idx = lua_gettop(L);
    lua_pushlstring(L, ev.doc_id.data(), ev.doc_id.size());
    lua_setfield(L, ev_idx, "doc_id");
    lua_pushlstring(L, ev.surface_id.data(), ev.surface_id.size());
    lua_setfield(L, ev_idx, "surface_id");
    lua_pushlstring(L, ev.node_id.data(), ev.node_id.size());
    lua_setfield(L, ev_idx, "node_id");
    lua_pushlstring(L, ev.kind.data(), ev.kind.size());
    lua_setfield(L, ev_idx, "kind");

    bool set_raw = false;
    if (!ev.payload_json.empty()) {
        std::string dec_err;
        if (decode_json_to_lua(L, ev.payload_json, dec_err, 16)) {
            const int pt = lua_type(L, -1);
            if (pt == LUA_TTABLE) {
                const int p_idx = lua_gettop(L);
                for (const char* field : {"value", "x", "y", "action"}) {
                    lua_getfield(L, p_idx, field);
                    if (!lua_isnil(L, -1)) {
                        lua_setfield(L, ev_idx, field);
                    } else {
                        lua_pop(L, 1);
                    }
                }
                lua_setfield(L, ev_idx, "raw");
                set_raw = true;
            } else if (pt != LUA_TNIL) {
                lua_pushvalue(L, -1);
                lua_setfield(L, ev_idx, "value");
                lua_setfield(L, ev_idx, "raw");
                set_raw = true;
            } else {
                lua_pop(L, 1);
            }
        }
    }
    if (!set_raw) {
        lua_pushlstring(L, ev.payload_json.data(), ev.payload_json.size());
        lua_setfield(L, ev_idx, "raw");
    }
    lua_call(L, 1, 0);
    return 0;
}

void compact_handlers(Script& s) {
    if (s.custom_ui_emit_depth != 0) return;
    s.custom_ui_handlers.erase(
        std::remove_if(s.custom_ui_handlers.begin(), s.custom_ui_handlers.end(),
                       [](const Script::CustomUiHandler& h) { return !h.active; }),
        s.custom_ui_handlers.end());
}
} // namespace

bool valid_custom_ui_id(std::string_view id) noexcept {
    if (id.empty() || id.size() > custom_ui_max_id_bytes) return false;
    if (id.front() == '.' || id.back() == '.') return false;
    if (id.find("..") != std::string_view::npos) return false;
    for (unsigned char c : id) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        if (!ok) return false;
    }
    return true;
}

const bsx_custom_ui_service_v1* query_custom_ui_service(Runtime& r) noexcept {
    if (r.api.api_version < 2 || !r.api.get_service) return nullptr;
    const auto* svc = static_cast<const bsx_custom_ui_service_v1*>(
        r.api.get_service(BSX_CUSTOM_UI_SERVICE_V1));
    if (!svc || svc->struct_size < sizeof(bsx_custom_ui_service_v1) ||
        svc->api_version < BSX_CUSTOM_UI_API_VERSION ||
        !svc->mount_json || !svc->unmount || !svc->unmount_owner ||
        !svc->set_state_json || !svc->set_surface_visible ||
        !svc->get_surface_visible || !svc->poll_events_json) {
        return nullptr;
    }
    return svc;
}

void setup_custom_ui_module(lua_State* L, int bsx_table) {
    lua_newtable(L);
    lua_pushcfunction(L, custom_ui_available); lua_setfield(L, -2, "available");
    lua_pushcfunction(L, custom_ui_mount); lua_setfield(L, -2, "mount");
    lua_pushcfunction(L, custom_ui_mount_file); lua_setfield(L, -2, "mount_file");
    lua_pushcfunction(L, custom_ui_unmount); lua_setfield(L, -2, "unmount");
    lua_pushcfunction(L, custom_ui_set_state); lua_setfield(L, -2, "set_state");
    lua_pushcfunction(L, custom_ui_show); lua_setfield(L, -2, "show");
    lua_pushcfunction(L, custom_ui_hide); lua_setfield(L, -2, "hide");
    lua_pushcfunction(L, custom_ui_toggle); lua_setfield(L, -2, "toggle");
    lua_pushcfunction(L, custom_ui_is_visible); lua_setfield(L, -2, "is_visible");
    lua_pushcfunction(L, custom_ui_on_event); lua_setfield(L, -2, "on_event");
    lua_setfield(L, bsx_table, "custom_ui");
}

void deliver_custom_ui_events(Runtime& r) {
    const auto* svc = query_custom_ui_service(r);
    if (!svc) return;
    for (auto& sp : r.scripts) {
        if (!sp) continue;
        auto& s = *sp;
        if (s.state != "on" || s.stopping || s.paused.load(std::memory_order_relaxed)) continue;
        if (s.custom_ui_docs.empty() && s.custom_ui_handlers.empty()) continue;

        size_t need = svc->poll_events_json(svc->context, s.folder.c_str(), nullptr, 0);
        if (need <= 1 || need > custom_ui_max_poll_bytes) continue;

        std::string buf(need, '\0');
        size_t got = svc->poll_events_json(svc->context, s.folder.c_str(), buf.data(), buf.size());
        if (got > buf.size() && got <= custom_ui_max_poll_bytes) {
            buf.assign(got, '\0');
            got = svc->poll_events_json(svc->context, s.folder.c_str(), buf.data(), buf.size());
        }
        if (got <= 1 || got > buf.size()) continue;
        buf.resize(std::strlen(buf.c_str()));

        std::vector<PolledUiEvent> events;
        if (!parse_polled_events(buf, events) || events.empty()) continue;

        const uint64_t gen = s.generation.load(std::memory_order_acquire);
        ++s.custom_ui_emit_depth;
        for (const auto& ev : events) {
            if (s.state != "on" || s.stopping || s.paused.load(std::memory_order_relaxed) ||
                s.generation.load(std::memory_order_acquire) != gen) {
                break;
            }
            const std::size_t count = s.custom_ui_handlers.size();
            for (std::size_t i = 0; i < count; ++i) {
                if (s.state != "on" || s.stopping || s.paused.load(std::memory_order_relaxed) ||
                    s.generation.load(std::memory_order_acquire) != gen) {
                    break;
                }
                const auto h = s.custom_ui_handlers[i];
                if (!h.active || h.ref == LUA_NOREF || h.doc_id != ev.doc_id) continue;
                CustomUiEventCall call{h.ref, &ev};
                (void)s.run_protected(custom_ui_event_body, &call, nullptr);
            }
        }
        --s.custom_ui_emit_depth;
        compact_handlers(s);
    }
}

void unmount_script_custom_ui_surfaces(Script& s) {
    const bool had_any = s.custom_ui_used || !s.custom_ui_docs.empty();
    s.custom_ui_docs.clear();
    s.custom_ui_used = false;
    if (!had_any || s.folder.empty()) return;
    if (const auto* svc = query_custom_ui_service(s.owner)) {
        (void)svc->unmount_owner(svc->context, s.folder.c_str());
    }
}

void cleanup_custom_ui(Script& s) {
    std::vector<int> dead_refs;
    dead_refs.reserve(s.custom_ui_handlers.size());
    for (auto& h : s.custom_ui_handlers) {
        if (h.ref != LUA_NOREF) dead_refs.push_back(h.ref);
        h.ref = LUA_NOREF;
        h.active = false;
    }
    s.custom_ui_handlers.clear();
    s.custom_ui_emit_depth = 0;
    if (s.L) {
        for (int ref : dead_refs) {
            luaL_unref(s.L, LUA_REGISTRYINDEX, ref);
        }
    }
    unmount_script_custom_ui_surfaces(s);
}

void cleanup_custom_ui_previews(Runtime& r) {
    std::set<std::string> owners;
    {
        std::lock_guard<std::mutex> lock(r.custom_ui_preview_mutex);
        owners.swap(r.custom_ui_preview_owners);
    }
    if (owners.empty()) return;
    if (const auto* svc = query_custom_ui_service(r)) {
        for (const auto& owner : owners) {
            (void)svc->unmount_owner(svc->context, owner.c_str());
        }
    }
}

bool cancel_custom_ui_handle(Script& s, uint64_t id) {
    for (auto& h : s.custom_ui_handlers) {
        if (h.active && h.id == id) {
            h.active = false;
            if (s.L && h.ref != LUA_NOREF) luaL_unref(s.L, LUA_REGISTRYINDEX, h.ref);
            h.ref = LUA_NOREF;
            compact_handlers(s);
            return true;
        }
    }
    return false;
}

bool is_custom_ui_handle_active(const Script& s, uint64_t id) noexcept {
    for (const auto& h : s.custom_ui_handlers) {
        if (h.active && h.id == id) return true;
    }
    return false;
}
} // namespace bsx::lua
