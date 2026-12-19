// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "overlay.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <type_traits>

namespace bsx::overlay {
namespace {
std::string safe_label(std::string_view src) {
    std::string out;
    out.reserve(src.size());
    for (size_t i = 0; i < src.size(); ++i) {
        if (src[i] == '#' && i + 1 < src.size() && src[i + 1] == '#') {
            out += "# #";
            ++i;
            continue;
        }
        out.push_back(static_cast<unsigned char>(src[i]) < 32 ? ' ' : src[i]);
    }
    return out;
}
std::string safe_multiline(std::string_view src) {
    std::string out;
    out.reserve(src.size());
    for (size_t i = 0; i < src.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(src[i]);
        if (c == '\n') { out.push_back('\n'); continue; }
        if (c == '\r') continue;
        out.push_back(c < 32 ? ' ' : src[i]);
    }
    return out;
}
size_t items_nul_size(const char* p, size_t max_bytes = BSX_LUA_UI_MAX_ITEMS) noexcept {
    if (!p || !p[0]) return 0;
    for (size_t i = 0; i + 1 < max_bytes; ++i) {
        if (p[i] == 0 && p[i + 1] == 0) return i + 2;
    }
    return 0;
}
std::string safe_items_nul(const char* p, size_t max_bytes = BSX_LUA_UI_MAX_ITEMS) {
    std::string out;
    if (!p || !p[0]) return out;
    size_t pos = 0;
    while (pos < max_bytes && p[pos] != 0) {
        const char* next = static_cast<const char*>(std::memchr(p + pos, 0, max_bytes - pos));
        if (!next) break;
        const size_t len = static_cast<size_t>(next - (p + pos));
        out += safe_label({p + pos, len});
        out.push_back('\0');
        pos += len + 1;
    }
    if (!out.empty()) out.push_back('\0');
    return out;
}
template<typename WidgetT>
std::string resolve_overflow_text(App& a, uint64_t panel_id, const WidgetT& w, bool is_native, bool multiline) {
    if constexpr (std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v5> ||
                  std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v6>) {
        if (!is_native && w.list_count > 0) {
            const auto key = std::make_pair(panel_id, w.widget_id);
            auto it = a.widget_overflow_cache.find(key);
            if (it == a.widget_overflow_cache.end() || it->second.version != w.list_version) {
                OverflowTextCache next;
                if (copy_widget_overflow_raw(a.api, panel_id, w.widget_id, next.version, next.raw_nul)) {
                    it = a.widget_overflow_cache.insert_or_assign(key, std::move(next)).first;
                }
            }
            if (it != a.widget_overflow_cache.end() && !it->second.raw_nul.empty()) {
                const auto& raw = it->second.raw_nul;
                const size_t end = raw.find('\0');
                const std::string_view full(raw.data(), end == std::string::npos ? raw.size() : end);
                if (!full.empty()) {
                    return multiline ? safe_multiline(full) : safe_label(full);
                }
            }
        }
    }
    return multiline ? safe_multiline(w.label) : safe_label(w.label);
}
template<typename WidgetT>
std::string resolve_overflow_items_nul(App& a, uint64_t panel_id, const WidgetT& w, bool is_native) {
    if constexpr (std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v5> ||
                  std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v6>) {
        if (!is_native && w.list_count > 0) {
            const auto key = std::make_pair(panel_id, w.widget_id);
            auto it = a.widget_overflow_cache.find(key);
            if (it == a.widget_overflow_cache.end() || it->second.version != w.list_version) {
                OverflowTextCache next;
                if (copy_widget_overflow_raw(a.api, panel_id, w.widget_id, next.version, next.raw_nul)) {
                    it = a.widget_overflow_cache.insert_or_assign(key, std::move(next)).first;
                }
            }
            if (it != a.widget_overflow_cache.end() && !it->second.raw_nul.empty()) {
                auto items = safe_items_nul(it->second.raw_nul.data(), it->second.raw_nul.size());
                if (!items.empty()) return items;
            }
        }
    }
    return safe_items_nul(w.items_nul);
}
std::string truncate_label_utf8(std::string_view src, size_t max_chars) {
    if (max_chars < 4) return {};
    size_t count = 0;
    size_t cut_bytes = 0;
    size_t i = 0;
    while (i < src.size()) {
        const unsigned char b = static_cast<unsigned char>(src[i]);
        const size_t adv = (b < 0x80u) ? 1u : ((b & 0xE0u) == 0xC0u ? 2u : ((b & 0xF0u) == 0xE0u ? 3u : 4u));
        const size_t next = (std::min)(src.size(), i + adv);
        if (count == max_chars - 3) cut_bytes = i;
        ++count;
        i = next;
        if (count > max_chars) {
            return std::string(src.substr(0, cut_bytes)) + "...";
        }
    }
    return std::string(src);
}
bool contains_ci(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty() || hay.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (std::tolower(static_cast<unsigned char>(hay[i + j])) !=
                std::tolower(static_cast<unsigned char>(needle[j]))) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}
void set_clear_anchor(App& a) {
    constexpr size_t anchor_bytes = 512;
    if (a.model.log.size() <= anchor_bytes) a.log_clear_anchor = a.model.log;
    else a.log_clear_anchor = a.model.log.substr(a.model.log.size() - anchor_bytes);
}
std::array<char, BSX_LUA_UI_MAX_TEXT>& sync_input_buffer(
    App& a, uint64_t panel_id, uint64_t widget_id, const char* server_text, bool is_native = false) {
    const uint64_t keyed_panel = is_native ? (panel_id | (1ULL << 63)) : panel_id;
    const auto key = std::make_pair(keyed_panel, widget_id);
    auto& buf = a.widget_inputs[key];
    const std::string srv(server_text ? server_text : "");
    auto it = a.widget_inputs_synced.find(key);
    if (it == a.widget_inputs_synced.end() || it->second != srv) {
        const auto n = (std::min)(srv.size(), buf.size() - 1);
        std::memset(buf.data(), 0, buf.size());
        if (n) std::memcpy(buf.data(), srv.data(), n);
        a.widget_inputs_synced[key] = srv;
    }
    return buf;
}
void handle_overlay_command(App& a, std::string_view cmd) {
    if (cmd == "@tab:0") { a.active_tab = 0; return; }
    if (cmd == "@tab:1") { a.active_tab = 1; return; }
    if (cmd == "@tab:2") { a.active_tab = 2; return; }
    if (cmd == "@tab:3") { a.active_tab = 3; return; }
    if (cmd == "@tab:4") { a.active_tab = 4; return; }
    if (cmd == "@tab:5") { a.active_tab = 5; return; }
    if (cmd == "@tab:6") { a.active_tab = 6; return; }
    if (cmd == "@open_lang") { a.active_tab = 5; return; }
    if (cmd.rfind("@lang:", 0) == 0) {
        const std::string_view code = cmd.substr(6);
        if (code == "auto" || is_valid_locale_code(code)) {
            a.locale.pending_override_code = std::string(code);
        }
        return;
    }
    if (cmd.rfind("@backend:", 0) == 0) {
        const OverlayBackend next = parse_backend(cmd.substr(9));
        a.config.backend = next;
        a.pending_backend_save.store(true, std::memory_order_relaxed);
        const size_t lang = a.locale.display_index;
        const StrId bid = next == OverlayBackend::Detached ? StrId::OverlayBackendDetached
            : (next == OverlayBackend::Dx12 ? StrId::OverlayBackendDx12
               : (next == OverlayBackend::ReShade ? StrId::OverlayBackendReshade
                  : StrId::OverlayBackendAuto));
        a.backend_notice = tr_fmt(lang, StrId::OverlayBackendRestart, {{"backend", tr(lang, bid)}});
        return;
    }
    if (cmd.rfind("@theme:", 0) == 0) {
        a.config.theme = parse_theme(cmd.substr(7));
        a.pending_theme_save.store(true, std::memory_order_relaxed);
        a.style_dirty.store(true, std::memory_order_relaxed);
        return;
    }
    if (cmd.rfind("@ui_scale:", 0) == 0) {
        a.config.ui_scale_pct = parse_ui_scale(cmd.substr(10));
        a.pending_ui_scale_save.store(true, std::memory_order_relaxed);
        a.style_dirty.store(true, std::memory_order_relaxed);
        return;
    }
    if (cmd.rfind("@overlay_alpha:", 0) == 0) {
        int val = a.config.overlay_alpha;
        const auto s = cmd.substr(15);
        if (!s.empty()) {
            const int parsed = std::atoi(std::string(s).c_str());
            if (parsed >= 50 && parsed <= 100) val = parsed;
        }
        a.config.overlay_alpha = std::clamp(val, 50, 100);
        a.pending_overlay_alpha_save.store(true, std::memory_order_relaxed);
        a.style_dirty.store(true, std::memory_order_relaxed);
        return;
    }
    if (cmd == "@dev_tabs_toggle") {
        a.config.show_dev_tabs = !a.config.show_dev_tabs;
        a.pending_show_dev_tabs_save.store(true, std::memory_order_relaxed);
        return;
    }
    if (cmd == "@reset_layout") {
        a.hud_positions.clear();
        a.hud_sizes.clear();
        a.window_geometry = {};
        a.reset_layout_requested = true;
        a.hud_positions_dirty = true;
        a.hud_positions_saved = {};
        a.layout_notice = tr(a.locale.display_index, StrId::OverlayResetLayoutDone);
        return;
    }
    if (cmd == "@mods_filter_clear") {
        a.mods_filter[0] = 0;
        return;
    }
    if (cmd == "@hotkeys_filter_clear") {
        a.hotkeys_filter[0] = 0;
        return;
    }
    if (cmd.rfind("@fav_toggle:", 0) == 0) {
        const std::string owner(cmd.substr(12));
        if (!owner.empty()) {
            if (!a.favorite_mods.erase(owner)) a.favorite_mods.insert(owner);
            a.hud_positions_dirty = true;
        }
        return;
    }
    if (cmd.rfind("@solo_mode:", 0) == 0) {
        const std::string owner(cmd.substr(11));
        if (!owner.empty()) {
            if (a.solo_owners.erase(owner) > 0) {
                a.open_solo_owners.erase(owner);
            } else {
                a.solo_owners.insert(owner);
                a.popout_owners.erase(owner);
                a.open_solo_owners.insert(owner);
            }
            a.sync_surface_flags();
            a.hud_positions_dirty = true;
        }
        return;
    }
    if (cmd.rfind("@solo_open:", 0) == 0) {
        const std::string owner(cmd.substr(11));
        if (!owner.empty()) {
            a.open_solo_owners.insert(owner);
            a.sync_surface_flags();
            a.force_refresh.store(true, std::memory_order_release);
            a.clear_input.store(true, std::memory_order_relaxed);
        }
        return;
    }
    if (cmd.rfind("@solo_close:", 0) == 0) {
        const std::string owner(cmd.substr(12));
        if (!owner.empty()) {
            a.open_solo_owners.erase(owner);
            a.sync_surface_flags();
            a.clear_input.store(true, std::memory_order_relaxed);
        }
        return;
    }
    if (cmd.rfind("@solo_toggle:", 0) == 0) {
        const std::string owner(cmd.substr(13));
        if (!owner.empty()) {
            if (!a.open_solo_owners.erase(owner)) {
                a.open_solo_owners.insert(owner);
                a.force_refresh.store(true, std::memory_order_release);
            }
            a.sync_surface_flags();
            a.clear_input.store(true, std::memory_order_relaxed);
        }
        return;
    }
    if (cmd.rfind("@rebind_mod_hk:", 0) == 0) {
        const std::string owner(cmd.substr(15));
        if (!owner.empty()) {
            if (a.capturing_hotkey && a.capture_mod_hotkey_owner == owner) {
                a.capturing_hotkey = false;
                a.capture_mod_hotkey_owner.clear();
            } else {
                a.capturing_hotkey = true;
                a.capture_is_overlay_toggle = false;
                a.capture_is_native = false;
                a.capture_panel_id = 0;
                a.capture_widget_id = 0;
                a.capture_mod_hotkey_owner = owner;
                a.mod_hotkey_notice.clear();
            }
        }
        return;
    }
    if (cmd.rfind("@clear_mod_hk:", 0) == 0) {
        const std::string owner(cmd.substr(14));
        if (!owner.empty() && a.mod_hotkeys.erase(owner) > 0) {
            a.mod_hotkeys_dirty = true;
            a.hud_positions_dirty = true;
            a.mod_hotkey_notice.clear();
        }
        return;
    }
    if (cmd.rfind("@cui_toggle:", 0) == 0) {
        const std::string_view rest = cmd.substr(12);
        const auto p1 = rest.find('|');
        const auto p2 = p1 == rest.npos ? rest.npos : rest.find('|', p1 + 1);
        if (p1 != rest.npos && p2 != rest.npos) {
            const std::string owner(rest.substr(0, p1));
            const std::string doc_id(rest.substr(p1 + 1, p2 - (p1 + 1)));
            const std::string surf_id(rest.substr(p2 + 1));
            (void)a.custom_ui.toggle_surface_visible(owner.c_str(), doc_id.c_str(), surf_id.c_str());
        }
        return;
    }
    if (cmd.rfind("@popout_toggle:", 0) == 0) {
        const std::string owner(cmd.substr(15));
        if (!owner.empty()) {
            if (!a.popout_owners.erase(owner)) {
                a.popout_owners.insert(owner);
                a.solo_owners.erase(owner);
                a.open_solo_owners.erase(owner);
            }
            a.hud_positions_dirty = true;
            a.sync_surface_flags();
        }
        return;
    }
    if (cmd == "@pin_play") {
        a.keep_visible.store(true, std::memory_order_relaxed);
        a.play_through.store(true, std::memory_order_relaxed);
        a.clear_input = true;
        a.capturing_hotkey = false;
        a.capture_is_overlay_toggle = false;
        a.capture_mod_hotkey_owner.clear();
        a.pending_keep_visible_save.store(true, std::memory_order_relaxed);
        return;
    }
    if (cmd == "@play_now") {
        if (a.open.load(std::memory_order_relaxed)) {
            a.keep_visible.store(true, std::memory_order_relaxed);
            a.play_through.store(true, std::memory_order_relaxed);
            a.clear_input = true;
            a.capturing_hotkey = false;
            a.capture_is_overlay_toggle = false;
            a.capture_mod_hotkey_owner.clear();
            a.pending_keep_visible_save.store(true, std::memory_order_relaxed);
        }
        return;
    }
    if (cmd == "@pin_toggle") {
        const bool next = !a.keep_visible.load(std::memory_order_relaxed);
        a.keep_visible.store(next, std::memory_order_relaxed);
        if (!next) a.play_through.store(false, std::memory_order_relaxed);
        a.pending_keep_visible_save.store(true, std::memory_order_relaxed);
        return;
    }
    if (cmd == "@solo_hide_menu") {
        a.solo_show_main.store(false, std::memory_order_relaxed);
        return;
    }
    if (cmd.rfind("@pinned_alpha:", 0) == 0) {
        int val = a.config.pinned_alpha;
        const auto s = cmd.substr(14);
        if (!s.empty()) {
            const int parsed = std::atoi(std::string(s).c_str());
            if (parsed >= 20 && parsed <= 100) val = parsed;
        }
        a.config.pinned_alpha = std::clamp(val, 20, 100);
        a.pending_pinned_alpha_save.store(true, std::memory_order_relaxed);
        return;
    }
    if (cmd == "@filter:0") { a.log_filter = 0; return; }
    if (cmd == "@filter:1") { a.log_filter = 1; return; }
    if (cmd == "@filter:2") { a.log_filter = 2; return; }
    if (cmd == "@log_clear") { set_clear_anchor(a); return; }
    if (cmd == "@console_clear") { a.console_clear_anchor = a.model.output; return; }
    if (cmd == "@mods_view") { a.mods_stacked_view = !a.mods_stacked_view; return; }
    if (cmd.rfind("@select_mod:", 0) == 0) {
        a.selected_mod_owner = std::string(cmd.substr(12));
        return;
    }
    if (cmd.rfind("@status_tab:", 0) == 0) {
        const auto s = cmd.substr(12);
        if (s == "0") { a.selected_status_subtab = 0; a.selected_tools_subtab = 0; }
        else if (s == "1") { a.selected_status_subtab = 1; a.selected_tools_subtab = 1; }
        else if (s == "2") { a.selected_status_subtab = 2; a.selected_tools_subtab = 2; }
        else if (s == "3") { a.active_tab = 5; }
        return;
    }
    if (cmd.rfind("@tools_tab:", 0) == 0) {
        const auto s = cmd.substr(11);
        if (s == "0") { a.selected_tools_subtab = 0; a.selected_status_subtab = 0; }
        else if (s == "1") { a.selected_tools_subtab = 1; a.selected_status_subtab = 1; }
        else if (s == "2") { a.selected_tools_subtab = 2; a.selected_status_subtab = 2; }
        else if (s == "3") { a.selected_tools_subtab = 3; }
        else if (s == "4") { a.selected_tools_subtab = 4; }
        else if (s == "5") { a.selected_tools_subtab = 5; }
        return;
    }
    if (cmd.rfind("@settings:", 0) == 0) {
        const std::string next_folder(cmd.substr(10));
        if (a.settings_folder == next_folder) {
            a.settings_folder.clear();
            a.settings_rows.clear();
            a.settings_inputs.clear();
            a.settings_notice.clear();
            return;
        }
        a.settings_folder = next_folder;
        a.settings_notice.clear();
        a.settings_refresh_requested = true;
        return;
    }
    if (cmd == "@settings_close") {
        a.settings_folder.clear();
        a.settings_rows.clear();
        a.settings_inputs.clear();
        a.settings_notice.clear();
        return;
    }
    if (cmd == "@settings_save") {
        if (!a.settings_folder.empty() && a.pending_settings.empty()) {
            for (const auto& row : a.settings_rows) {
                const auto it = a.settings_inputs.find(row.section + "\n" + row.key);
                if (it != a.settings_inputs.end() && row.value != it->second.data()) {
                    a.pending_settings.push_back({a.settings_folder, row.section, row.key, it->second.data()});
                }
            }
            if (!a.pending_settings.empty()) {
                a.pending_settings_reload = true;
            } else if (a.pending_commands.size() < 32) {
                a.pending_commands.push_back(":reload " + a.settings_folder);
                a.settings_refresh_requested = true;
            }
        }
        return;
    }
    if (cmd == "@rebind_toggle") {
        if (a.capturing_hotkey && a.capture_is_overlay_toggle) {
            a.capturing_hotkey = false;
            a.capture_is_overlay_toggle = false;
        } else {
            a.capturing_hotkey = true;
            a.capture_is_overlay_toggle = true;
            a.capture_is_native = false;
            a.capture_panel_id = 0;
            a.capture_widget_id = 0;
            a.capture_mod_hotkey_owner.clear();
            a.toggle_key_notice.clear();
        }
        return;
    }
    if (cmd.rfind("@approve:", 0) == 0) {
        const std::string folder(cmd.substr(9));
        if (!folder.empty() && a.pending_approvals.size() < 16) {
            a.pending_approvals.push_back(folder);
        }
        return;
    }
    if (cmd.rfind("@approve_caps:", 0) == 0) {
        const std::string_view rest = cmd.substr(14);
        const auto sep = rest.rfind(':');
        if (sep != rest.npos && sep > 0 && a.pending_cap_approvals.size() < 16) {
            const std::string folder(rest.substr(0, sep));
            uint32_t mask = 0;
            for (char ch : rest.substr(sep + 1)) {
                if (ch >= '0' && ch <= '9') mask = mask * 10u + static_cast<uint32_t>(ch - '0');
            }
            a.pending_cap_approvals.emplace_back(folder, mask);
        }
        return;
    }
    if (cmd == "@hooks_clear") {
        if (a.pending_conflicts.size() < 16) {
            PendingConflictAction act;
            act.clear = true;
            a.pending_conflicts.push_back(std::move(act));
        }
        return;
    }
    if (cmd.rfind("@hook_prio:", 0) == 0 || cmd.rfind("@hook_mute:", 0) == 0) {
        const bool is_prio = cmd.rfind("@hook_prio:", 0) == 0;
        const std::string_view rest = cmd.substr(11);
        const auto p1 = rest.find('|');
        const auto p2 = p1 == rest.npos ? rest.npos : rest.find('|', p1 + 1);
        if (p1 != rest.npos && p2 != rest.npos && a.pending_conflicts.size() < 16) {
            PendingConflictAction act;
            act.channel = std::string(rest.substr(0, p1));
            act.script_id = std::string(rest.substr(p1 + 1, p2 - (p1 + 1)));
            const std::string val_s(rest.substr(p2 + 1));
            try {
                if (is_prio) {
                    act.has_priority = true;
                    act.priority = std::stoi(val_s);
                } else {
                    act.has_muted = true;
                    act.muted = (val_s == "1" || val_s == "true");
                }
                a.pending_conflicts.push_back(std::move(act));
            } catch (...) {}
        }
        return;
    }
    if (cmd.rfind("@lb_cat:", 0) == 0 || cmd.rfind("@lb_sel:", 0) == 0) {
        const bool is_sel = cmd.rfind("@lb_sel:", 0) == 0;
        const std::string_view rest = cmd.substr(8);
        const auto p1 = rest.find(':');
        const auto p2 = p1 == rest.npos ? rest.npos : rest.find(':', p1 + 1);
        if (p1 != rest.npos && p2 != rest.npos) {
            try {
                const uint64_t pid = std::stoull(std::string(rest.substr(0, p1)));
                const uint64_t wid = std::stoull(std::string(rest.substr(p1 + 1, p2 - (p1 + 1))));
                const int idx = std::stoi(std::string(rest.substr(p2 + 1)));
                if (is_sel) {
                    if (idx >= 0) {
                        for (auto& sp : a.model.script_panels) {
                            if (sp.panel_id != pid) continue;
                            const uint32_t wc = (std::min)(sp.widget_count, uint32_t(BSX_LUA_UI_V6_MAX_WIDGETS));
                            for (uint32_t j = 0; j < wc; ++j) {
                                if (sp.widgets[j].widget_id == wid && sp.widgets[j].kind == BSX_LUA_UI_LISTBOX) {
                                    sp.widgets[j].int_value = idx;
                                    break;
                                }
                            }
                        }
                        if (a.pending_ui.size() < 64) {
                            a.pending_ui.push_back({pid, wid, BSX_LUA_UI_LISTBOX, false, 0.0f, idx});
                        }
                    }
                } else if (idx >= 0) {
                    a.listbox_cat_idx[std::make_pair(pid, wid)] = idx;
                }
            } catch (...) {}
        }
        return;
    }
    if (!cmd.empty() && a.pending_commands.size() < 32) {
        a.pending_commands.emplace_back(cmd);
        if (cmd.rfind(":pause ", 0) == 0) {
            const auto folder = cmd.substr(7);
            for (auto& sr : a.model.script_rows) {
                if (sr.folder == folder && sr.is_on) sr.is_paused = true;
            }
        } else if (cmd.rfind(":resume ", 0) == 0) {
            const auto folder = cmd.substr(8);
            for (auto& sr : a.model.script_rows) {
                if (sr.folder == folder && sr.is_on) sr.is_paused = false;
            }
        } else if (cmd == ":pause-all") {
            for (auto& sr : a.model.script_rows) {
                if (sr.is_on) sr.is_paused = true;
            }
        } else if (cmd == ":resume-all") {
            for (auto& sr : a.model.script_rows) {
                if (sr.is_on) sr.is_paused = false;
            }
        }
    }
}
thread_local App* recording = nullptr;
thread_local uint64_t rec_panel_id = 0, rec_widget_id = 0;
thread_local bool rec_is_native = false, rec_is_hotkey = false, rec_bval = false;
thread_local std::string rec_expand_key, rec_button_cmd, rec_setting_key, rec_items_nul;

enum class RetainedKind {
    Unknown = 0,
    Text,
    Separator,
    SameLine,
    Progress,
    Button,
    Checkbox,
    Slider,
    Combo,
    InputText,
    Section,
    EndSection,
    Hotkey,
    ColorPicker,
    TabBar,
    TabItem,
    EndTabItem,
    EndTabBar,
    Tooltip,
    TreeNode,
    EndTreeNode,
    DragFloat,
    Multiline,
    BeginTable,
    TableRow,
    TableCell,
    EndTable,
    ColoredText,
    BeginChild,
    EndChild,
    ListBox,
    SetWidth,
    PushStyleColor,
    PopStyleColor,
    TextWrapped,
    SeparatorText,
    Spacing,
    Indent,
    Unindent,
    BeginDisabled,
    EndDisabled,
    BeginForm,
    FormRow,
    EndForm
};

RetainedKind to_retained_kind(uint32_t raw_kind, bool is_native) noexcept {
    if (is_native) {
        switch (raw_kind) {
        case BSX_OVERLAY_UI_TEXT: return RetainedKind::Text;
        case BSX_OVERLAY_UI_SEPARATOR: return RetainedKind::Separator;
        case BSX_OVERLAY_UI_SAME_LINE: return RetainedKind::SameLine;
        case BSX_OVERLAY_UI_PROGRESS: return RetainedKind::Progress;
        case BSX_OVERLAY_UI_BUTTON: return RetainedKind::Button;
        case BSX_OVERLAY_UI_CHECKBOX: return RetainedKind::Checkbox;
        case BSX_OVERLAY_UI_SLIDER: return RetainedKind::Slider;
        case BSX_OVERLAY_UI_COMBO: return RetainedKind::Combo;
        case BSX_OVERLAY_UI_INPUT_TEXT: return RetainedKind::InputText;
        case BSX_OVERLAY_UI_SECTION: return RetainedKind::Section;
        case BSX_OVERLAY_UI_END_SECTION: return RetainedKind::EndSection;
        default: return RetainedKind::Unknown;
        }
    }
    switch (raw_kind) {
    case BSX_LUA_UI_TEXT: return RetainedKind::Text;
    case BSX_LUA_UI_SEPARATOR: return RetainedKind::Separator;
    case BSX_LUA_UI_SAME_LINE: return RetainedKind::SameLine;
    case BSX_LUA_UI_PROGRESS: return RetainedKind::Progress;
    case BSX_LUA_UI_BUTTON: return RetainedKind::Button;
    case BSX_LUA_UI_CHECKBOX: return RetainedKind::Checkbox;
    case BSX_LUA_UI_SLIDER: return RetainedKind::Slider;
    case BSX_LUA_UI_COMBO: return RetainedKind::Combo;
    case BSX_LUA_UI_INPUT_TEXT: return RetainedKind::InputText;
    case BSX_LUA_UI_SECTION: return RetainedKind::Section;
    case BSX_LUA_UI_END_SECTION: return RetainedKind::EndSection;
    case BSX_LUA_UI_HOTKEY: return RetainedKind::Hotkey;
    case BSX_LUA_UI_COLOR_PICKER: return RetainedKind::ColorPicker;
    case BSX_LUA_UI_TAB_BAR: return RetainedKind::TabBar;
    case BSX_LUA_UI_TAB_ITEM: return RetainedKind::TabItem;
    case BSX_LUA_UI_END_TAB_ITEM: return RetainedKind::EndTabItem;
    case BSX_LUA_UI_END_TAB_BAR: return RetainedKind::EndTabBar;
    case BSX_LUA_UI_TOOLTIP: return RetainedKind::Tooltip;
    case BSX_LUA_UI_TREE_NODE: return RetainedKind::TreeNode;
    case BSX_LUA_UI_END_TREE_NODE: return RetainedKind::EndTreeNode;
    case BSX_LUA_UI_DRAG_FLOAT: return RetainedKind::DragFloat;
    case BSX_LUA_UI_MULTILINE: return RetainedKind::Multiline;
    case BSX_LUA_UI_BEGIN_TABLE: return RetainedKind::BeginTable;
    case BSX_LUA_UI_TABLE_ROW: return RetainedKind::TableRow;
    case BSX_LUA_UI_TABLE_CELL: return RetainedKind::TableCell;
    case BSX_LUA_UI_END_TABLE: return RetainedKind::EndTable;
    case BSX_LUA_UI_COLORED_TEXT: return RetainedKind::ColoredText;
    case BSX_LUA_UI_BEGIN_CHILD: return RetainedKind::BeginChild;
    case BSX_LUA_UI_END_CHILD: return RetainedKind::EndChild;
    case BSX_LUA_UI_LISTBOX: return RetainedKind::ListBox;
    case BSX_LUA_UI_SET_WIDTH: return RetainedKind::SetWidth;
    case BSX_LUA_UI_PUSH_STYLE_COLOR: return RetainedKind::PushStyleColor;
    case BSX_LUA_UI_POP_STYLE_COLOR: return RetainedKind::PopStyleColor;
    case BSX_LUA_UI_TEXT_WRAPPED: return RetainedKind::TextWrapped;
    case BSX_LUA_UI_SEPARATOR_TEXT: return RetainedKind::SeparatorText;
    case BSX_LUA_UI_SPACING: return RetainedKind::Spacing;
    case BSX_LUA_UI_INDENT: return RetainedKind::Indent;
    case BSX_LUA_UI_UNINDENT: return RetainedKind::Unindent;
    case BSX_LUA_UI_BEGIN_DISABLED: return RetainedKind::BeginDisabled;
    case BSX_LUA_UI_END_DISABLED: return RetainedKind::EndDisabled;
    case BSX_LUA_UI_BEGIN_FORM: return RetainedKind::BeginForm;
    case BSX_LUA_UI_FORM_ROW: return RetainedKind::FormRow;
    case BSX_LUA_UI_END_FORM: return RetainedKind::EndForm;
    default: return RetainedKind::Unknown;
    }
}

uint32_t from_retained_kind(RetainedKind kind, bool is_native) noexcept {
    if (is_native) {
        switch (kind) {
        case RetainedKind::Button: return BSX_OVERLAY_UI_BUTTON;
        case RetainedKind::Checkbox: return BSX_OVERLAY_UI_CHECKBOX;
        case RetainedKind::Slider: return BSX_OVERLAY_UI_SLIDER;
        case RetainedKind::Combo: return BSX_OVERLAY_UI_COMBO;
        case RetainedKind::InputText: return BSX_OVERLAY_UI_INPUT_TEXT;
        default: return 0;
        }
    }
    switch (kind) {
    case RetainedKind::Button: return BSX_LUA_UI_BUTTON;
    case RetainedKind::Checkbox: return BSX_LUA_UI_CHECKBOX;
    case RetainedKind::Slider: return BSX_LUA_UI_SLIDER;
    case RetainedKind::Combo: return BSX_LUA_UI_COMBO;
    case RetainedKind::InputText: return BSX_LUA_UI_INPUT_TEXT;
    case RetainedKind::Hotkey: return BSX_LUA_UI_HOTKEY;
    case RetainedKind::ColorPicker: return BSX_LUA_UI_COLOR_PICKER;
    case RetainedKind::DragFloat: return BSX_LUA_UI_DRAG_FLOAT;
    case RetainedKind::Multiline: return BSX_LUA_UI_MULTILINE;
    case RetainedKind::ListBox: return BSX_LUA_UI_LISTBOX;
    default: return 0;
    }
}

void queue_retained_action(App& a, bool is_native, uint64_t panel_id, uint64_t widget_id,
                           RetainedKind kind, bool bool_value, float float_value,
                           int32_t int_value = 0, const char* text_utf8 = nullptr,
                           const float* color_rgba4 = nullptr) {
    const uint32_t raw = from_retained_kind(kind, is_native);
    if (!raw) return;
    if (is_native) {
        a.native_ui.enqueue_action({panel_id, widget_id, raw, bool_value, float_value, int_value,
                                    text_utf8 ? text_utf8 : ""});
        return;
    }
    if (a.pending_ui.size() < 64) {
        PendingUiAction act{panel_id, widget_id, raw, bool_value, float_value, int_value,
                            text_utf8 ? text_utf8 : ""};
        if (color_rgba4) {
            for (int ci = 0; ci < 4; ++ci) act.color[ci] = color_rgba4[ci];
        }
        a.pending_ui.push_back(std::move(act));
    }
}

void start_widget_hotkey_capture(App& a, bool is_native, uint64_t panel_id, uint64_t widget_id) {
    if (a.capturing_hotkey && !a.capture_is_overlay_toggle && a.capture_mod_hotkey_owner.empty() &&
        a.capture_is_native == is_native && a.capture_panel_id == panel_id &&
        a.capture_widget_id == widget_id) {
        a.capturing_hotkey = false;
        return;
    }
    a.capturing_hotkey = true;
    a.capture_is_overlay_toggle = false;
    a.capture_mod_hotkey_owner.clear();
    a.capture_is_native = is_native;
    a.capture_panel_id = panel_id;
    a.capture_widget_id = widget_id;
}

bool canonical_overlay_toggle_name(std::string_view key, std::string& canonical_out) {
    std::string lower;
    lower.reserve(key.size());
    for (unsigned char c : key) lower.push_back(c >= 'A' && c <= 'Z' ? char(c + 32) : char(c));
    if (lower == "insert") { canonical_out = "Insert"; return true; }
    if (lower.size() >= 2 && lower.size() <= 3 && lower[0] == 'f') {
        unsigned n = 0;
        for (size_t i = 1; i < lower.size(); ++i) {
            if (lower[i] < '0' || lower[i] > '9') return false;
            n = n * 10 + unsigned(lower[i] - '0');
        }
        if (n >= 1 && n <= 12) {
            canonical_out = "F" + std::to_string(n);
            return true;
        }
    }
    return false;
}

void poll_active_hotkey_capture(App& a, const WidgetsV1& ui) {
    if (!a.capturing_hotkey || !ui.poll_hotkey_capture) return;
    char buf[64]{};
    bool cancelled = false, cleared = false;
    const bool captured = ui.poll_hotkey_capture(buf, sizeof buf, &cancelled, &cleared);
    if (cancelled) {
        a.capturing_hotkey = false;
        a.capture_is_overlay_toggle = false;
        a.capture_mod_hotkey_owner.clear();
        a.capture_panel_id = 0;
        a.capture_widget_id = 0;
        return;
    }
    if (cleared) {
        if (!a.capture_mod_hotkey_owner.empty()) {
            if (a.mod_hotkeys.erase(a.capture_mod_hotkey_owner) > 0) {
                a.mod_hotkeys_dirty = true;
                a.hud_positions_dirty = true;
            }
            a.mod_hotkey_notice.clear();
        } else if (!a.capture_is_overlay_toggle && a.capture_panel_id && !a.capture_is_native) {
            for (auto& panel : a.model.script_panels) {
                if (panel.panel_id != a.capture_panel_id) continue;
                const uint32_t wc = (std::min)(panel.widget_count, uint32_t(BSX_LUA_UI_V6_MAX_WIDGETS));
                for (uint32_t j = 0; j < wc; ++j) {
                    if (panel.widgets[j].widget_id == a.capture_widget_id &&
                        panel.widgets[j].kind == BSX_LUA_UI_HOTKEY) {
                        panel.widgets[j].text_value[0] = 0;
                        break;
                    }
                }
            }
            queue_retained_action(a, false, a.capture_panel_id, a.capture_widget_id,
                                  RetainedKind::Hotkey, false, 0.0f, 0, "");
        }
        a.capturing_hotkey = false;
        a.capture_is_overlay_toggle = false;
        a.capture_mod_hotkey_owner.clear();
        a.capture_panel_id = 0;
        a.capture_widget_id = 0;
        return;
    }
    if (!captured || !buf[0]) return;
    if (a.capture_is_overlay_toggle) {
        std::string canonical;
        if (canonical_overlay_toggle_name(buf, canonical)) {
            a.pending_toggle_key_name = std::move(canonical);
        } else {
            a.toggle_key_notice = tr(a.locale.display_index, StrId::OverlayToggleInvalid);
        }
        a.capturing_hotkey = false;
        a.capture_is_overlay_toggle = false;
        a.capture_mod_hotkey_owner.clear();
        a.capture_panel_id = 0;
        a.capture_widget_id = 0;
        return;
    }
    if (!a.capture_mod_hotkey_owner.empty()) {
        const std::string canon = canonical_hotkey_chord(buf);
        if (!canon.empty()) {
            a.mod_hotkeys[a.capture_mod_hotkey_owner] = canon;
            a.mod_hotkeys_dirty = true;
            a.hud_positions_dirty = true;
            a.mod_hotkey_notice.clear();
        } else {
            a.mod_hotkey_notice = tr(a.locale.display_index, StrId::HotkeysModInvalid);
        }
        a.capturing_hotkey = false;
        a.capture_mod_hotkey_owner.clear();
        a.capture_panel_id = 0;
        a.capture_widget_id = 0;
        return;
    }
    if (a.capture_panel_id && !a.capture_is_native) {
        for (auto& panel : a.model.script_panels) {
            if (panel.panel_id != a.capture_panel_id) continue;
            const uint32_t wc = (std::min)(panel.widget_count, uint32_t(BSX_LUA_UI_V6_MAX_WIDGETS));
            for (uint32_t j = 0; j < wc; ++j) {
                if (panel.widgets[j].widget_id == a.capture_widget_id &&
                    panel.widgets[j].kind == BSX_LUA_UI_HOTKEY) {
                    std::memset(panel.widgets[j].text_value, 0, sizeof(panel.widgets[j].text_value));
                    const size_t n = (std::min)(std::strlen(buf), sizeof(panel.widgets[j].text_value) - 1);
                    if (n) std::memcpy(panel.widgets[j].text_value, buf, n);
                    break;
                }
            }
        }
        queue_retained_action(a, false, a.capture_panel_id, a.capture_widget_id,
                              RetainedKind::Hotkey, false, 0.0f, 0, buf);
    }
    a.capturing_hotkey = false;
    a.capture_panel_id = 0;
    a.capture_widget_id = 0;
}

inline void show_live_tooltip(const WidgetsV1& ui, std::string_view tip) {
    if (tip.empty()) return;
    if (ui.is_item_hovered && ui.begin_tooltip && ui.end_tooltip && ui.is_item_hovered()) {
        if (ui.begin_tooltip()) {
            ui.text(std::string(tip).c_str());
            ui.end_tooltip();
        }
    }
}

struct UiScope {
    enum Kind { Section, TabBar, TabItem, Tree, Table, Child, Disabled, Form } kind = Section;
    bool begun = false;
    bool need_pop = false;
    int cols = 1;
    bool row_started = false;
    int pushed_colors = 0;
    bool disabled_flag = false;
};

template<typename WidgetT>
void draw_retained_widgets(App& a, const WidgetsV1& ui, uint64_t panel_id,
                           WidgetT* widgets, uint32_t widget_count,
                           uint32_t max_widgets, bool is_native, bool read_only = false) {
    const uint64_t saved_rec_panel = rec_panel_id;
    if (read_only) rec_panel_id = 0;
    std::vector<UiScope> scopes;
    int pushed_colors = 0;
    const auto all_visible = [&]() noexcept {
        for (const auto& sc : scopes) {
            if (sc.kind == UiScope::Disabled) continue;
            if (!sc.begun) return false;
        }
        return true;
    };
    const auto is_disabled = [&]() noexcept {
        for (const auto& sc : scopes) {
            if (sc.kind == UiScope::Disabled && sc.disabled_flag) return true;
        }
        return false;
    };
    const auto pop_one = [&](const UiScope& sc) {
        if (sc.pushed_colors > 0 && ui.pop_style_color) ui.pop_style_color(sc.pushed_colors);
        switch (sc.kind) {
        case UiScope::Section:
            if (ui.section_end) ui.section_end();
            break;
        case UiScope::TabItem:
            if (sc.need_pop && ui.end_tab_item) ui.end_tab_item();
            break;
        case UiScope::TabBar:
            if (sc.need_pop && ui.end_tab_bar) ui.end_tab_bar();
            break;
        case UiScope::Tree:
            if (sc.need_pop && ui.tree_pop) ui.tree_pop();
            break;
        case UiScope::Table:
        case UiScope::Form:
            if (sc.need_pop && ui.end_table) ui.end_table();
            break;
        case UiScope::Child:
            if (sc.need_pop && ui.end_child) ui.end_child();
            break;
        case UiScope::Disabled:
            if (sc.need_pop && ui.end_disabled) ui.end_disabled();
            break;
        }
    };
    const auto close_trailing_items = [&]() {
        for (size_t k = scopes.size(); k > 0; --k) {
            if (scopes[k - 1].kind == UiScope::TabBar) return;
            if (scopes[k - 1].kind == UiScope::TabItem) {
                while (scopes.size() >= k) {
                    pop_one(scopes.back());
                    scopes.pop_back();
                }
                return;
            }
        }
    };
    const auto unwind_kind = [&](UiScope::Kind target_kind) {
        for (size_t k = scopes.size(); k > 0; --k) {
            if (scopes[k - 1].kind == target_kind) {
                while (scopes.size() >= k) {
                    pop_one(scopes.back());
                    scopes.pop_back();
                }
                return;
            }
        }
    };
    const auto current_table = [&]() -> UiScope* {
        for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
            if (it->kind == UiScope::Table) return &(*it);
        }
        return nullptr;
    };
    const auto current_form = [&]() -> UiScope* {
        for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
            if (it->kind == UiScope::Form) return &(*it);
        }
        return nullptr;
    };
    const auto widget_label_hidden = [&](const WidgetT& w) noexcept -> bool {
        if constexpr (std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v6>) {
            return !is_native && (w.flags & BSX_LUA_UI_WIDGET_FLAG_HIDE_LABEL) != 0u;
        } else {
            (void)w;
            return false;
        }
    };
    const auto control_label = [&](const WidgetT& w) -> std::string {
        return widget_label_hidden(w) ? std::string("##w") : safe_label(w.label);
    };
    const uint32_t n = (std::min)(widget_count, max_widgets);
    for (uint32_t i = 0; i < n; ++i) {
        auto& w = widgets[i];
        const auto k = to_retained_kind(w.kind, is_native);
        if (k == RetainedKind::Unknown) continue;
        rec_widget_id = w.widget_id;
        // Container widgets manage ImGui's ID/window/table stacks directly.
        if (k == RetainedKind::TabBar) {
            const bool parent_ok = all_visible();
            const std::string tid = safe_label(w.label) + "##tabbar_" +
                std::to_string(panel_id) + "_" + std::to_string(w.widget_id);
            const bool begun = (parent_ok && ui.begin_tab_bar) ? ui.begin_tab_bar(tid.c_str()) : false;
            scopes.push_back({UiScope::TabBar, parent_ok && begun, begun});
            continue;
        }
        if (k == RetainedKind::TabItem) {
            close_trailing_items();
            const bool in_open_bar = !scopes.empty() && scopes.back().kind == UiScope::TabBar && all_visible();
            const std::string tid = safe_label(w.label) + "##tab_" +
                std::to_string(panel_id) + "_" + std::to_string(w.widget_id);
            const bool begun = (in_open_bar && ui.begin_tab_item)
                ? ui.begin_tab_item(tid.c_str()) : false;
            scopes.push_back({UiScope::TabItem, in_open_bar && begun, begun});
            continue;
        }
        if (k == RetainedKind::EndTabItem) {
            close_trailing_items();
            continue;
        }
        if (k == RetainedKind::EndTabBar) {
            close_trailing_items();
            unwind_kind(UiScope::TabBar);
            continue;
        }
        if (k == RetainedKind::TreeNode) {
            const bool parent_ok = all_visible();
            const std::string tid = safe_label(w.label) + "##tree_" +
                std::to_string(panel_id) + "_" + std::to_string(w.widget_id);
            bool open = false, need_pop = false;
            if (parent_ok) {
                if (ui.tree_node) {
                    open = ui.tree_node(tid.c_str(), w.bool_value != 0);
                    need_pop = open;
                } else {
                    open = ui.collapsing_header ? ui.collapsing_header(safe_label(w.label).c_str(), w.bool_value != 0)
                                                : ui.header(safe_label(w.label).c_str());
                }
            }
            scopes.push_back({UiScope::Tree, parent_ok && open, need_pop});
            continue;
        }
        if (k == RetainedKind::EndTreeNode) {
            unwind_kind(UiScope::Tree);
            continue;
        }
        if (k == RetainedKind::BeginTable) {
            const bool parent_ok = all_visible();
            const int cols = (std::max)(1, (std::min)(8, static_cast<int>(w.int_value)));
            const std::string tid = safe_label(w.label) + "##tbl_" +
                std::to_string(panel_id) + "_" + std::to_string(w.widget_id);
            const bool begun = (parent_ok && ui.begin_table) ? ui.begin_table(tid.c_str(), cols) : false;
            if (begun && ui.table_setup_column && ui.table_headers_row) {
                const auto hdrs = resolve_overflow_items_nul(a, panel_id, w, is_native);
                if (!hdrs.empty()) {
                    size_t pos = 0;
                    int emitted = 0;
                    while (pos < hdrs.size() && hdrs[pos] != 0 && emitted < cols) {
                        const size_t end = hdrs.find('\0', pos);
                        if (end == std::string::npos) break;
                        ui.table_setup_column(hdrs.substr(pos, end - pos).c_str());
                        pos = end + 1;
                        ++emitted;
                    }
                    while (emitted < cols) { ui.table_setup_column(""); ++emitted; }
                    ui.table_headers_row();
                }
            }
            scopes.push_back({UiScope::Table, parent_ok && begun, begun, cols, false});
            continue;
        }
        if (k == RetainedKind::TableRow) {
            if (auto* tbl = current_table(); tbl && tbl->begun && all_visible() && ui.table_next_row) {
                ui.table_next_row();
                tbl->row_started = true;
            }
            continue;
        }
        if (k == RetainedKind::TableCell) {
            if (auto* tbl = current_table(); tbl && tbl->begun && all_visible() && ui.table_next_column) {
                if (!tbl->row_started && ui.table_next_row) {
                    ui.table_next_row();
                    tbl->row_started = true;
                }
                if (ui.table_next_column() && w.label[0]) {
                    ui.text(safe_label(w.label).c_str());
                }
            }
            continue;
        }
        if (k == RetainedKind::EndTable) {
            unwind_kind(UiScope::Table);
            continue;
        }
        if (k == RetainedKind::BeginChild) {
            const bool parent_ok = all_visible();
            const std::string cid = safe_label(w.label) + "##child_" +
                std::to_string(panel_id) + "_" + std::to_string(w.widget_id);
            bool need_pop = false, visible = parent_ok;
            if (parent_ok && ui.begin_child) {
                visible = ui.begin_child(cid.c_str(), 0.0f, w.float_value, w.bool_value != 0);
                need_pop = true;
            }
            scopes.push_back({UiScope::Child, visible, need_pop});
            continue;
        }
        if (k == RetainedKind::EndChild) {
            unwind_kind(UiScope::Child);
            continue;
        }
        if (k == RetainedKind::BeginDisabled) {
            const bool parent_ok = all_visible();
            const bool dis = (w.bool_value != 0);
            bool need_pop = false;
            if (parent_ok && ui.begin_disabled && ui.end_disabled) {
                ui.begin_disabled(dis);
                need_pop = true;
            }
            UiScope sc{UiScope::Disabled, true, need_pop};
            sc.disabled_flag = dis;
            scopes.push_back(sc);
            continue;
        }
        if (k == RetainedKind::EndDisabled) {
            unwind_kind(UiScope::Disabled);
            continue;
        }
        if (k == RetainedKind::BeginForm) {
            const bool parent_ok = all_visible();
            const std::string fid = "##form_" + std::to_string(panel_id) + "_" + std::to_string(w.widget_id);
            bool begun = false;
            if (parent_ok) {
                if (ui.begin_form) {
                    begun = ui.begin_form(fid.c_str(), w.float_value);
                } else if (ui.begin_table) {
                    begun = ui.begin_table(fid.c_str(), 2);
                }
            }
            scopes.push_back({UiScope::Form, parent_ok && begun, begun, 2, false});
            continue;
        }
        if (k == RetainedKind::FormRow) {
            if (auto* frm = current_form(); frm && frm->begun && all_visible() && ui.table_next_column) {
                if (ui.table_next_row) ui.table_next_row();
                frm->row_started = true;
                if (ui.table_next_column() && w.label[0]) {
                    ui.text(safe_label(w.label).c_str());
                }
                if (ui.table_next_column() && ui.set_next_item_width) {
                    ui.set_next_item_width(-1.0f);
                }
            }
            continue;
        }
        if (k == RetainedKind::EndForm) {
            unwind_kind(UiScope::Form);
            continue;
        }
        if (k == RetainedKind::SetWidth) {
            if (all_visible() && ui.set_next_item_width) ui.set_next_item_width(w.float_value);
            continue;
        }
        if (k == RetainedKind::PushStyleColor) {
            if (all_visible() && ui.push_style_color && ui.pop_style_color) {
                if constexpr (std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v3> ||
                              std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v5> ||
                              std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v6>) {
                    ui.push_style_color(w.int_value, w.color);
                    auto& slot = scopes.empty() ? pushed_colors : scopes.back().pushed_colors;
                    ++slot;
                }
            }
            continue;
        }
        if (k == RetainedKind::PopStyleColor) {
            if (all_visible()) {
                auto& slot = scopes.empty() ? pushed_colors : scopes.back().pushed_colors;
                const int cnt = (std::min)(slot, (std::max)(1, w.int_value));
                if (cnt > 0 && ui.pop_style_color) {
                    ui.pop_style_color(cnt);
                    slot -= cnt;
                }
            }
            continue;
        }
        ui.push_id(static_cast<int>(w.widget_id & 0x7FFFFFFFull));
        const bool eff_ro = read_only || is_disabled();
        switch (k) {
        case RetainedKind::Section: {
            if (!scopes.empty() && scopes.back().kind == UiScope::Section) {
                pop_one(scopes.back());
                scopes.pop_back();
            }
            const bool parent_ok = all_visible();
            const std::string sid = safe_label(w.label) + (is_native ? "##nsec_" : "##sec_") +
                std::to_string(panel_id) + "_" + std::to_string(w.widget_id);
            const bool open = parent_ok
                ? (ui.collapsing_header ? ui.collapsing_header(sid.c_str(), w.bool_value != 0)
                                        : ui.header(sid.c_str()))
                : false;
            scopes.push_back({UiScope::Section, parent_ok && open, false});
            break;
        }
        case RetainedKind::EndSection:
            unwind_kind(UiScope::Section);
            break;
        case RetainedKind::Text: {
            if (!all_visible()) break;
            bool used_overflow = false;
            if constexpr (std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v5> ||
                          std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v6>) {
                if (!is_native && w.list_count > 0) {
                    const auto full = resolve_overflow_text(a, panel_id, w, is_native, true);
                    ui.text(full.c_str());
                    used_overflow = true;
                }
            }
            if (!used_overflow) ui.text(w.label);
            break;
        }
        case RetainedKind::TextWrapped: {
            if (!all_visible()) break;
            const auto full = resolve_overflow_text(a, panel_id, w, is_native, true);
            const bool has_col = (w.bool_value != 0) && ui.push_style_color && ui.pop_style_color;
            if constexpr (std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v6>) {
                if (has_col) ui.push_style_color(BSX_LUA_UI_COLOR_TEXT, w.color);
            }
            if (ui.text_wrapped) ui.text_wrapped(full.c_str());
            else ui.text(full.c_str());
            if constexpr (std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v6>) {
                if (has_col) ui.pop_style_color(1);
            }
            break;
        }
        case RetainedKind::SeparatorText:
            if (!all_visible()) break;
            if (ui.separator_text) ui.separator_text(safe_label(w.label).c_str());
            else { ui.separator(); if (w.label[0]) ui.text(safe_label(w.label).c_str()); }
            break;
        case RetainedKind::Spacing:
            if (!all_visible()) break;
            if (ui.spacing) ui.spacing();
            break;
        case RetainedKind::Indent:
            if (!all_visible()) break;
            if (ui.indent) ui.indent(w.float_value);
            break;
        case RetainedKind::Unindent:
            if (!all_visible()) break;
            if (ui.unindent) ui.unindent(w.float_value);
            break;
        case RetainedKind::ColoredText: {
            if (!all_visible()) break;
            const auto txt = resolve_overflow_text(a, panel_id, w, is_native, false);
            if constexpr (std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v3> ||
                          std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v5> ||
                          std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v6>) {
                if (ui.colored_text) ui.colored_text(txt.c_str(), w.color);
                else ui.text(txt.c_str());
            } else {
                ui.text(txt.c_str());
            }
            break;
        }
        case RetainedKind::Tooltip: {
            if (!all_visible()) break;
            const auto tip = resolve_overflow_text(a, panel_id, w, is_native, true);
            if (recording) {
                recording->ui_commands.push_back({UiCommand::tooltip, tip, 0, panel_id, w.widget_id,
                                                  BSX_LUA_UI_TOOLTIP, is_native});
            } else if (ui.is_item_hovered && ui.begin_tooltip && ui.end_tooltip && ui.is_item_hovered()) {
                if (ui.begin_tooltip()) {
                    ui.text(tip.c_str());
                    ui.end_tooltip();
                }
            }
            break;
        }
        case RetainedKind::Separator:
            if (!all_visible()) break;
            ui.separator();
            break;
        case RetainedKind::SameLine:
            if (!all_visible()) break;
            if (ui.same_line) ui.same_line();
            break;
        case RetainedKind::Progress: {
            if (!all_visible()) break;
            const auto ov = safe_label(w.text_value);
            if (ui.progress) ui.progress(w.float_value, ov.c_str());
            else ui.text(ov.empty() ? tr(a.locale.display_index, StrId::WidgetProgress) : ov.c_str());
            break;
        }
        case RetainedKind::Button:
            if (!all_visible()) break;
            if (ui.button(safe_label(w.label).c_str()) && !eff_ro) {
                queue_retained_action(a, is_native, panel_id, w.widget_id, RetainedKind::Button, false, 0.0f);
            }
            break;
        case RetainedKind::Checkbox: {
            if (!all_visible()) break;
            bool v = w.bool_value != 0;
            if (ui.checkbox(safe_label(w.label).c_str(), &v) && !eff_ro) {
                w.bool_value = v ? 1 : 0;
                queue_retained_action(a, is_native, panel_id, w.widget_id, RetainedKind::Checkbox, v, 0.0f);
            }
            break;
        }
        case RetainedKind::Slider: {
            if (!all_visible()) break;
            float v = w.float_value;
            if (widget_label_hidden(w) && current_form() && ui.set_next_item_width) ui.set_next_item_width(-1.0f);
            if (ui.slider(control_label(w).c_str(), &v, w.min_value, w.max_value) && !eff_ro) {
                w.float_value = v;
                queue_retained_action(a, is_native, panel_id, w.widget_id, RetainedKind::Slider, false, v);
            }
            break;
        }
        case RetainedKind::DragFloat: {
            if (!all_visible()) break;
            float v = w.float_value;
            float speed = 0.1f;
            if constexpr (std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v3> ||
                          std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v5> ||
                          std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v6>) {
                if (w.color[0] > 0.0f) speed = w.color[0];
            }
            if (widget_label_hidden(w) && current_form() && ui.set_next_item_width) ui.set_next_item_width(-1.0f);
            const std::string lbl = control_label(w);
            const bool chg = ui.drag_float
                ? ui.drag_float(lbl.c_str(), &v, speed, w.min_value, w.max_value)
                : ui.slider(lbl.c_str(), &v, w.min_value, w.max_value);
            if (chg && !eff_ro) {
                w.float_value = v;
                queue_retained_action(a, is_native, panel_id, w.widget_id, RetainedKind::DragFloat, false, v);
            }
            break;
        }
        case RetainedKind::Combo: {
            if (!all_visible()) break;
            const auto items = resolve_overflow_items_nul(a, panel_id, w, is_native);
            if (!items.empty() && ui.combo) {
                int v = w.int_value;
                if (widget_label_hidden(w) && current_form() && ui.set_next_item_width) ui.set_next_item_width(-1.0f);
                rec_items_nul = items;
                const bool changed = ui.combo(control_label(w).c_str(), &v, items.data());
                rec_items_nul.clear();
                if (changed && !eff_ro) {
                    w.int_value = v;
                    queue_retained_action(a, is_native, panel_id, w.widget_id, RetainedKind::Combo, false, 0.0f, v);
                }
            }
            break;
        }
        case RetainedKind::InputText: {
            if (!all_visible()) break;
            auto& buf = sync_input_buffer(a, panel_id, w.widget_id, w.text_value, is_native);
            const std::string lbl = control_label(w);
            if (widget_label_hidden(w) && current_form() && ui.set_next_item_width) ui.set_next_item_width(-1.0f);
            if (eff_ro) {
                auto ro_buf = buf;
                if (ui.input_text) (void)ui.input_text(lbl.c_str(), ro_buf.data(), ro_buf.size());
                break;
            }
            const bool live = (w.bool_value != 0) && (ui.input_text_live != nullptr);
            const std::string before(buf.data());
            const bool changed = live
                ? ui.input_text_live(lbl.c_str(), buf.data(), buf.size())
                : (ui.input_text && ui.input_text(lbl.c_str(), buf.data(), buf.size()));
            if (changed && (!live || before != buf.data())) {
                std::memset(w.text_value, 0, sizeof(w.text_value));
                const auto copy_len = (std::min)(std::strlen(buf.data()), sizeof(w.text_value) - 1);
                if (copy_len) std::memcpy(w.text_value, buf.data(), copy_len);
                const uint64_t keyed_panel = is_native ? (panel_id | (1ULL << 63)) : panel_id;
                a.widget_inputs_synced[std::make_pair(keyed_panel, w.widget_id)] = w.text_value;
                queue_retained_action(a, is_native, panel_id, w.widget_id, RetainedKind::InputText,
                                      false, 0.0f, 0, w.text_value);
            }
            break;
        }
        case RetainedKind::ListBox: {
            if (!all_visible()) break;
            const auto lb_key = std::make_pair(panel_id, w.widget_id);
            const auto cache_it = a.listbox_cache.find(lb_key);
            static const ListBoxCache empty_cache{};
            const auto& cache = (cache_it != a.listbox_cache.end()) ? cache_it->second : empty_cache;
            auto& flt_buf = a.listbox_filters[lb_key];
            int& cat_idx = a.listbox_cat_idx[lb_key];
            if (cat_idx < 0 || cat_idx > static_cast<int>(cache.categories.size())) cat_idx = 0;

            const size_t lang = a.locale.display_index;
            const std::string base_lbl = safe_label(w.label);
            const bool searchable = (w.bool_value != 0);
            if (searchable) {
                const std::string flt_lbl = std::string(tr(lang, StrId::WidgetSearch)) + "##lbf_" + std::to_string(w.widget_id);
                rec_setting_key = "__lb_flt:" + std::to_string(panel_id) + ":" + std::to_string(w.widget_id);
                if (ui.input_text_live) (void)ui.input_text_live(flt_lbl.c_str(), flt_buf.data(), flt_buf.size());
                else if (ui.input_text) (void)ui.input_text(flt_lbl.c_str(), flt_buf.data(), flt_buf.size());
                rec_setting_key.clear();
            }

            if (cache.categories.size() > 1) {
                const std::string all_cats = tr(lang, StrId::WidgetAllCategories);
                const std::string preview_str = cat_idx == 0 ? all_cats
                    : safe_label(cache.categories[static_cast<size_t>(cat_idx - 1)]);
                const std::string cat_lbl = std::string(tr(lang, StrId::WidgetCategory)) + "##lbc_" + std::to_string(w.widget_id);
                if (ui.begin_combo && ui.selectable && ui.end_combo) {
                    if (ui.begin_combo(cat_lbl.c_str(), preview_str.c_str())) {
                        auto emit_cat = [&](int idx_val, const std::string& name) {
                            ui.push_id(idx_val);
                            const std::string cmd = "@lb_cat:" + std::to_string(panel_id) + ":" +
                                std::to_string(w.widget_id) + ":" + std::to_string(idx_val);
                            rec_button_cmd = cmd;
                            const bool clicked = ui.selectable(name.c_str(), cat_idx == idx_val);
                            rec_button_cmd.clear();
                            if (clicked) cat_idx = idx_val;
                            ui.pop_id();
                        };
                        emit_cat(0, all_cats);
                        for (size_t ci = 0; ci < cache.categories.size(); ++ci) {
                            emit_cat(static_cast<int>(ci + 1), safe_label(cache.categories[ci]));
                        }
                        ui.end_combo();
                    }
                } else {
                    const int next_cat = (cat_idx + 1) % static_cast<int>(cache.categories.size() + 1);
                    const std::string cmd = "@lb_cat:" + std::to_string(panel_id) + ":" +
                        std::to_string(w.widget_id) + ":" + std::to_string(next_cat);
                    const std::string btn = tr_fmt(lang, StrId::WidgetCategoryBtn, {{"cat", preview_str}}) +
                        "##lbc_" + std::to_string(w.widget_id);
                    rec_button_cmd = cmd;
                    const bool clicked = ui.button(btn.c_str());
                    rec_button_cmd.clear();
                    if (clicked) cat_idx = next_cat;
                }
            }

            const std::string_view q(searchable ? flt_buf.data() : "");
            const std::string wanted_cat = (cat_idx > 0 && static_cast<size_t>(cat_idx - 1) < cache.categories.size())
                ? cache.categories[static_cast<size_t>(cat_idx - 1)] : std::string{};
            std::vector<int32_t> matches;
            matches.reserve(cache.items.size());
            for (size_t idx = 0; idx < cache.items.size(); ++idx) {
                const auto& it = cache.items[idx];
                if (!wanted_cat.empty() && it.category != wanted_cat) continue;
                if (!q.empty() && !contains_ci(it.label, q) && !contains_ci(it.category, q)) continue;
                matches.push_back(static_cast<int32_t>(idx));
            }
            const std::string count_lbl = base_lbl + " (" + std::to_string(matches.size()) + "/" +
                std::to_string(cache.items.size()) + ")";
            ui.text(count_lbl.c_str());

            const float child_h = (w.float_value >= 80.0f && w.float_value <= 800.0f) ? w.float_value : 220.0f;
            const bool have_child = (ui.begin_child != nullptr && ui.end_child != nullptr);
            const std::string child_id = "##lb_s_" + std::to_string(panel_id) + "_" + std::to_string(w.widget_id);
            const bool visible = !have_child || ui.begin_child(child_id.c_str(), 0.0f, child_h, true);
            if (visible) {
                if (matches.empty()) {
                    ui.text(tr(lang, StrId::WidgetNoMatchingItems));
                } else {
                    const size_t cap = recording ? size_t(256) : (have_child ? matches.size() : size_t(32));
                    const size_t show_n = (std::min)(matches.size(), cap);
                    for (size_t mi = 0; mi < show_n; ++mi) {
                        const int32_t raw_idx = matches[mi];
                        const auto& it = cache.items[static_cast<size_t>(raw_idx)];
                        ui.push_id(raw_idx);
                        const std::string row_txt = (wanted_cat.empty() && !it.category.empty())
                            ? ("[" + safe_label(it.category) + "] " + safe_label(it.label))
                            : safe_label(it.label);
                        const std::string sel_cmd = read_only ? std::string{} : ("@lb_sel:" + std::to_string(panel_id) + ":" +
                            std::to_string(w.widget_id) + ":" + std::to_string(raw_idx));
                        rec_button_cmd = sel_cmd;
                        const bool clicked = ui.selectable ? ui.selectable(row_txt.c_str(), w.int_value == raw_idx)
                                                           : ui.button(row_txt.c_str());
                        rec_button_cmd.clear();
                        if (!recording && row_txt.size() > 54) show_live_tooltip(ui, row_txt);
                        if (clicked && !read_only) {
                            w.int_value = raw_idx;
                            queue_retained_action(a, is_native, panel_id, w.widget_id, RetainedKind::ListBox,
                                                  false, 0.0f, raw_idx);
                        }
                        ui.pop_id();
                    }
                    if (matches.size() > show_n) {
                        const std::string rem = std::to_string(matches.size() - show_n);
                        const std::string more = tr_fmt(lang, StrId::WidgetMoreItems, {{"count", rem}});
                        ui.text(more.c_str());
                    }
                }
            }
            if (have_child) ui.end_child();
            break;
        }
        case RetainedKind::Multiline: {
            if (!all_visible()) break;
            auto& buf = sync_input_buffer(a, panel_id, w.widget_id, w.text_value, is_native);
            const float h = w.float_value >= 24.0f ? w.float_value : 96.0f;
            if (read_only) {
                auto ro_buf = buf;
                if (ui.multiline) (void)ui.multiline(safe_label(w.label).c_str(), ro_buf.data(), ro_buf.size(), h);
                else if (ui.input_text) (void)ui.input_text(safe_label(w.label).c_str(), ro_buf.data(), ro_buf.size());
                break;
            }
            const bool chg = ui.multiline
                ? ui.multiline(safe_label(w.label).c_str(), buf.data(), buf.size(), h)
                : (ui.input_text && ui.input_text(safe_label(w.label).c_str(), buf.data(), buf.size()));
            if (chg) {
                std::memset(w.text_value, 0, sizeof(w.text_value));
                const auto copy_len = (std::min)(std::strlen(buf.data()), sizeof(w.text_value) - 1);
                if (copy_len) std::memcpy(w.text_value, buf.data(), copy_len);
                const uint64_t keyed_panel = is_native ? (panel_id | (1ULL << 63)) : panel_id;
                a.widget_inputs_synced[std::make_pair(keyed_panel, w.widget_id)] = w.text_value;
                queue_retained_action(a, is_native, panel_id, w.widget_id, RetainedKind::Multiline,
                                      false, 0.0f, 0, w.text_value);
            }
            break;
        }
        case RetainedKind::Hotkey: {
            if (!all_visible()) break;
            const bool active = !read_only && a.capturing_hotkey && !a.capture_is_overlay_toggle &&
                a.capture_mod_hotkey_owner.empty() && a.capture_is_native == is_native &&
                a.capture_panel_id == panel_id && a.capture_widget_id == w.widget_id;
            const std::string cur = safe_label(w.text_value);
            const size_t lang = a.locale.display_index;
            const std::string lbl = safe_label(w.label) + ": [" +
                (active ? std::string(tr(lang, StrId::WidgetHotkeyPress))
                        : (cur.empty() ? std::string(tr(lang, StrId::WidgetHotkeyNone)) : cur)) + "]";
            rec_is_hotkey = !read_only;
            const bool clicked = ui.button(lbl.c_str());
            rec_is_hotkey = false;
            if (clicked && !recording && !read_only) start_widget_hotkey_capture(a, is_native, panel_id, w.widget_id);
            break;
        }
        case RetainedKind::ColorPicker: {
            if (!all_visible()) break;
            if constexpr (std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v3> ||
                          std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v5> ||
                          std::is_same_v<std::decay_t<WidgetT>, bsx_lua_ui_widget_v6>) {
                float col[4]{w.color[0], w.color[1], w.color[2], w.color[3]};
                if (widget_label_hidden(w) && current_form() && ui.set_next_item_width) ui.set_next_item_width(-1.0f);
                if (ui.color_edit4 && ui.color_edit4(control_label(w).c_str(), col) && !eff_ro) {
                    for (int ci = 0; ci < 4; ++ci) w.color[ci] = col[ci];
                    queue_retained_action(a, is_native, panel_id, w.widget_id,
                                          RetainedKind::ColorPicker, false, 0.0f, 0, nullptr, col);
                }
            }
            break;
        }
        case RetainedKind::Unknown:
        default:
            break;
        }
        ui.pop_id();
    }
    while (!scopes.empty()) {
        pop_one(scopes.back());
        scopes.pop_back();
    }
    if (pushed_colors > 0 && ui.pop_style_color) {
        ui.pop_style_color(pushed_colors);
    }
    rec_panel_id = saved_rec_panel;
}

int push_panel_theme(const WidgetsV1& ui, const bsx_lua_ui_panel_v6& p) {
    if (!p.theme_mask || !ui.push_style_color || !ui.pop_style_color) return 0;
    int pushed = 0;
    auto shade = [](const float (&src)[4], float delta, float (&dst)[4]) noexcept {
        for (int i = 0; i < 3; ++i) {
            const float v = src[i] + delta;
            dst[i] = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
        }
        dst[3] = src[3];
    };
    if (p.theme_mask & BSX_LUA_UI_THEME_ACCENT) {
        float btn[4]{}, hov[4]{}, act[4]{}, tab_idle[4]{}, tab_hov[4]{}, tab_sel[4]{};
        // Keep idle buttons dark-tinted so panels don't turn into bright neon walls;
        // hover/active, header selection, checkmarks, slider grabs, and tabs carry the accent.
        for (int i = 0; i < 3; ++i) {
            btn[i] = 0.13f + 0.30f * p.theme_accent[i];
            tab_idle[i] = 0.09f + 0.18f * p.theme_accent[i];
            tab_sel[i] = 0.12f + 0.62f * p.theme_accent[i];
        }
        btn[3] = 0.92f;
        tab_idle[3] = 1.0f;
        tab_sel[3] = 1.0f;
        shade(p.theme_accent, 0.08f, hov);
        shade(p.theme_accent, 0.14f, act);
        shade(p.theme_accent, 0.05f, tab_hov);
        ui.push_style_color(BSX_LUA_UI_COLOR_BUTTON, btn); ++pushed;
        ui.push_style_color(BSX_LUA_UI_COLOR_BUTTON_HOVERED, hov); ++pushed;
        ui.push_style_color(BSX_LUA_UI_COLOR_BUTTON_ACTIVE, act); ++pushed;
        ui.push_style_color(BSX_LUA_UI_COLOR_HEADER_HOVERED, hov); ++pushed;
        ui.push_style_color(BSX_LUA_UI_COLOR_HEADER_ACTIVE, act); ++pushed;
        if (!(p.theme_mask & BSX_LUA_UI_THEME_CHECK_MARK)) {
            ui.push_style_color(BSX_LUA_UI_COLOR_CHECK_MARK, p.theme_accent); ++pushed;
        }
        if (!(p.theme_mask & BSX_LUA_UI_THEME_SLIDER_GRAB)) {
            ui.push_style_color(BSX_LUA_UI_COLOR_SLIDER_GRAB, p.theme_accent); ++pushed;
            ui.push_style_color(BSX_LUA_UI_COLOR_SLIDER_GRAB_ACTIVE, act); ++pushed;
        }
        if (!(p.theme_mask & BSX_LUA_UI_THEME_TAB)) {
            ui.push_style_color(BSX_LUA_UI_COLOR_TAB, tab_idle); ++pushed;
            ui.push_style_color(BSX_LUA_UI_COLOR_TAB_HOVERED, tab_hov); ++pushed;
            ui.push_style_color(BSX_LUA_UI_COLOR_TAB_ACTIVE, tab_sel); ++pushed;
        }
        if (!(p.theme_mask & BSX_LUA_UI_THEME_HEADER)) {
            ui.push_style_color(BSX_LUA_UI_COLOR_HEADER, p.theme_accent); ++pushed;
        }
    }
    if (p.theme_mask & BSX_LUA_UI_THEME_HEADER) {
        ui.push_style_color(BSX_LUA_UI_COLOR_HEADER, p.theme_header); ++pushed;
    }
    if (p.theme_mask & BSX_LUA_UI_THEME_CHILD_BG) {
        ui.push_style_color(BSX_LUA_UI_COLOR_CHILD_BG, p.theme_child_bg); ++pushed;
    }
    if (p.theme_mask & BSX_LUA_UI_THEME_FRAME_BG) {
        ui.push_style_color(BSX_LUA_UI_COLOR_FRAME_BG, p.theme_frame_bg); ++pushed;
    }
    if (p.theme_mask & BSX_LUA_UI_THEME_TEXT) {
        ui.push_style_color(BSX_LUA_UI_COLOR_TEXT, p.theme_text); ++pushed;
    }
    if (p.theme_mask & BSX_LUA_UI_THEME_BORDER) {
        ui.push_style_color(BSX_LUA_UI_COLOR_BORDER, p.theme_border); ++pushed;
    }
    if (p.theme_mask & BSX_LUA_UI_THEME_WINDOW_BG) {
        ui.push_style_color(BSX_LUA_UI_COLOR_WINDOW_BG, p.theme_window_bg); ++pushed;
    }
    if (p.theme_mask & BSX_LUA_UI_THEME_TITLE_BG) {
        ui.push_style_color(BSX_LUA_UI_COLOR_TITLE_BG_ACTIVE, p.theme_title_bg); ++pushed;
    }
    if (p.theme_mask & BSX_LUA_UI_THEME_CHECK_MARK) {
        ui.push_style_color(BSX_LUA_UI_COLOR_CHECK_MARK, p.theme_check_mark); ++pushed;
    }
    if (p.theme_mask & BSX_LUA_UI_THEME_SLIDER_GRAB) {
        float grab_act[4]{};
        shade(p.theme_slider_grab, 0.12f, grab_act);
        ui.push_style_color(BSX_LUA_UI_COLOR_SLIDER_GRAB, p.theme_slider_grab); ++pushed;
        ui.push_style_color(BSX_LUA_UI_COLOR_SLIDER_GRAB_ACTIVE, grab_act); ++pushed;
    }
    if (p.theme_mask & BSX_LUA_UI_THEME_TAB) {
        float tab_hov[4]{}, tab_sel[4]{};
        shade(p.theme_tab, 0.08f, tab_hov);
        shade(p.theme_tab, 0.16f, tab_sel);
        ui.push_style_color(BSX_LUA_UI_COLOR_TAB, p.theme_tab); ++pushed;
        ui.push_style_color(BSX_LUA_UI_COLOR_TAB_HOVERED, tab_hov); ++pushed;
        ui.push_style_color(BSX_LUA_UI_COLOR_TAB_ACTIVE, tab_sel); ++pushed;
    }
    return pushed;
}

int push_paused_style(const WidgetsV1& ui) {
    if (!ui.push_style_color || !ui.pop_style_color) return 0;
    static constexpr float c_txt[4] = {0.58f, 0.58f, 0.62f, 0.85f};
    static constexpr float c_btn[4] = {0.20f, 0.20f, 0.23f, 0.60f};
    static constexpr float c_frm[4] = {0.14f, 0.14f, 0.17f, 0.55f};
    ui.push_style_color(BSX_LUA_UI_COLOR_TEXT, c_txt);
    ui.push_style_color(BSX_LUA_UI_COLOR_BUTTON, c_btn);
    ui.push_style_color(BSX_LUA_UI_COLOR_BUTTON_HOVERED, c_btn);
    ui.push_style_color(BSX_LUA_UI_COLOR_BUTTON_ACTIVE, c_btn);
    ui.push_style_color(BSX_LUA_UI_COLOR_FRAME_BG, c_frm);
    return 5;
}

void draw_themed_lua_widgets(App& a, const WidgetsV1& ui, bsx_lua_ui_panel_v6& panel, bool read_only = false) {
    const int tp = push_panel_theme(ui, panel);
    const int pp = read_only ? push_paused_style(ui) : 0;
    draw_retained_widgets(a, ui, panel.panel_id, panel.widgets, panel.widget_count,
                          uint32_t(BSX_LUA_UI_V6_MAX_WIDGETS), false, read_only);
    if (pp > 0 && ui.pop_style_color) ui.pop_style_color(pp);
    if (tp > 0 && ui.pop_style_color) ui.pop_style_color(tp);
}

template<typename WidgetT>
void draw_retained_panel(App& a, const WidgetsV1& ui, uint64_t panel_id, const char* title,
                         const char* owner, WidgetT* widgets, uint32_t widget_count,
                         uint32_t max_widgets, bool is_native,
                         const bsx_lua_ui_panel_v6* theme_panel = nullptr,
                         bool read_only = false) {
    const int pid_int = is_native
        ? static_cast<int>(0x20000000u + (panel_id & 0x0FFFFFFFull))
        : static_cast<int>(panel_id & 0x7FFFFFFFull);
    const std::string header = safe_label(title) + " [" + safe_label(owner) + "]##hdr_panel";
    rec_panel_id = panel_id;
    rec_widget_id = 0;
    rec_is_native = is_native;
    rec_expand_key = std::string(is_native ? "np:" : "p:") + std::to_string(panel_id);
    ui.push_id(pid_int);
    const bool expanded = ui.header(header.c_str());
    rec_expand_key.clear();
    if (expanded) {
        if (read_only) {
            static constexpr float c_warn_ro[4] = {0.98f, 0.78f, 0.34f, 1.0f};
            const char* paused_msg = tr(a.locale.display_index, StrId::ModsPausedNotice);
            if (ui.colored_text) ui.colored_text(paused_msg, c_warn_ro);
            else ui.text(paused_msg);
        }
        const int tp = theme_panel ? push_panel_theme(ui, *theme_panel) : 0;
        const int pp = read_only ? push_paused_style(ui) : 0;
        draw_retained_widgets(a, ui, panel_id, widgets, widget_count, max_widgets, is_native, read_only);
        if (pp > 0 && ui.pop_style_color) ui.pop_style_color(pp);
        if (tp > 0 && ui.pop_style_color) ui.pop_style_color(tp);
    }
    rec_widget_id = 0;
    rec_panel_id = 0;
    rec_is_native = false;
    ui.pop_id();
}
bool console_history_callback(char* buf, size_t cap, int dir, void* user) {
    return user && step_console_history(*static_cast<App*>(user), dir, buf, cap);
}
}
void push_console_history(App& a, std::string_view cmd) {
    if (cmd.empty()) return;
    if (a.console_history.empty() || a.console_history.back() != cmd) {
        a.console_history.emplace_back(cmd);
        if (a.console_history.size() > 32) a.console_history.erase(a.console_history.begin());
    }
    a.console_history_pos = -1;
    a.console_history_draft.clear();
}
bool step_console_history(App& a, int direction, char* buf, size_t cap) {
    if (!buf || !cap || a.console_history.empty()) return false;
    std::string next;
    if (direction < 0) {
        if (a.console_history_pos < 0) {
            a.console_history_draft.assign(buf);
            a.console_history_pos = static_cast<int>(a.console_history.size()) - 1;
        } else if (a.console_history_pos > 0) {
            --a.console_history_pos;
        }
        next = a.console_history[static_cast<size_t>(a.console_history_pos)];
    } else if (direction > 0) {
        if (a.console_history_pos < 0) return false;
        if (a.console_history_pos + 1 < static_cast<int>(a.console_history.size())) {
            ++a.console_history_pos;
            next = a.console_history[static_cast<size_t>(a.console_history_pos)];
        } else {
            a.console_history_pos = -1;
            next = std::move(a.console_history_draft);
            a.console_history_draft.clear();
        }
    } else {
        return false;
    }
    const size_t n = (std::min)(next.size(), cap - 1);
    if (n) std::memcpy(buf, next.data(), n);
    buf[n] = 0;
    return true;
}
std::string filter_console_text(std::string_view console_text, std::string_view clear_anchor, size_t lang_idx) {
    if (clear_anchor.empty()) return std::string(console_text);
    if (console_text.size() >= clear_anchor.size() &&
        console_text.compare(0, clear_anchor.size(), clear_anchor) == 0) {
        console_text.remove_prefix(clear_anchor.size());
        return console_text.empty() ? std::string(tr(lang_idx, StrId::ConsoleCleared)) : std::string(console_text);
    }
    // Fallback if BSX.Lua rotated the oldest bytes past its 32 KB limit.
    const auto tail = clear_anchor.size() > 256 ? clear_anchor.substr(clear_anchor.size() - 256) : clear_anchor;
    const size_t pos = console_text.rfind(tail);
    if (pos != std::string_view::npos) {
        console_text.remove_prefix(pos + tail.size());
        return console_text.empty() ? std::string(tr(lang_idx, StrId::ConsoleCleared)) : std::string(console_text);
    }
    return std::string(console_text);
}
std::string filter_log_text(std::string_view log_text, int filter, std::string_view clear_anchor, size_t lang_idx) {
    if (!clear_anchor.empty()) {
        const size_t pos = log_text.rfind(clear_anchor);
        if (pos != std::string_view::npos) {
            log_text.remove_prefix(pos + clear_anchor.size());
            while (!log_text.empty() && (log_text.front() == '\r' || log_text.front() == '\n'))
                log_text.remove_prefix(1);
            if (log_text.empty()) return std::string(tr(lang_idx, StrId::LogCleared));
        }
    }
    if (filter == 0) return std::string(log_text);
    std::string out;
    size_t pos = 0;
    while (pos < log_text.size()) {
        size_t end = log_text.find('\n', pos);
        const bool has_nl = end != std::string_view::npos;
        if (!has_nl) end = log_text.size();
        const auto line = log_text.substr(pos, end - pos);
        pos = end + (has_nl ? 1 : 0);
        const bool keep = filter == 1
            ? (contains_ci(line, "warn") || contains_ci(line, "error") ||
               contains_ci(line, "off:") || contains_ci(line, "failed"))
            : (line.find("BSX.Lua") != std::string_view::npos ||
               line.find("[Lua") != std::string_view::npos ||
               line.find("[<console>]") != std::string_view::npos);
        if (keep) {
            out.append(line);
            if (has_nl) out.push_back('\n');
        }
    }
    return out.empty() ? std::string(tr(lang_idx, StrId::LogNoMatches)) : out;
}
void contents(App& a, const WidgetsV1& ui) {
    poll_active_hotkey_capture(a, ui);
    auto cmd_button = [&](const char* label, const char* cmd) -> bool {
        rec_button_cmd = cmd ? cmd : "";
        const bool pressed = ui.button(label);
        rec_button_cmd.clear();
        if (pressed && cmd && cmd[0]) handle_overlay_command(a, cmd);
        return pressed;
    };
    const bool structured = (ui.begin_child != nullptr && ui.end_child != nullptr && ui.selectable != nullptr);
    struct UiThemeColors {
        float muted[4], ok[4], warn[4], err[4], native_c[4], accent[4], tab_active[4];
    };
    const UiThemeColors tc = [&]() -> UiThemeColors {
        switch (a.config.theme) {
        case OverlayTheme::SlateNeutral:
            return {
                {0.60f, 0.64f, 0.71f, 1.0f}, {0.36f, 0.86f, 0.54f, 1.0f},
                {0.96f, 0.73f, 0.28f, 1.0f}, {0.95f, 0.38f, 0.42f, 1.0f},
                {0.54f, 0.82f, 0.98f, 1.0f}, {0.46f, 0.76f, 0.98f, 1.0f},
                {0.21f, 0.39f, 0.58f, 1.0f}
            };
        case OverlayTheme::HighContrast:
            return {
                {0.80f, 0.82f, 0.86f, 1.0f}, {0.45f, 1.00f, 0.58f, 1.0f},
                {1.00f, 0.82f, 0.25f, 1.0f}, {1.00f, 0.44f, 0.44f, 1.0f},
                {0.52f, 0.88f, 1.00f, 1.0f}, {1.00f, 0.86f, 0.24f, 1.0f},
                {0.62f, 0.47f, 0.04f, 1.0f}
            };
        case OverlayTheme::ObsidianGold:
            return {
                {0.61f, 0.59f, 0.55f, 1.0f}, {0.42f, 0.85f, 0.54f, 1.0f},
                {0.96f, 0.75f, 0.28f, 1.0f}, {0.94f, 0.41f, 0.39f, 1.0f},
                {0.56f, 0.80f, 0.96f, 1.0f}, {0.93f, 0.735f, 0.295f, 1.0f},
                {0.36f, 0.285f, 0.13f, 1.0f}
            };
        case OverlayTheme::CrimsonDark:
        default:
            return {
                {0.627f, 0.655f, 0.698f, 1.0f}, {0.424f, 0.753f, 0.541f, 1.0f},
                {0.851f, 0.663f, 0.169f, 1.0f}, {0.941f, 0.478f, 0.416f, 1.0f},
                {0.627f, 0.655f, 0.698f, 1.0f}, {0.941f, 0.294f, 0.376f, 1.0f},
                {0.843f, 0.149f, 0.239f, 1.0f}
            };
        }
    }();
    const float* c_muted = tc.muted;
    const float* c_ok = tc.ok;
    const float* c_warn = tc.warn;
    const float* c_err = tc.err;
    const float* c_native = tc.native_c;
    const float* c_accent = tc.accent;
    const float* c_tab_active = tc.tab_active;
    auto colored = [&](const char* txt, const float col[4]) {
        if (ui.colored_text) ui.colored_text(txt, col);
        else ui.text(txt);
    };
    auto hover_tip = [&](std::string_view tip) {
        if (tip.empty()) return;
        if (recording) {
            recording->ui_commands.push_back({UiCommand::tooltip, std::string(tip)});
        } else {
            show_live_tooltip(ui, tip);
        }
    };
    auto push_btn_accent = [&](bool active) -> bool {
        if (active && ui.push_style_color && ui.pop_style_color) {
            ui.push_style_color(1, c_tab_active);
            return true;
        }
        return false;
    };
    auto pop_btn_accent = [&](bool pushed) {
        if (pushed && ui.pop_style_color) ui.pop_style_color(1);
    };
    const size_t lang = a.locale.display_index;
    const float ui_s = std::clamp(a.current_ui_scale, 0.85f, 2.0f);
    auto with_id = [](const char* visible, const char* id) -> std::string {
        return std::string(visible) + "##" + id;
    };
    auto named_header = [&](const char* visible, const char* key) -> bool {
        const std::string lbl = with_id(visible, key);
        rec_expand_key = key;
        const bool open = ui.header(lbl.c_str());
        rec_expand_key.clear();
        return open;
    };
    auto nav_button = [&](const char* label, const char* id, const char* cmd, bool active) {
        if (structured) {
            const bool p = push_btn_accent(active);
            const std::string full = with_id(label, id);
            (void)cmd_button(full.c_str(), cmd);
            pop_btn_accent(p);
        } else {
            const std::string br = (active ? ("[" + std::string(label) + "]") : std::string(label)) + "##" + id;
            (void)cmd_button(br.c_str(), cmd);
        }
    };

    if (!a.reshade && !a.detached && a.framegen.enabled() == FgState::on) {
        colored(tr(lang, StrId::BannerFgWarning), c_warn);
    }

    ui.push_id(200000);
    if (a.config.show_dev_tabs) {
        nav_button(tr(lang, StrId::NavMods), "nav_mods", "@tab:1", a.active_tab == 1);
        if (ui.same_line) ui.same_line();
        nav_button(tr(lang, StrId::NavHotkeys), "nav_hotkeys", "@tab:6", a.active_tab == 6);
        if (ui.same_line) ui.same_line();
        nav_button(tr(lang, StrId::NavSettings), "nav_settings", "@tab:5", a.active_tab == 5);
        if (ui.same_line) ui.same_line();
        nav_button(tr(lang, StrId::NavStatus), "nav_status", "@tab:2", a.active_tab == 2);
        if (ui.same_line) ui.same_line();
        nav_button(tr(lang, StrId::NavConsole), "nav_console", "@tab:3", a.active_tab == 3);
        if (ui.same_line) ui.same_line();
        nav_button(tr(lang, StrId::NavLog), "nav_log", "@tab:4", a.active_tab == 4);
        if (ui.same_line) ui.same_line();
        nav_button(tr(lang, structured ? StrId::NavAll : StrId::NavAllView), "nav_all", "@tab:0", a.active_tab == 0);
    } else {
        nav_button(tr(lang, StrId::NavMods), "nav_mods", "@tab:1", a.active_tab == 1);
        if (ui.same_line) ui.same_line();
        nav_button(tr(lang, StrId::NavHotkeys), "nav_hotkeys", "@tab:6", a.active_tab == 6);
        if (ui.same_line) ui.same_line();
        nav_button(tr(lang, StrId::NavSettings), "nav_settings", "@tab:5", a.active_tab == 5);
        if (ui.same_line) ui.same_line();
        nav_button(tr(lang, StrId::NavTools), "nav_tools", "@tab:2", a.active_tab == 2);
    }
    {
        const std::string tk = toggle_key_name(a.config.toggle_key);
        const bool is_pinned = a.keep_visible.load(std::memory_order_relaxed);
        const bool is_playing = a.play_through.load(std::memory_order_relaxed);
        if (is_playing) {
            if (ui.same_line) ui.same_line();
            const std::string badge = tr_fmt(lang, StrId::TopPlayingBadge, {{"key", tk}});
            colored(badge.c_str(), c_ok);
        } else if (is_pinned) {
            if (ui.same_line) ui.same_line();
            const std::string play_lbl = tr_fmt(lang, StrId::TopPlayBtn, {{"key", tk}}) + "##top_play";
            (void)cmd_button(play_lbl.c_str(), "@play_now");
            hover_tip(tr(lang, StrId::TopPlayTip));
            if (ui.same_line) ui.same_line();
            nav_button(tr(lang, StrId::TopPinned), "top_pinned", "@pin_toggle", true);
            hover_tip(tr(lang, StrId::TopPinnedTip));
        } else {
            if (ui.same_line) ui.same_line();
            const std::string pin_play = with_id(tr(lang, StrId::TopPinPlay), "top_pin_play");
            (void)cmd_button(pin_play.c_str(), "@pin_play");
            hover_tip(tr(lang, StrId::TopPinPlayTip));
        }
        if (ui.same_line) ui.same_line();
        const std::string lang_btn = "[" + a.locale.active_code + "]##top_lang";
        (void)cmd_button(lang_btn.c_str(), "@open_lang");
        const std::string lang_full = a.locale.active_native + " (" + a.locale.active_code + ")";
        hover_tip(tr_fmt(lang, StrId::TopLangTip, {{"lang", lang_full}}));
        if (a.has_solo_hud.load(std::memory_order_relaxed) && a.solo_show_main.load(std::memory_order_relaxed)) {
            if (ui.same_line) ui.same_line();
            const std::string hide_lbl = with_id(tr(lang, StrId::OverlaySoloHideMenu), "top_solo_hide");
            (void)cmd_button(hide_lbl.c_str(), "@solo_hide_menu");
        }
        if (structured && ui.same_line) {
            ui.same_line();
            colored(tr(lang, StrId::TopEscHint), c_muted);
        }
    }
    ui.pop_id();
    ui.separator();

    const bool tools_mode = !a.config.show_dev_tabs && a.active_tab == 2;
    const bool all_mode = (a.active_tab == 0) || (tools_mode && a.selected_tools_subtab == 5);
    const bool show_mods = a.active_tab == 1;
    const bool show_status = a.active_tab == 0 || a.active_tab == 2;
    const bool show_console = all_mode || a.active_tab == 3;
    const bool show_log = all_mode || a.active_tab == 4;
    const bool show_settings = a.active_tab == 5;
    const bool show_hotkeys = a.active_tab == 6;

    auto draw_pending_approvals = [&]() {
        if (!a.approval_notice.empty()) colored(a.approval_notice.c_str(), c_ok);
        if (!a.model.pending_approvals_v2.empty()) {
            for (const auto& pa : a.model.pending_approvals_v2) {
                if (pa.native == 0 && (pa.changes != 0 || pa.missing_caps_mask != 0)) {
                    ui.push_id(static_cast<int>(0x21000000u + (std::hash<std::string>{}(pa.folder) & 0x0FFFFFFFu)));
                    std::string caps_line;
                    auto add_cap = [&](StrId id) {
                        if (!caps_line.empty()) caps_line += " ";
                        caps_line += tr(lang, id);
                    };
                    if (pa.missing_caps_mask & BSX_LUA_CAP_SERVER_COMMANDS) add_cap(StrId::ApprovalCapGameplay);
                    if (pa.missing_caps_mask & BSX_LUA_CAP_SNAPSHOT_PROVIDER) add_cap(StrId::ApprovalCapReads);
                    if (pa.missing_caps_mask & BSX_LUA_CAP_COSAVE) add_cap(StrId::ApprovalCapCosave);
                    const std::string safe_nm = safe_label(pa.name);
                    const std::string safe_fl = safe_label(pa.folder);
                    const std::string msg = tr_fmt(lang, StrId::ApprovalConsentNeeded, {{"name", safe_nm}, {"folder", safe_fl}}) +
                        (caps_line.empty() ? "" : (" - " + caps_line));
                    colored(msg.c_str(), c_warn);
                    if (pa.summary[0]) {
                        const std::string safe_sum = safe_label(pa.summary);
                        const std::string det = "  " + tr_fmt(lang, StrId::ApprovalRequests, {{"summary", safe_sum}});
                        colored(det.c_str(), c_muted);
                    }
                    if (structured && ui.same_line) ui.same_line();
                    const std::string cmd = "@approve_caps:" + std::string(pa.folder) + ":" + std::to_string(pa.missing_caps_mask);
                    const std::string btn_label = with_id(
                        tr(lang, pa.missing_caps_mask ? StrId::ApprovalApproveEnable : StrId::ApprovalApproveReload),
                        "approve_caps");
                    (void)cmd_button(btn_label.c_str(), cmd.c_str());
                    ui.pop_id();
                } else if (pa.native != 0) {
                    const std::string safe_fl = safe_label(pa.folder);
                    const std::string msg = tr_fmt(lang, StrId::ApprovalWaitingNative, {{"folder", safe_fl}});
                    colored(msg.c_str(), c_warn);
                }
            }
            if (structured) ui.separator();
        } else if (!a.model.pending_approvals.empty()) {
            for (const auto& pa : a.model.pending_approvals) {
                if (pa.native == 0 && pa.changes != 0) {
                    ui.push_id(static_cast<int>(0x21000000u + (std::hash<std::string>{}(pa.folder) & 0x0FFFFFFFu)));
                    const std::string safe_nm = safe_label(pa.name);
                    const std::string safe_fl = safe_label(pa.folder);
                    const std::string msg = tr_fmt(lang, StrId::ApprovalPending, {{"name", safe_nm}, {"folder", safe_fl}});
                    colored(msg.c_str(), c_warn);
                    if (ui.same_line) ui.same_line();
                    const std::string cmd = "@approve:" + std::string(pa.folder);
                    const std::string btn_label = with_id(tr(lang, StrId::ApprovalApproveReload), "approve_reload");
                    (void)cmd_button(btn_label.c_str(), cmd.c_str());
                    ui.pop_id();
                } else if (pa.native != 0) {
                    const std::string safe_fl = safe_label(pa.folder);
                    const std::string msg = tr_fmt(lang, StrId::ApprovalWaitingNative, {{"folder", safe_fl}});
                    colored(msg.c_str(), c_warn);
                }
            }
            if (structured) ui.separator();
        }
    };

    auto draw_settings_editor = [&]() {
        if (a.settings_folder.empty() || !a.model.settings_available) return;
        ui.separator();
        ui.push_id(200100);
        const std::string safe_fl = safe_label(a.settings_folder);
        const std::string title = tr_fmt(lang, StrId::SettingsTitle, {{"folder", safe_fl}});
        colored(title.c_str(), c_accent);
        if (!a.settings_notice.empty()) ui.text(a.settings_notice.c_str());
        if (a.settings_rows.empty()) {
            colored(tr(lang, StrId::SettingsEmpty), c_muted);
        } else {
            for (size_t si = 0; si < a.settings_rows.size(); ++si) {
                const auto& sr = a.settings_rows[si];
                const std::string map_key = sr.section + "\n" + sr.key;
                auto& buf = a.settings_inputs[map_key];
                const std::string label = (sr.section.empty() ? std::string{} : "[" + safe_label(sr.section) + "] ") + safe_label(sr.key);
                ui.push_id(static_cast<int>(si + 1));
                rec_setting_key = map_key;
                if (ui.input_text) (void)ui.input_text(label.c_str(), buf.data(), buf.size());
                else ui.text((label + "=" + buf.data()).c_str());
                rec_setting_key.clear();
                ui.pop_id();
            }
            const std::string save_lbl = with_id(tr(lang, StrId::SettingsSaveReload), "settings_save");
            (void)cmd_button(save_lbl.c_str(), "@settings_save");
            if (ui.same_line) ui.same_line();
        }
        const std::string close_lbl = with_id(tr(lang, StrId::SettingsClose), "settings_close");
        (void)cmd_button(close_lbl.c_str(), "@settings_close");
        ui.pop_id();
    };

    auto draw_conflicts_panel = [&]() {
        ui.push_id(200300);
        if (!a.conflict_notice.empty()) ui.text(a.conflict_notice.c_str());
        if (!a.model.conflicts_available) {
            colored(tr(lang, StrId::ConflictsUnavailable), c_muted);
        } else if (a.model.conflict_channels.empty()) {
            colored(tr(lang, StrId::ConflictsEmpty), c_muted);
        } else {
            const std::string reset_lbl = with_id(tr(lang, StrId::ConflictsReset), "hooks_clear");
            (void)cmd_button(reset_lbl.c_str(), "@hooks_clear");
            ui.separator();
            for (size_t ci = 0; ci < a.model.conflict_channels.size(); ++ci) {
                const auto& ch = a.model.conflict_channels[ci];
                ui.push_id(static_cast<int>(1000 + ci));
                char eff_buf[32]{};
                std::snprintf(eff_buf, sizeof eff_buf, "%.2f", ch.effective_value);
                const std::string safe_win = safe_label(ch.winner);
                const std::string hdr = (ch.conflict ? (std::string(tr(lang, StrId::ConflictsTagConflict)) + " ") : std::string{}) +
                    safe_label(ch.channel) + " => " + eff_buf +
                    (ch.winner.empty() ? std::string{} : (" " + tr_fmt(lang, StrId::ConflictsWinner, {{"winner", safe_win}})));
                colored(hdr.c_str(), ch.conflict ? c_warn : c_ok);
                for (size_t ei = 0; ei < ch.entries.size(); ++ei) {
                    const auto& e = ch.entries[ei];
                    ui.push_id(static_cast<int>(ei + 1));
                    char vals_buf[64]{};
                    std::snprintf(vals_buf, sizeof vals_buf, "prio=%d mult=%.2f add=%.2f",
                                  e.effective_priority, e.mult, e.add);
                    const std::string state_tag = e.muted
                        ? (std::string(" ") + tr(lang, StrId::ConflictsTagMuted))
                        : (!e.enabled ? (std::string(" ") + tr(lang, StrId::ConflictsTagDisabled)) : std::string{});
                    const std::string line = "  " + safe_label(e.script_id) + ": " + vals_buf + state_tag;
                    ui.text(line.c_str());
                    if (ui.same_line) ui.same_line();
                    const std::string dn_cmd = "@hook_prio:" + ch.channel + "|" + e.script_id + "|" + std::to_string(e.effective_priority - 1);
                    (void)cmd_button("-##hook_dn", dn_cmd.c_str());
                    if (ui.same_line) ui.same_line();
                    const std::string up_cmd = "@hook_prio:" + ch.channel + "|" + e.script_id + "|" + std::to_string(e.effective_priority + 1);
                    (void)cmd_button("+##hook_up", up_cmd.c_str());
                    if (ui.same_line) ui.same_line();
                    const std::string mute_cmd = "@hook_mute:" + ch.channel + "|" + e.script_id + "|" + (e.muted ? "0" : "1");
                    const std::string mute_lbl = with_id(tr(lang, e.muted ? StrId::ConflictsUnmute : StrId::ConflictsMute), "hook_mute");
                    (void)cmd_button(mute_lbl.c_str(), mute_cmd.c_str());
                    ui.pop_id();
                }
                ui.pop_id();
            }
        }
        ui.pop_id();
    };

    auto draw_language_selector = [&]() {
        auto is_auto_code = [](std::string_view sv) noexcept {
            if (sv.empty() || sv.size() != 4) return sv.empty();
            return std::tolower(static_cast<unsigned char>(sv[0])) == 'a' &&
                   std::tolower(static_cast<unsigned char>(sv[1])) == 'u' &&
                   std::tolower(static_cast<unsigned char>(sv[2])) == 't' &&
                   std::tolower(static_cast<unsigned char>(sv[3])) == 'o';
        };
        const bool is_auto = is_auto_code(a.locale.override_code);
        const size_t game_idx = locale_index_from_code(a.locale.game_code);
        const std::string game_lbl = std::string(locale_native_name(game_idx)) + " (" + locale_code(game_idx) + ")";
        const std::string active_lbl = std::string(locale_native_name(a.locale.active_index)) + " (" + locale_code(a.locale.active_index) + ")";
        const std::string auto_lbl = tr_fmt(lang, StrId::OverlayLangAuto, {{"lang", game_lbl}});
        const std::string preview = is_auto ? auto_lbl : active_lbl;
        const std::string combo_lbl = with_id(tr(lang, StrId::OverlayLanguage), "overlay_language");

        if (ui.begin_combo && ui.selectable && ui.end_combo) {
            if (ui.set_next_item_width) ui.set_next_item_width(340.0f);
            if (ui.begin_combo(combo_lbl.c_str(), preview.c_str())) {
                ui.push_id(0);
                const std::string auto_item = with_id(auto_lbl.c_str(), "lang_opt_auto");
                rec_button_cmd = "@lang:auto";
                if (ui.selectable(auto_item.c_str(), is_auto)) handle_overlay_command(a, "@lang:auto");
                rec_button_cmd.clear();
                ui.pop_id();
                for (size_t i = 0; i < i18n_data::kLocaleCount; ++i) {
                    ui.push_id(static_cast<int>(i + 1));
                    const std::string code = locale_code(i);
                    const std::string item_lbl = std::string(locale_native_name(i)) + " (" + code + ")##lang_opt_" + code;
                    const std::string cmd = "@lang:" + code;
                    const bool is_sel = !is_auto && a.locale.active_index == i;
                    rec_button_cmd = cmd;
                    if (ui.selectable(item_lbl.c_str(), is_sel)) handle_overlay_command(a, cmd);
                    rec_button_cmd.clear();
                    ui.pop_id();
                }
                ui.end_combo();
            }
        } else {
            const size_t next_idx = is_auto ? 0u : ((a.locale.active_index + 1u) % (i18n_data::kLocaleCount + 1u));
            const std::string next_cmd = (next_idx >= i18n_data::kLocaleCount)
                ? std::string("@lang:auto")
                : (std::string("@lang:") + locale_code(next_idx));
            const std::string btn_lbl = std::string(tr(lang, StrId::OverlayLanguage)) + ": [" + preview + "]##overlay_language_btn";
            (void)cmd_button(btn_lbl.c_str(), next_cmd.c_str());
        }
        const StrId src_id = a.locale.source == BSX_LOCALE_SOURCE_GAME
            ? StrId::OverlayLangSourceGame
            : (a.locale.source == BSX_LOCALE_SOURCE_OVERRIDE ? StrId::OverlayLangSourceOverride : StrId::OverlayLangSourceDefault);
        colored(tr_fmt(lang, src_id, {{"lang", active_lbl}}).c_str(), c_muted);
        if (!a.locale.notice.empty()) colored(a.locale.notice.c_str(), c_ok);
        if (a.locale.reshade_glyph_fallback) {
            colored(tr_fmt(lang, StrId::OverlayReshadeFontFallback, {{"lang", active_lbl}}).c_str(), c_warn);
        }
    };

    auto draw_overlay_settings = [&]() {
        ui.push_id(200200);
        const std::string tk = toggle_key_name(a.config.toggle_key);

        colored(tr(lang, StrId::OverlaySectionDisplay), c_accent);
        ui.separator();
        {
            static constexpr OverlayBackend kBackends[] = {
                OverlayBackend::Auto, OverlayBackend::Detached, OverlayBackend::Dx12, OverlayBackend::ReShade
            };
            static constexpr StrId kBackendStrs[] = {
                StrId::OverlayBackendAuto, StrId::OverlayBackendDetached, StrId::OverlayBackendDx12, StrId::OverlayBackendReshade
            };
            int cur_bi = 0;
            for (int i = 0; i < 4; ++i) if (kBackends[i] == a.config.backend) { cur_bi = i; break; }
            const std::string blbl = with_id(tr(lang, StrId::OverlayBackend), "overlay_backend");
            if (ui.begin_combo && ui.selectable && ui.end_combo) {
                if (ui.set_next_item_width) ui.set_next_item_width(std::round(340.0f * ui_s));
                if (ui.begin_combo(blbl.c_str(), tr(lang, kBackendStrs[cur_bi]))) {
                    for (int i = 0; i < 4; ++i) {
                        ui.push_id(i);
                        const std::string cmd = std::string("@backend:") + backend_name(kBackends[i]);
                        const std::string opt = with_id(tr(lang, kBackendStrs[i]), backend_name(kBackends[i]));
                        rec_button_cmd = cmd;
                        if (ui.selectable(opt.c_str(), i == cur_bi)) handle_overlay_command(a, cmd);
                        rec_button_cmd.clear();
                        ui.pop_id();
                    }
                    ui.end_combo();
                }
            } else {
                const int next_bi = (cur_bi + 1) % 4;
                const std::string cmd = std::string("@backend:") + backend_name(kBackends[next_bi]);
                const std::string btn = std::string(tr(lang, StrId::OverlayBackend)) + ": [" +
                    tr(lang, kBackendStrs[cur_bi]) + "]##overlay_backend_btn";
                (void)cmd_button(btn.c_str(), cmd.c_str());
            }
            const OverlayBackend ab = a.active_backend.load(std::memory_order_relaxed);
            const char* active_lbl = (ab == OverlayBackend::Detached || a.detached) ? tr(lang, StrId::OverlayBackendDetached)
                : ((ab == OverlayBackend::ReShade || a.reshade) ? tr(lang, StrId::OverlayBackendReshade)
                   : (ab == OverlayBackend::Dx12 ? tr(lang, StrId::OverlayBackendDx12)
                      : tr(lang, StrId::OverlayBackendAuto)));
            colored(tr_fmt(lang, StrId::OverlayBackendActive, {{"backend", active_lbl}}).c_str(), c_muted);
            if (!a.backend_notice.empty()) colored(a.backend_notice.c_str(), c_warn);
        }
        {
            static constexpr OverlayTheme kThemes[] = {
                OverlayTheme::CrimsonDark, OverlayTheme::ObsidianGold, OverlayTheme::SlateNeutral, OverlayTheme::HighContrast
            };
            static constexpr StrId kThemeStrs[] = {
                StrId::OverlayThemeCrimson, StrId::OverlayThemeObsidianGold, StrId::OverlayThemeSlate, StrId::OverlayThemeHighContrast
            };
            int cur_ti = 0;
            for (int i = 0; i < 4; ++i) if (kThemes[i] == a.config.theme) { cur_ti = i; break; }
            const std::string tlbl = with_id(tr(lang, StrId::OverlayTheme), "overlay_theme");
            if (ui.begin_combo && ui.selectable && ui.end_combo) {
                if (ui.set_next_item_width) ui.set_next_item_width(std::round(240.0f * ui_s));
                if (ui.begin_combo(tlbl.c_str(), tr(lang, kThemeStrs[cur_ti]))) {
                    for (int i = 0; i < 4; ++i) {
                        ui.push_id(i);
                        const std::string cmd = std::string("@theme:") + theme_name(kThemes[i]);
                        const std::string opt = with_id(tr(lang, kThemeStrs[i]), theme_name(kThemes[i]));
                        rec_button_cmd = cmd;
                        if (ui.selectable(opt.c_str(), i == cur_ti)) handle_overlay_command(a, cmd);
                        rec_button_cmd.clear();
                        ui.pop_id();
                    }
                    ui.end_combo();
                }
            } else {
                const int next_ti = (cur_ti + 1) % 4;
                const std::string cmd = std::string("@theme:") + theme_name(kThemes[next_ti]);
                const std::string btn = std::string(tr(lang, StrId::OverlayTheme)) + ": [" +
                    tr(lang, kThemeStrs[cur_ti]) + "]##overlay_theme_btn";
                (void)cmd_button(btn.c_str(), cmd.c_str());
            }
        }
        {
            static constexpr int kScalePcts[] = {0, 85, 100, 115, 125, 150, 175};
            int cur_si = 0;
            for (int i = 0; i < 7; ++i) if (kScalePcts[i] == a.config.ui_scale_pct) { cur_si = i; break; }
            const std::string auto_pct = std::to_string(static_cast<int>(std::lround(a.current_ui_scale * 100.0f)));
            auto scale_label = [&](int pct) -> std::string {
                return pct == 0 ? tr_fmt(lang, StrId::OverlayUiScaleAuto, {{"pct", auto_pct}})
                                : (std::to_string(pct) + "%");
            };
            const std::string slbl = with_id(tr(lang, StrId::OverlayUiScale), "overlay_ui_scale");
            if (ui.begin_combo && ui.selectable && ui.end_combo) {
                if (ui.set_next_item_width) ui.set_next_item_width(std::round(220.0f * ui_s));
                if (ui.begin_combo(slbl.c_str(), scale_label(kScalePcts[cur_si]).c_str())) {
                    for (int i = 0; i < 7; ++i) {
                        ui.push_id(i);
                        const std::string val = ui_scale_ini_value(kScalePcts[i]);
                        const std::string cmd = "@ui_scale:" + val;
                        const std::string opt = scale_label(kScalePcts[i]) + "##scale_" + val;
                        rec_button_cmd = cmd;
                        if (ui.selectable(opt.c_str(), i == cur_si)) handle_overlay_command(a, cmd);
                        rec_button_cmd.clear();
                        ui.pop_id();
                    }
                    ui.end_combo();
                }
            } else {
                const int next_si = (cur_si + 1) % 7;
                const std::string cmd = "@ui_scale:" + ui_scale_ini_value(kScalePcts[next_si]);
                const std::string btn = std::string(tr(lang, StrId::OverlayUiScale)) + ": [" +
                    scale_label(kScalePcts[cur_si]) + "]##overlay_ui_scale_btn";
                (void)cmd_button(btn.c_str(), cmd.c_str());
            }
        }
        {
            int win_alpha = std::clamp(a.config.overlay_alpha, 50, 100);
            const std::string wlbl = with_id(tr(lang, StrId::OverlayWindowOpacity), "overlay_alpha");
            if (ui.set_next_item_width) ui.set_next_item_width(std::round(240.0f * ui_s));
            rec_setting_key = "__overlay_alpha";
            bool wchg = false;
            if (ui.slider_int) {
                wchg = ui.slider_int(wlbl.c_str(), &win_alpha, 50, 100, "%d%%");
            } else {
                float fv = static_cast<float>(win_alpha);
                if (ui.slider(wlbl.c_str(), &fv, 50.0f, 100.0f)) {
                    win_alpha = static_cast<int>(std::lround(fv));
                    wchg = true;
                }
            }
            rec_setting_key.clear();
            if (wchg) handle_overlay_command(a, "@overlay_alpha:" + std::to_string(std::clamp(win_alpha, 50, 100)));

            int pin_alpha = std::clamp(a.config.pinned_alpha, 20, 100);
            const std::string plbl = with_id(tr(lang, StrId::OverlayPinnedOpacity), "pinned_alpha");
            if (ui.set_next_item_width) ui.set_next_item_width(std::round(240.0f * ui_s));
            rec_setting_key = "__pinned_alpha";
            bool pchg = false;
            if (ui.slider_int) {
                pchg = ui.slider_int(plbl.c_str(), &pin_alpha, 20, 100, "%d%%");
            } else {
                float fv = static_cast<float>(pin_alpha);
                if (ui.slider(plbl.c_str(), &fv, 20.0f, 100.0f)) {
                    pin_alpha = static_cast<int>(std::lround(fv));
                    pchg = true;
                }
            }
            rec_setting_key.clear();
            if (pchg) handle_overlay_command(a, "@pinned_alpha:" + std::to_string(std::clamp(pin_alpha, 20, 100)));
        }

        ui.separator();
        colored(tr(lang, StrId::OverlaySectionBehavior), c_accent);
        ui.separator();
        const bool cap_toggle = a.capturing_hotkey && a.capture_is_overlay_toggle;
        const std::string tkey_val = cap_toggle ? std::string(tr(lang, StrId::OverlayTogglePress)) : tk;
        const std::string tlabel = tr_fmt(lang, StrId::OverlayToggleKey, {{"key", tkey_val}}) + "##rebind_toggle";
        (void)cmd_button(tlabel.c_str(), "@rebind_toggle");
        if (!a.toggle_key_notice.empty()) ui.text(a.toggle_key_notice.c_str());

        const bool pin_on = a.keep_visible.load(std::memory_order_relaxed);
        const std::string pin_state = tr(lang, pin_on ? StrId::OverlayStateOn : StrId::OverlayStateOff);
        const std::string pin_lbl = tr_fmt(lang, StrId::OverlayKeepVisible, {{"state", pin_state}}) + "##pin_toggle";
        (void)cmd_button(pin_lbl.c_str(), "@pin_toggle");
        hover_tip(tr(lang, StrId::OverlayKeepVisibleTip));
        if (ui.same_line) ui.same_line();
        const std::string pin_now_lbl = with_id(tr(lang, StrId::OverlayPinPlayNow), "pin_play_now");
        (void)cmd_button(pin_now_lbl.c_str(), "@pin_play");

        bool dev_tabs = a.config.show_dev_tabs;
        const std::string dev_lbl = with_id(tr(lang, StrId::OverlayShowDevTabs), "show_dev_tabs");
        rec_button_cmd = "@dev_tabs_toggle";
        if (ui.checkbox(dev_lbl.c_str(), &dev_tabs)) {
            handle_overlay_command(a, "@dev_tabs_toggle");
        }
        rec_button_cmd.clear();

        draw_language_selector();

        ui.separator();
        colored(tr(lang, StrId::OverlaySectionLayout), c_accent);
        ui.separator();
        const std::string reset_lbl = with_id(tr(lang, StrId::OverlayResetLayout), "reset_layout");
        (void)cmd_button(reset_lbl.c_str(), "@reset_layout");
        if (!a.layout_notice.empty()) colored(a.layout_notice.c_str(), c_ok);

        ui.separator();
        colored(tr(lang, StrId::OverlayTipStacked), c_muted);
        colored(tr(lang, StrId::OverlayTipSubtabs), c_muted);
        colored(tr_fmt(lang, StrId::OverlayTipHudDrag, {{"key", tk}}).c_str(), c_muted);
        colored(a.model.versions.c_str(), c_muted);
        ui.pop_id();
    };

    if (show_mods) {
        draw_pending_approvals();
        if (structured) {
            ui.push_id(200140);
            if (ui.set_next_item_width) ui.set_next_item_width(std::round(240.0f * ui_s));
            if (ui.input_text_live || ui.input_text) {
                ui.push_id(200150);
                if (a.focus_mods_search && ui.set_keyboard_focus_here) {
                    ui.set_keyboard_focus_here();
                    a.focus_mods_search = false;
                }
                rec_setting_key = "__mods_filter";
                const std::string flt_lbl = with_id(tr(lang, StrId::ModsFilter), "mods_flt");
                if (ui.input_text_live) (void)ui.input_text_live(flt_lbl.c_str(), a.mods_filter, sizeof a.mods_filter);
                else (void)ui.input_text(flt_lbl.c_str(), a.mods_filter, sizeof a.mods_filter);
                rec_setting_key.clear();
                ui.pop_id();
            }
            if (a.mods_filter[0] != 0) {
                if (ui.same_line) ui.same_line();
                const std::string clr_lbl = with_id(tr(lang, StrId::ModsSearchClear), "mods_flt_clear");
                (void)cmd_button(clr_lbl.c_str(), "@mods_filter_clear");
            }
            if (ui.same_line) ui.same_line();
            const std::string view_lbl = with_id(
                tr(lang, a.mods_stacked_view ? StrId::ModsViewMasterDetail : StrId::ModsViewStacked), "mods_view");
            (void)cmd_button(view_lbl.c_str(), "@mods_view");
            if (a.model.console_available) {
                if (ui.same_line) ui.same_line();
                const std::string rel_lbl = with_id(tr(lang, StrId::ModsReloadAll), "mods_reload_all");
                (void)cmd_button(rel_lbl.c_str(), ":reload-all");
            }
            ui.pop_id();

            const std::string_view flt(a.mods_filter);
            struct ModGroup {
                std::string owner;
                std::string name;
                std::string state;
                bool is_on = false;
                bool is_paused = false;
                bool is_native = false;
                std::vector<bsx_lua_ui_panel_v6*> lua_panels;
                std::vector<NativeUiPanel*> native_panels;
            };
            std::vector<ModGroup> all_groups;
            auto find_or_add = [&](std::string_view owner, bool is_native) -> ModGroup& {
                const std::string key = owner.empty() ? std::string("unknown") : std::string(owner);
                for (auto& g : all_groups) {
                    if (g.owner == key && g.is_native == is_native) return g;
                }
                all_groups.push_back({key, key, is_native ? "native" : "on", true, false, is_native});
                return all_groups.back();
            };
            for (const auto& sr : a.model.script_rows) {
                auto& g = find_or_add(sr.folder, false);
                if (!sr.name.empty()) g.name = sr.name;
                g.state = sr.state;
                g.is_on = sr.is_on;
                g.is_paused = sr.is_paused;
            }
            for (auto& p : a.model.script_panels) {
                find_or_add(p.owner, false).lua_panels.push_back(&p);
            }
            for (auto& np : a.model.native_panels) {
                find_or_add(np.owner, true).native_panels.push_back(&np);
            }
            const auto all_cui_surfaces = a.custom_ui.list_surfaces();
            for (const auto& cs : all_cui_surfaces) {
                bool matched = false;
                for (const auto& g : all_groups) {
                    if (g.owner == cs.owner) { matched = true; break; }
                }
                if (!matched) (void)find_or_add(cs.owner, false);
            }
            std::vector<ModGroup*> pinned_groups, regular_groups, visible_groups;
            size_t total_visible_panels = 0;
            for (auto& g : all_groups) {
                const size_t pc = g.lua_panels.size() + g.native_panels.size();
                if (!flt.empty()) {
                    bool hit = contains_ci(g.owner, flt) || contains_ci(g.name, flt);
                    for (const auto* lp : g.lua_panels) hit |= contains_ci(lp->title, flt);
                    for (const auto* np : g.native_panels) hit |= contains_ci(np->title, flt);
                    if (!hit) continue;
                }
                total_visible_panels += pc;
                if (a.favorite_mods.count(g.owner) > 0) pinned_groups.push_back(&g);
                else regular_groups.push_back(&g);
            }
            visible_groups.reserve(pinned_groups.size() + regular_groups.size());
            for (auto* g : pinned_groups) visible_groups.push_back(g);
            for (auto* g : regular_groups) visible_groups.push_back(g);
            if (!visible_groups.empty()) {
                if (ui.same_line) ui.same_line();
                const std::string m_cnt = std::to_string(visible_groups.size());
                const std::string p_cnt = std::to_string(total_visible_panels);
                const std::string stats = tr_fmt(lang, StrId::ModsStats, {{"mods", m_cnt}, {"panels", p_cnt}});
                colored(stats.c_str(), c_muted);
            }
            ui.separator();

            if (a.mods_stacked_view) {
                if (ui.begin_child("##mods_stacked_scroll", 0.0f, 0.0f, false)) {
                    if (total_visible_panels == 0) {
                        colored(tr(lang, StrId::ModsNoneMatchPanels), c_muted);
                    } else {
                        for (auto* g : visible_groups) {
                            if (a.solo_owners.count(g->owner) > 0) continue;
                            const bool g_paused = !g->is_native && g->is_paused;
                            for (auto* lp : g->lua_panels) {
                                draw_retained_panel(a, ui, lp->panel_id, lp->title, lp->owner,
                                                    lp->widgets, lp->widget_count, uint32_t(BSX_LUA_UI_V6_MAX_WIDGETS),
                                                    false, lp, g_paused);
                            }
                            for (auto* np : g->native_panels) {
                                draw_retained_panel(a, ui, np->panel_id, np->title, np->owner,
                                                    np->widgets.data(), static_cast<uint32_t>(np->widgets.size()),
                                                    uint32_t(BSX_OVERLAY_UI_MAX_WIDGETS), true);
                            }
                        }
                    }
                }
                ui.end_child();
            } else if (visible_groups.empty()) {
                colored(tr(lang, all_groups.empty() ? StrId::ModsNoneLoaded : StrId::ModsNoneMatch), c_muted);
            } else {
                ModGroup* selected = visible_groups.front();
                for (auto* g : visible_groups) {
                    if (g->owner == a.selected_mod_owner) { selected = g; break; }
                }
                a.selected_mod_owner = selected->owner;

                const float sidebar_w = std::round(330.0f * ui_s);
                if (ui.begin_child("##mods_sidebar", sidebar_w, 0.0f, true)) {
                    size_t active_lua = 0, total_lua = 0;
                    for (const auto* g : visible_groups) {
                        if (!g->is_native) {
                            ++total_lua;
                            if (g->is_on && !g->is_paused) ++active_lua;
                        }
                    }
                    auto draw_sidebar_row = [&](const ModGroup* g, size_t gi, bool is_fav) {
                        ui.push_id(static_cast<int>(0x240000 + gi));
                        const size_t pc = g->lua_panels.size() + g->native_panels.size();
                        if (!g->is_native && a.model.console_available) {
                            bool enabled = g->is_on && !g->is_paused;
                            const std::string toggle_cmd = !g->is_on
                                ? (":reload " + g->owner)
                                : (enabled ? (":pause " + g->owner) : (":resume " + g->owner));
                            rec_button_cmd = toggle_cmd;
                            const bool toggled = ui.checkbox("##mod_en", &enabled);
                            rec_button_cmd.clear();
                            hover_tip(tr(lang, !g->is_on ? StrId::ModsTipReload : (enabled ? StrId::ModsTipPause : StrId::ModsTipResume)));
                            if (toggled) handle_overlay_command(a, toggle_cmd);
                            if (ui.same_line) ui.same_line();
                        }
                        const bool is_solo = a.solo_owners.count(g->owner) > 0;
                        const std::string prefix = is_fav ? "* " : "";
                        std::string suffix;
                        if (is_solo) suffix += " [Own]";
                        else if (pc) suffix += " (" + std::to_string(pc) + ")";
                        constexpr size_t kMaxRowChars = 52;
                        const size_t reserved = prefix.size() + suffix.size();
                        const size_t name_budget = (reserved + 6 < kMaxRowChars) ? (kMaxRowChars - reserved) : 16;
                        const std::string item_lbl = prefix + truncate_label_utf8(safe_label(g->name), name_budget) + suffix;
                        const float* row_col = g->is_native ? c_native
                            : (!g->is_on ? c_err : (g->is_paused ? c_muted : nullptr));
                        const bool pushed_col = row_col && ui.push_style_color && ui.pop_style_color;
                        if (pushed_col) ui.push_style_color(BSX_LUA_UI_COLOR_TEXT, row_col);
                        const std::string sel_cmd = "@select_mod:" + g->owner;
                        rec_button_cmd = sel_cmd;
                        const bool is_sel = (g == selected);
                        const bool clicked = ui.selectable(item_lbl.c_str(), is_sel);
                        rec_button_cmd.clear();
                        if (pushed_col) ui.pop_style_color(1);
                        const std::string safe_st = safe_label(g->state);
                        const std::string tip = safe_label(g->name) + " [" + safe_label(g->owner) + "]" +
                            (g->is_native ? " (C++)" : "") + "\n" +
                            tr_fmt(lang, StrId::ModsStatusLabel, {{"state", safe_st}});
                        hover_tip(tip);
                        if (clicked) handle_overlay_command(a, sel_cmd);
                        ui.pop_id();
                    };

                    if (!pinned_groups.empty()) {
                        colored(tr(lang, StrId::ModsPinnedHdr), c_accent);
                        for (size_t gi = 0; gi < pinned_groups.size(); ++gi) {
                            draw_sidebar_row(pinned_groups[gi], gi, true);
                        }
                        if (!regular_groups.empty()) ui.separator();
                    }
                    for (size_t gi = 0; gi < regular_groups.size(); ++gi) {
                        draw_sidebar_row(regular_groups[gi], pinned_groups.size() + gi, false);
                    }
                    ui.separator();
                    const std::string a_cnt = std::to_string(active_lua);
                    const std::string t_cnt = std::to_string(total_lua);
                    const std::string hdr = total_lua > 0
                        ? tr_fmt(lang, StrId::ModsInstalledCount, {{"active", a_cnt}, {"total", t_cnt}})
                        : std::string(tr(lang, StrId::ModsInstalled));
                    colored(hdr.c_str(), c_muted);
                    if (a.model.console_available && total_lua > 0) {
                        ui.push_id(200175);
                        const std::string on_lbl = with_id(tr(lang, StrId::ModsAllOn), "mods_all_on");
                        (void)cmd_button(on_lbl.c_str(), ":resume-all");
                        if (ui.same_line) ui.same_line();
                        const std::string off_lbl = with_id(tr(lang, StrId::ModsAllOff), "mods_all_off");
                        (void)cmd_button(off_lbl.c_str(), ":pause-all");
                        ui.pop_id();
                    }
                }
                ui.end_child();
                if (ui.same_line) ui.same_line();
                if (ui.begin_child("##mods_detail", 0.0f, 0.0f, true)) {
                    const std::string safe_sel_name = safe_label(selected->name);
                    const std::string safe_sel_st = safe_label(selected->state);
                    const float* st_col = selected->is_native ? c_native
                        : (!selected->is_on ? c_err : (selected->is_paused ? c_warn : c_ok));
                    const char* pill_lbl = selected->is_native ? "C++"
                        : (!selected->is_on ? tr(lang, StrId::ModsStateError)
                           : (selected->is_paused ? tr(lang, StrId::ModsStatePaused)
                              : tr(lang, StrId::ModsStateActive)));
                    const std::string pill = "[" + std::string(pill_lbl) + "]";
                    colored(safe_sel_name.c_str(), c_accent);
                    if (ui.same_line) ui.same_line();
                    colored(pill.c_str(), st_col);
                    hover_tip(safe_sel_name + " [" + safe_label(selected->owner) + "]\n" +
                              tr_fmt(lang, StrId::ModsStatusLabel, {{"state", safe_sel_st}}));

                    ui.push_id(200180);
                    const bool is_fav = a.favorite_mods.count(selected->owner) > 0;
                    const std::string fav_cmd = "@fav_toggle:" + selected->owner;
                    const std::string fav_lbl = with_id(tr(lang, is_fav ? StrId::ModsUnpinMod : StrId::ModsPinMod), "mod_fav");
                    if (ui.same_line) ui.same_line();
                    (void)cmd_button(fav_lbl.c_str(), fav_cmd.c_str());

                    const size_t pc = selected->lua_panels.size() + selected->native_panels.size();
                    const bool is_solo = a.solo_owners.count(selected->owner) > 0;
                    const bool solo_is_open = a.open_solo_owners.count(selected->owner) > 0;
                    if (pc > 0 || is_solo) {
                        const std::string mode_cmd = "@solo_mode:" + selected->owner;
                        const std::string mode_lbl = with_id(
                            tr(lang, is_solo ? StrId::ModsModeSolo : StrId::ModsModeHub), "mod_display_mode");
                        if (ui.same_line) ui.same_line();
                        const bool mode_accent = push_btn_accent(is_solo);
                        (void)cmd_button(mode_lbl.c_str(), mode_cmd.c_str());
                        pop_btn_accent(mode_accent);
                        hover_tip(tr(lang, StrId::ModsModeTip));

                        if (is_solo) {
                            const std::string open_cmd = "@solo_toggle:" + selected->owner;
                            const std::string open_lbl = with_id(
                                tr(lang, solo_is_open ? StrId::ModsCloseSolo : StrId::ModsOpenSolo), "mod_solo_open");
                            if (ui.same_line) ui.same_line();
                            (void)cmd_button(open_lbl.c_str(), open_cmd.c_str());
                        } else if (pc > 0) {
                            const bool is_pop = a.popout_owners.count(selected->owner) > 0;
                            const std::string pop_cmd = "@popout_toggle:" + selected->owner;
                            const std::string pop_lbl = with_id(tr(lang, is_pop ? StrId::ModsDock : StrId::ModsPopout), "mod_popout");
                            if (ui.same_line) ui.same_line();
                            (void)cmd_button(pop_lbl.c_str(), pop_cmd.c_str());
                        }
                    }
                    {
                        const bool cap_this = a.capturing_hotkey && a.capture_mod_hotkey_owner == selected->owner;
                        const auto hk_it = a.mod_hotkeys.find(selected->owner);
                        const std::string hk_val = cap_this
                            ? std::string(tr(lang, StrId::WidgetHotkeyPress))
                            : ((hk_it != a.mod_hotkeys.end() && !hk_it->second.empty())
                                ? hk_it->second
                                : std::string(tr(lang, StrId::WidgetHotkeyNone)));
                        const std::string hk_lbl = tr_fmt(lang, StrId::ModsWindowHotkey, {{"key", hk_val}}) + "##mod_win_hk";
                        const std::string hk_cmd = "@rebind_mod_hk:" + selected->owner;
                        const bool cap_p = push_btn_accent(cap_this);
                        (void)cmd_button(hk_lbl.c_str(), hk_cmd.c_str());
                        pop_btn_accent(cap_p);
                    }

                    if (!selected->is_native && a.model.console_available) {
                        if (a.model.settings_available) {
                            if (ui.same_line) ui.same_line();
                            const std::string scmd = "@settings:" + selected->owner;
                            const std::string s_lbl = with_id(
                                tr(lang, a.settings_folder == selected->owner ? StrId::ModsHideIni : StrId::ModsIniSettings), "mod_ini");
                            (void)cmd_button(s_lbl.c_str(), scmd.c_str());
                        }
                        if (selected->is_on) {
                            if (ui.same_line) ui.same_line();
                            const std::string pcmd = std::string(selected->is_paused ? ":resume " : ":pause ") + selected->owner;
                            const std::string p_lbl = with_id(tr(lang, selected->is_paused ? StrId::ModsResume : StrId::ModsPause), "mod_pause");
                            (void)cmd_button(p_lbl.c_str(), pcmd.c_str());
                        }
                        if (ui.same_line) ui.same_line();
                        const std::string rcmd = ":reload " + selected->owner;
                        const std::string rel_lbl = with_id(tr(lang, StrId::ModsReload), "mod_reload");
                        (void)cmd_button(rel_lbl.c_str(), rcmd.c_str());
                    }
                    ui.pop_id();
                    if (a.settings_folder == selected->owner) draw_settings_editor();
                    ui.separator();

                    const bool paused_lua = !selected->is_native && selected->is_paused;
                    if (paused_lua) {
                        colored(tr(lang, StrId::ModsPausedNotice), c_warn);
                    }

                    const auto owner_cui_surfaces = a.custom_ui.list_surfaces(selected->owner);
                    if (!owner_cui_surfaces.empty()) {
                        colored("Custom UIs", c_accent);
                        ui.push_id(200192);
                        for (size_t ci = 0; ci < owner_cui_surfaces.size(); ++ci) {
                            const auto& cs = owner_cui_surfaces[ci];
                            ui.push_id(static_cast<int>(ci));
                            const std::string state_tag = cs.visible ? "[Visible]" : "[Hidden]";
                            const std::string row_txt = safe_label(cs.surface_title) + " (" + cs.surface_id + ") " + state_tag;
                            colored(row_txt.c_str(), cs.visible ? c_ok : c_muted);
                            if (ui.same_line) ui.same_line();
                            const std::string btn_lbl = std::string(cs.visible ? "Hide" : "Show") + "##cui_tgl";
                            const std::string tgl_cmd = "@cui_toggle:" + cs.owner + "|" + cs.doc_id + "|" + cs.surface_id;
                            const bool acc = push_btn_accent(cs.visible);
                            (void)cmd_button(btn_lbl.c_str(), tgl_cmd.c_str());
                            pop_btn_accent(acc);
                            ui.pop_id();
                        }
                        ui.pop_id();
                        ui.separator();
                    }

                    if (pc == 0) {
                        if (owner_cui_surfaces.empty()) {
                            colored(tr(lang, StrId::ModsNoUiPanels), c_muted);
                        }
                    } else if (is_solo) {
                        if (ui.text_wrapped) ui.text_wrapped(tr(lang, StrId::ModsSoloNotice));
                        else colored(tr(lang, StrId::ModsSoloNotice), c_muted);
                        if (ui.spacing) ui.spacing();
                        ui.push_id(200188);
                        const std::string open_cmd = "@solo_toggle:" + selected->owner;
                        const std::string open_lbl = with_id(
                            tr(lang, solo_is_open ? StrId::ModsCloseSolo : StrId::ModsOpenSolo), "solo_card_open");
                        (void)cmd_button(open_lbl.c_str(), open_cmd.c_str());
                        if (ui.same_line) ui.same_line();
                        const std::string hub_cmd = "@solo_mode:" + selected->owner;
                        const std::string hub_lbl = with_id(tr(lang, StrId::ModsMoveToHub), "solo_card_hub");
                        (void)cmd_button(hub_lbl.c_str(), hub_cmd.c_str());
                        ui.pop_id();
                    } else if (pc == 1 || !ui.begin_tab_bar || !ui.begin_tab_item || !ui.end_tab_item || !ui.end_tab_bar) {
                        for (auto* lp : selected->lua_panels) {
                            colored(safe_label(lp->title).c_str(), c_accent);
                            ui.push_id(static_cast<int>(lp->panel_id & 0x7FFFFFFFull));
                            rec_panel_id = lp->panel_id; rec_is_native = false;
                            draw_themed_lua_widgets(a, ui, *lp, paused_lua);
                            rec_panel_id = 0; rec_widget_id = 0;
                            ui.pop_id();
                        }
                        for (auto* np : selected->native_panels) {
                            colored(safe_label(np->title).c_str(), c_native);
                            ui.push_id(static_cast<int>(0x20000000u + (np->panel_id & 0x0FFFFFFFull)));
                            rec_panel_id = np->panel_id; rec_is_native = true;
                            draw_retained_widgets(a, ui, np->panel_id, np->widgets.data(),
                                                  static_cast<uint32_t>(np->widgets.size()),
                                                  uint32_t(BSX_OVERLAY_UI_MAX_WIDGETS), true);
                            rec_panel_id = 0; rec_widget_id = 0; rec_is_native = false;
                            ui.pop_id();
                        }
                    } else {
                        const std::string tbar_id = "##mod_tabs_" + selected->owner;
                        if (ui.begin_tab_bar(tbar_id.c_str())) {
                            for (auto* lp : selected->lua_panels) {
                                const std::string tab_lbl = safe_label(lp->title) + "##mp_" + std::to_string(lp->panel_id);
                                if (ui.begin_tab_item(tab_lbl.c_str())) {
                                    ui.push_id(static_cast<int>(lp->panel_id & 0x7FFFFFFFull));
                                    rec_panel_id = lp->panel_id; rec_is_native = false;
                                    draw_themed_lua_widgets(a, ui, *lp, paused_lua);
                                    rec_panel_id = 0; rec_widget_id = 0;
                                    ui.pop_id();
                                    ui.end_tab_item();
                                }
                            }
                            for (auto* np : selected->native_panels) {
                                const std::string tab_lbl = safe_label(np->title) + "##np_" + std::to_string(np->panel_id);
                                if (ui.begin_tab_item(tab_lbl.c_str())) {
                                    ui.push_id(static_cast<int>(0x20000000u + (np->panel_id & 0x0FFFFFFFull)));
                                    rec_panel_id = np->panel_id; rec_is_native = true;
                                    draw_retained_widgets(a, ui, np->panel_id, np->widgets.data(),
                                                          static_cast<uint32_t>(np->widgets.size()),
                                                          uint32_t(BSX_OVERLAY_UI_MAX_WIDGETS), true);
                                    rec_panel_id = 0; rec_widget_id = 0; rec_is_native = false;
                                    ui.pop_id();
                                    ui.end_tab_item();
                                }
                            }
                            ui.end_tab_bar();
                        }
                    }
                }
                ui.end_child();
            }
        } else {
            if (ui.input_text) {
                ui.push_id(200150);
                if (a.focus_mods_search && ui.set_keyboard_focus_here) {
                    ui.set_keyboard_focus_here();
                    a.focus_mods_search = false;
                }
                rec_setting_key = "__mods_filter";
                const std::string flt_lbl = with_id(tr(lang, StrId::ModsFilterMods), "mods_flt");
                (void)ui.input_text(flt_lbl.c_str(), a.mods_filter, sizeof a.mods_filter);
                rec_setting_key.clear();
                ui.pop_id();
            }
            if (a.mods_filter[0] != 0) {
                if (ui.same_line) ui.same_line();
                const std::string clr_lbl = with_id(tr(lang, StrId::ModsSearchClear), "mods_flt_clear");
                (void)cmd_button(clr_lbl.c_str(), "@mods_filter_clear");
            }
            const std::string_view flt(a.mods_filter);
            auto matches_filter = [&](const char* title, const char* owner) {
                if (flt.empty()) return true;
                return contains_ci(title ? title : "", flt) || contains_ci(owner ? owner : "", flt);
            };
            if (a.model.script_panels.empty() && a.model.native_panels.empty()) {
                ui.text(tr(lang, StrId::ModsNonePanelsLegacy));
            } else {
                size_t shown = 0;
                for (auto& panel : a.model.script_panels) {
                    if (!matches_filter(panel.title, panel.owner)) continue;
                    bool is_panel_paused = false;
                    for (const auto& sr : a.model.script_rows) {
                        if (sr.folder == panel.owner) {
                            is_panel_paused = sr.is_paused;
                            break;
                        }
                    }
                    draw_retained_panel(a, ui, panel.panel_id, panel.title, panel.owner,
                                        panel.widgets, panel.widget_count, uint32_t(BSX_LUA_UI_V6_MAX_WIDGETS),
                                        false, &panel, is_panel_paused);
                    ++shown;
                }
                for (auto& panel : a.model.native_panels) {
                    if (!matches_filter(panel.title, panel.owner)) continue;
                    draw_retained_panel(a, ui, panel.panel_id, panel.title, panel.owner,
                                        panel.widgets.data(), static_cast<uint32_t>(panel.widgets.size()),
                                        uint32_t(BSX_OVERLAY_UI_MAX_WIDGETS), true);
                    ++shown;
                }
                if (shown == 0 && !flt.empty()) ui.text(tr(lang, StrId::ModsNoneMatchLegacy));
            }
        }
    }

    if (show_hotkeys) {
        auto draw_hotkeys_body = [&]() {
            struct HotkeyWidgetRef {
                bool is_native = false;
                uint64_t panel_id = 0;
                uint64_t widget_id = 0;
                std::string label;
                std::string value;
            };
            struct HotkeyModGroup {
                std::string owner;
                std::string name;
                bool is_native = false;
                bool has_panels = false;
                std::vector<HotkeyWidgetRef> widgets;
            };
            std::vector<HotkeyModGroup> groups;
            auto find_or_add_hk = [&](std::string_view owner, bool is_native) -> HotkeyModGroup& {
                const std::string key = owner.empty() ? std::string("unknown") : std::string(owner);
                for (auto& g : groups) {
                    if (g.owner == key && g.is_native == is_native) return g;
                }
                groups.push_back({key, key, is_native, false, {}});
                return groups.back();
            };
            for (const auto& sr : a.model.script_rows) {
                auto& g = find_or_add_hk(sr.folder, false);
                if (!sr.name.empty()) g.name = sr.name;
            }
            for (const auto& sp : a.model.script_panels) {
                auto& g = find_or_add_hk(sp.owner, false);
                g.has_panels = true;
                const uint32_t wc = (std::min)(sp.widget_count, uint32_t(BSX_LUA_UI_V6_MAX_WIDGETS));
                for (uint32_t wi = 0; wi < wc; ++wi) {
                    const auto& w = sp.widgets[wi];
                    if (w.kind == BSX_LUA_UI_HOTKEY) {
                        g.widgets.push_back({false, sp.panel_id, w.widget_id, safe_label(w.label), safe_label(w.text_value)});
                    }
                }
            }
            for (const auto& np : a.model.native_panels) {
                auto& g = find_or_add_hk(np.owner, true);
                g.has_panels = true;
                for (const auto& w : np.widgets) {
                    if (to_retained_kind(w.kind, true) == RetainedKind::Hotkey) {
                        g.widgets.push_back({true, np.panel_id, w.widget_id, safe_label(w.label), safe_label(w.text_value)});
                    }
                }
            }
            for (const auto& [owner, hk] : a.mod_hotkeys) {
                if (!owner.empty() && !hk.empty()) (void)find_or_add_hk(owner, false);
            }

            // Build global normalized chord -> list of binding descriptions for live conflict detection.
            std::map<std::string, std::vector<std::string>> chord_map;
            auto register_chord = [&](std::string_view raw, const std::string& desc) {
                const std::string nk = normalize_hotkey_key(raw);
                if (!nk.empty()) chord_map[nk].push_back(desc);
            };
            const std::string hub_tk = toggle_key_name(a.config.toggle_key);
            register_chord(hub_tk, tr(lang, StrId::HotkeysSectionCore));
            for (const auto& g : groups) {
                const auto it = a.mod_hotkeys.find(g.owner);
                if (it != a.mod_hotkeys.end() && !it->second.empty()) {
                    register_chord(it->second, safe_label(g.name) + " (" + tr(lang, StrId::HotkeysOpenMod) + ")");
                }
                for (const auto& w : g.widgets) {
                    if (!w.value.empty()) {
                        register_chord(w.value, safe_label(g.name) + ": " + w.label);
                    }
                }
            }
            size_t conflict_chords = 0;
            for (const auto& [k, owners] : chord_map) {
                if (owners.size() > 1) ++conflict_chords;
            }
            auto draw_conflict_badge = [&](std::string_view raw, const std::string& self_desc) {
                const std::string nk = normalize_hotkey_key(raw);
                if (nk.empty()) return;
                const auto it = chord_map.find(nk);
                if (it == chord_map.end() || it->second.size() <= 1) return;
                std::string others;
                for (const auto& o : it->second) {
                    if (o == self_desc) continue;
                    if (!others.empty()) others += ", ";
                    others += o;
                }
                if (others.empty()) others = self_desc;
                if (ui.same_line) ui.same_line();
                colored(tr(lang, StrId::HotkeysConflictBadge), c_warn);
                hover_tip(tr_fmt(lang, StrId::HotkeysConflictTip, {{"others", others}}));
            };

            ui.push_id(200600);
            if (ui.set_next_item_width) ui.set_next_item_width(std::round(240.0f * ui_s));
            if (ui.input_text_live || ui.input_text) {
                rec_setting_key = "__hotkeys_filter";
                const std::string flt_lbl = with_id(tr(lang, StrId::HotkeysFilter), "hk_flt");
                if (ui.input_text_live) (void)ui.input_text_live(flt_lbl.c_str(), a.hotkeys_filter, sizeof a.hotkeys_filter);
                else (void)ui.input_text(flt_lbl.c_str(), a.hotkeys_filter, sizeof a.hotkeys_filter);
                rec_setting_key.clear();
            }
            if (a.hotkeys_filter[0] != 0) {
                if (ui.same_line) ui.same_line();
                const std::string clr_lbl = with_id(tr(lang, StrId::ModsSearchClear), "hk_flt_clear");
                (void)cmd_button(clr_lbl.c_str(), "@hotkeys_filter_clear");
            }
            if (ui.same_line) ui.same_line();
            if (conflict_chords > 0) {
                const std::string cs = std::to_string(conflict_chords);
                colored(tr_fmt(lang, StrId::HotkeysConflictCount, {{"count", cs}}).c_str(), c_warn);
            } else {
                colored(tr(lang, StrId::HotkeysNoConflicts), c_ok);
            }
            if (!a.toggle_key_notice.empty()) colored(a.toggle_key_notice.c_str(), c_warn);
            if (!a.mod_hotkey_notice.empty()) colored(a.mod_hotkey_notice.c_str(), c_warn);
            ui.separator();

            colored(tr(lang, StrId::HotkeysSectionCore), c_accent);
            const bool cap_toggle = a.capturing_hotkey && a.capture_is_overlay_toggle;
            const std::string tkey_val = cap_toggle ? std::string(tr(lang, StrId::OverlayTogglePress)) : hub_tk;
            const std::string tlabel = tr_fmt(lang, StrId::OverlayToggleKey, {{"key", tkey_val}}) + "##hk_rebind_toggle";
            const bool cap_t_p = push_btn_accent(cap_toggle);
            (void)cmd_button(tlabel.c_str(), "@rebind_toggle");
            pop_btn_accent(cap_t_p);
            draw_conflict_badge(hub_tk, tr(lang, StrId::HotkeysSectionCore));
            ui.separator();

            colored(tr(lang, StrId::HotkeysSectionMods), c_accent);
            const std::string_view flt(a.hotkeys_filter);
            std::vector<HotkeyModGroup*> ordered;
            for (auto& g : groups) {
                if (a.favorite_mods.count(g.owner) > 0) ordered.push_back(&g);
            }
            for (auto& g : groups) {
                if (a.favorite_mods.count(g.owner) == 0) ordered.push_back(&g);
            }
            size_t shown_mods = 0;
            for (size_t gi = 0; gi < ordered.size(); ++gi) {
                const auto* g = ordered[gi];
                const auto mhk_it = a.mod_hotkeys.find(g->owner);
                const std::string mhk = (mhk_it != a.mod_hotkeys.end()) ? mhk_it->second : std::string();
                if (!flt.empty()) {
                    bool hit = contains_ci(g->owner, flt) || contains_ci(g->name, flt) || contains_ci(mhk, flt);
                    for (const auto& w : g->widgets) {
                        hit |= contains_ci(w.label, flt) || contains_ci(w.value, flt);
                    }
                    if (!hit) continue;
                }
                ++shown_mods;
                ui.push_id(static_cast<int>(0x260000 + gi));
                const bool is_solo = a.solo_owners.count(g->owner) > 0;
                const bool is_open_solo = a.open_solo_owners.count(g->owner) > 0;
                const std::string mod_hdr = (a.favorite_mods.count(g->owner) ? "* " : "") + safe_label(g->name);
                colored(mod_hdr.c_str(), g->is_native ? c_native : c_accent);
                if (g->has_panels || is_solo) {
                    if (ui.same_line) ui.same_line();
                    const std::string mode_lbl = with_id(
                        tr(lang, is_solo ? StrId::ModsModeSolo : StrId::ModsModeHub), "hk_mode");
                    const bool mp = push_btn_accent(is_solo);
                    (void)cmd_button(mode_lbl.c_str(), ("@solo_mode:" + g->owner).c_str());
                    pop_btn_accent(mp);
                    hover_tip(tr(lang, StrId::ModsModeTip));
                    if (is_solo) {
                        if (ui.same_line) ui.same_line();
                        const std::string olbl = with_id(
                            tr(lang, is_open_solo ? StrId::ModsCloseSolo : StrId::ModsOpenSolo), "hk_solo_open");
                        (void)cmd_button(olbl.c_str(), ("@solo_toggle:" + g->owner).c_str());
                    }
                }
                // Row 1: Toggle Mod Window hotkey
                {
                    const bool cap_this = a.capturing_hotkey && a.capture_mod_hotkey_owner == g->owner;
                    const std::string cur_v = cap_this
                        ? std::string(tr(lang, StrId::WidgetHotkeyPress))
                        : (mhk.empty() ? std::string(tr(lang, StrId::WidgetHotkeyNone)) : mhk);
                    const std::string btn_lbl = std::string("  ") + tr(lang, StrId::HotkeysOpenMod) + ": [" + cur_v + "]##hk_win_btn";
                    const bool cp = push_btn_accent(cap_this);
                    (void)cmd_button(btn_lbl.c_str(), ("@rebind_mod_hk:" + g->owner).c_str());
                    pop_btn_accent(cp);
                    if (!mhk.empty()) {
                        if (ui.same_line) ui.same_line();
                        const std::string clbl = with_id(tr(lang, StrId::ModsSearchClear), "hk_win_clr");
                        (void)cmd_button(clbl.c_str(), ("@clear_mod_hk:" + g->owner).c_str());
                    }
                    draw_conflict_badge(mhk, safe_label(g->name) + " (" + tr(lang, StrId::HotkeysOpenMod) + ")");
                }
                // Rows 2..N: All panel hotkey widgets exposed by this mod
                for (size_t wi = 0; wi < g->widgets.size(); ++wi) {
                    const auto& w = g->widgets[wi];
                    ui.push_id(static_cast<int>(0x1000 + wi));
                    const bool active_cap = a.capturing_hotkey && !a.capture_is_overlay_toggle &&
                        a.capture_mod_hotkey_owner.empty() && a.capture_is_native == w.is_native &&
                        a.capture_panel_id == w.panel_id && a.capture_widget_id == w.widget_id;
                    const std::string cur_v = active_cap
                        ? std::string(tr(lang, StrId::WidgetHotkeyPress))
                        : (w.value.empty() ? std::string(tr(lang, StrId::WidgetHotkeyNone)) : w.value);
                    const std::string wlbl = "  " + w.label + ": [" + cur_v + "]##hk_w";
                    const bool cp = push_btn_accent(active_cap);
                    rec_panel_id = w.panel_id;
                    rec_widget_id = w.widget_id;
                    rec_is_native = w.is_native;
                    rec_is_hotkey = true;
                    const bool clicked = ui.button(wlbl.c_str());
                    rec_is_hotkey = false;
                    rec_panel_id = 0;
                    rec_widget_id = 0;
                    rec_is_native = false;
                    pop_btn_accent(cp);
                    if (clicked && !recording) {
                        start_widget_hotkey_capture(a, w.is_native, w.panel_id, w.widget_id);
                    }
                    draw_conflict_badge(w.value, safe_label(g->name) + ": " + w.label);
                    ui.pop_id();
                }
                ui.separator();
                ui.pop_id();
            }
            if (shown_mods == 0) {
                colored(tr(lang, StrId::HotkeysNoneMatch), c_muted);
            }
            ui.pop_id();
        };
        if (structured) {
            if (ui.begin_child("##hotkeys_scroll", 0.0f, 0.0f, false)) {
                draw_hotkeys_body();
            }
            ui.end_child();
        } else {
            draw_hotkeys_body();
        }
    }

    if (show_settings) {
        if (structured) {
            if (ui.begin_child("##settings_scroll", 0.0f, 0.0f, false)) {
                draw_overlay_settings();
            }
            ui.end_child();
        } else {
            draw_overlay_settings();
        }
    }

    auto draw_console_body = [&]() {
        ui.push_id(200001);
        if (structured) colored(tr(lang, StrId::ConsoleHelp), c_muted);
        else ui.text(tr(lang, StrId::ConsoleHelp));
        if (!a.console_notice.empty()) colored(a.console_notice.c_str(), c_warn);
        const auto console_shown = filter_console_text(a.model.output, a.console_clear_anchor, lang);
        if (structured) {
            if (ui.begin_child("##console_scroll", 0.0f, -38.0f, true)) {
                ui.text(console_shown.c_str());
            }
            ui.end_child();
        } else {
            ui.text(console_shown.c_str());
        }
        if (a.model.console_available) {
            if (structured && ui.set_next_item_width) ui.set_next_item_width(-130.0f);
            const bool enter = ui.console_input
                ? ui.console_input(a.input, sizeof a.input, console_history_callback, &a)
                : ui.input(a.input, sizeof a.input);
            if (structured && ui.same_line) ui.same_line();
            const std::string run_lbl = with_id(tr(lang, StrId::ConsoleRun), "console_run");
            if ((ui.button(run_lbl.c_str()) || enter) && a.input[0] && a.pending.empty()) {
                push_console_history(a, a.input);
                a.pending = a.input; a.input[0] = 0;
            }
            if (ui.same_line) ui.same_line();
            const std::string clr_lbl = with_id(tr(lang, StrId::ConsoleClear), "console_clear");
            (void)cmd_button(clr_lbl.c_str(), "@console_clear");
        } else ui.text(tr(lang, StrId::ConsoleInstallLua));
        ui.pop_id();
    };

    auto draw_log_body = [&]() {
        if (structured) ui.push_id(200400);
        nav_button(tr(lang, StrId::LogFilterAll), "log_flt_all", "@filter:0", a.log_filter == 0);
        if (ui.same_line) ui.same_line();
        nav_button(tr(lang, StrId::LogFilterWarnErr), "log_flt_warn", "@filter:1", a.log_filter == 1);
        if (ui.same_line) ui.same_line();
        nav_button(tr(lang, StrId::LogFilterLua), "log_flt_lua", "@filter:2", a.log_filter == 2);
        if (ui.same_line) ui.same_line();
        const std::string clr_lbl = with_id(tr(lang, StrId::LogClear), "log_clear");
        (void)cmd_button(clr_lbl.c_str(), "@log_clear");
        const auto shown = filter_log_text(a.model.log, a.log_filter, a.log_clear_anchor, lang);
        if (structured) {
            if (ui.begin_child("##log_scroll", 0.0f, 0.0f, true)) {
                ui.text(shown.c_str());
            }
            ui.end_child();
            ui.pop_id();
        } else {
            ui.text(shown.c_str());
        }
    };

    if (show_status) {
        if (structured) {
            const int cur_sub = tools_mode ? a.selected_tools_subtab : a.selected_status_subtab;
            ui.push_id(200210);
            if (tools_mode) {
                nav_button(tr(lang, StrId::StatusSubtabScripts), "tools_scripts", "@tools_tab:0", cur_sub == 0);
                if (ui.same_line) ui.same_line();
                nav_button(tr(lang, StrId::StatusSubtabPlugins), "tools_plugins", "@tools_tab:1", cur_sub == 1);
                if (ui.same_line) ui.same_line();
                nav_button(tr(lang, StrId::StatusSubtabConflicts), "tools_conflicts", "@tools_tab:2", cur_sub == 2);
                if (ui.same_line) ui.same_line();
                nav_button(tr(lang, StrId::NavConsole), "tools_console", "@tools_tab:3", cur_sub == 3);
                if (ui.same_line) ui.same_line();
                nav_button(tr(lang, StrId::NavLog), "tools_log", "@tools_tab:4", cur_sub == 4);
                if (ui.same_line) ui.same_line();
                nav_button(tr(lang, StrId::NavAll), "tools_all", "@tools_tab:5", cur_sub == 5);
            } else {
                nav_button(tr(lang, StrId::StatusSubtabScripts), "st_scripts", "@status_tab:0", cur_sub == 0);
                if (ui.same_line) ui.same_line();
                nav_button(tr(lang, StrId::StatusSubtabPlugins), "st_plugins", "@status_tab:1", cur_sub == 1);
                if (ui.same_line) ui.same_line();
                nav_button(tr(lang, StrId::StatusSubtabConflicts), "st_conflicts", "@status_tab:2", cur_sub == 2);
            }
            ui.pop_id();
            ui.separator();

            const bool use_status_scroll = !all_mode;
            const bool status_body_open = !use_status_scroll || ui.begin_child("##status_scroll", 0.0f, 0.0f, false);
            if (status_body_open) {
                if (cur_sub == 0 || (tools_mode && cur_sub == 5)) {
                    if (a.model.console_available) {
                        const std::string rel_lbl = with_id(tr(lang, StrId::ModsReloadAll), "st_reload_all");
                        (void)cmd_button(rel_lbl.c_str(), ":reload-all");
                        ui.separator();
                    }
                    if (a.model.script_rows.empty()) {
                        ui.text(a.model.scripts.c_str());
                    } else if (ui.begin_table && ui.table_setup_column && ui.table_headers_row &&
                               ui.table_next_row && ui.table_next_column && ui.end_table) {
                        if (ui.begin_table("##scripts_tbl", 3)) {
                            ui.table_setup_column(tr(lang, StrId::StatusColScript));
                            ui.table_setup_column(tr(lang, StrId::StatusColState));
                            ui.table_setup_column(tr(lang, StrId::StatusColActions));
                            ui.table_headers_row();
                            for (size_t i = 0; i < a.model.script_rows.size(); ++i) {
                                const auto& row = a.model.script_rows[i];
                                ui.push_id(static_cast<int>(100000 + i));
                                ui.table_next_row();
                                if (ui.table_next_column()) {
                                    const std::string nm = safe_label(row.name) + " [" + safe_label(row.folder) + "]";
                                    ui.text(nm.c_str());
                                }
                                if (ui.table_next_column()) {
                                    const float* col = !row.is_on ? c_err : (row.is_paused ? c_warn : c_ok);
                                    colored(safe_label(row.state).c_str(), col);
                                }
                                if (ui.table_next_column() && a.model.console_available) {
                                    const std::string rcmd = ":reload " + row.folder;
                                    const std::string rlbl = with_id(tr(lang, StrId::ModsReload), "row_reload");
                                    (void)cmd_button(rlbl.c_str(), rcmd.c_str());
                                    if (row.is_on) {
                                        if (ui.same_line) ui.same_line();
                                        const std::string pcmd = std::string(row.is_paused ? ":resume " : ":pause ") + row.folder;
                                        const std::string plbl = with_id(tr(lang, row.is_paused ? StrId::ModsResume : StrId::ModsPause), "row_pause");
                                        (void)cmd_button(plbl.c_str(), pcmd.c_str());
                                    }
                                    if (a.model.settings_available) {
                                        if (ui.same_line) ui.same_line();
                                        const std::string scmd = "@settings:" + row.folder;
                                        const std::string slbl = with_id(tr(lang, a.settings_folder == row.folder ? StrId::StatusIniBtnOpen : StrId::StatusIniBtn), "row_ini");
                                        (void)cmd_button(slbl.c_str(), scmd.c_str());
                                    }
                                }
                                ui.pop_id();
                            }
                            ui.end_table();
                        }
                    } else {
                        for (size_t i = 0; i < a.model.script_rows.size(); ++i) {
                            const auto& row = a.model.script_rows[i];
                            ui.push_id(static_cast<int>(100000 + i));
                            const std::string line = "[" + safe_label(row.folder) + "] " + safe_label(row.name) + ": " + safe_label(row.state);
                            ui.text(line.c_str());
                            ui.pop_id();
                        }
                    }
                    draw_settings_editor();
                } else if (cur_sub == 1) {
                    if (ui.begin_table && ui.table_setup_column && ui.table_headers_row &&
                        ui.table_next_row && ui.table_next_column && ui.end_table) {
                        if (ui.begin_table("##plugins_tbl", 4)) {
                            ui.table_setup_column(tr(lang, StrId::StatusColPlugin));
                            ui.table_setup_column(tr(lang, StrId::StatusColVersion));
                            ui.table_setup_column(tr(lang, StrId::StatusColState));
                            ui.table_setup_column(tr(lang, StrId::StatusColDetails));
                            ui.table_headers_row();
                            for (size_t i = 0; i < a.model.plugins.size(); ++i) {
                                const auto& p = a.model.plugins[i];
                                ui.push_id(static_cast<int>(110000 + i));
                                ui.table_next_row();
                                if (ui.table_next_column()) ui.text(p.name.c_str());
                                if (ui.table_next_column()) ui.text(p.version.c_str());
                                if (ui.table_next_column()) colored(p.state.c_str(), p.state == "on" ? c_ok : c_err);
                                if (ui.table_next_column()) {
                                    std::string det = p.status;
                                    if (!p.reason.empty()) det = det.empty() ? p.reason : (p.reason + " | " + det);
                                    ui.text(det.c_str());
                                }
                                ui.pop_id();
                            }
                            ui.end_table();
                        }
                    }
                } else if (cur_sub == 2) {
                    draw_conflicts_panel();
                } else if (tools_mode && cur_sub == 3) {
                    draw_console_body();
                } else if (tools_mode && cur_sub == 4) {
                    draw_log_body();
                }
            }
            if (use_status_scroll) ui.end_child();
        } else {
            if (named_header(tr(lang, StrId::StatusHdrPlugins), "hdr_plugins")) for (const auto& p : a.model.plugins) {
                const auto title = p.name + " " + p.version + " - " + p.state;
                ui.text(title.c_str());
                if (!p.reason.empty()) ui.text(p.reason.c_str());
                if (!p.status.empty()) ui.text(p.status.c_str());
                ui.separator();
            }
            if (named_header(tr(lang, StrId::StatusHdrLuaScripts), "hdr_scripts")) {
                if (a.model.console_available) {
                    const std::string rel_lbl = with_id(tr(lang, StrId::ModsReloadAll), "leg_reload_all");
                    (void)cmd_button(rel_lbl.c_str(), ":reload-all");
                }
                if (a.model.script_rows.empty()) {
                    ui.text(a.model.scripts.c_str());
                } else {
                    for (size_t i = 0; i < a.model.script_rows.size(); ++i) {
                        const auto& row = a.model.script_rows[i];
                        ui.push_id(static_cast<int>(100000 + i));
                        const std::string line = "[" + safe_label(row.folder) + "] " + safe_label(row.name) + ": " + safe_label(row.state);
                        ui.text(line.c_str());
                        if (a.model.console_available) {
                            if (ui.same_line) ui.same_line();
                            const std::string rcmd = ":reload " + row.folder;
                            const std::string rlbl = with_id(tr(lang, StrId::ModsReload), "row_reload");
                            (void)cmd_button(rlbl.c_str(), rcmd.c_str());
                            if (row.is_on) {
                                if (ui.same_line) ui.same_line();
                                const std::string pcmd = std::string(row.is_paused ? ":resume " : ":pause ") + row.folder;
                                const std::string plbl = with_id(tr(lang, row.is_paused ? StrId::ModsResume : StrId::ModsPause), "row_pause");
                                (void)cmd_button(plbl.c_str(), pcmd.c_str());
                            }
                            if (a.model.settings_available) {
                                if (ui.same_line) ui.same_line();
                                const std::string scmd = "@settings:" + row.folder;
                                const std::string slbl = with_id(tr(lang, a.settings_folder == row.folder ? StrId::StatusIniBtnOpen : StrId::StatusIniBtn), "row_ini");
                                (void)cmd_button(slbl.c_str(), scmd.c_str());
                            }
                        }
                        ui.pop_id();
                    }
                    draw_settings_editor();
                }
            }
            if (named_header(tr(lang, StrId::StatusHdrConflicts), "hdr_conflicts")) {
                draw_conflicts_panel();
            }
            if (tools_mode) {
                if (named_header(tr(lang, StrId::ConsoleHdr), "hdr_console")) draw_console_body();
                if (named_header(tr(lang, StrId::LogHdr), "hdr_log")) draw_log_body();
            }
        }
    }

    if (all_mode) {
        for (auto& panel : a.model.script_panels) {
            draw_retained_panel(a, ui, panel.panel_id, panel.title, panel.owner,
                                panel.widgets, panel.widget_count, uint32_t(BSX_LUA_UI_V6_MAX_WIDGETS), false, &panel);
        }
        for (auto& panel : a.model.native_panels) {
            draw_retained_panel(a, ui, panel.panel_id, panel.title, panel.owner,
                                panel.widgets.data(), static_cast<uint32_t>(panel.widgets.size()),
                                uint32_t(BSX_OVERLAY_UI_MAX_WIDGETS), true);
        }
        if (recording) recording->ui_commands.push_back({UiCommand::reset_header, {}});
    }

    if (show_console && (structured || named_header(tr(lang, StrId::ConsoleHdr), "hdr_console"))) {
        draw_console_body();
    }

    if (show_log && (structured || named_header(tr(lang, StrId::LogHdr), "hdr_log"))) {
        draw_log_body();
    }

    if (!show_settings) {
        if (structured) colored(a.model.versions.c_str(), c_muted);
        else ui.text(a.model.versions.c_str());
    }
}
void draw_hud_panels_v2(App& a, const WidgetsV1& ui,
                        bool (*begin_window)(const HudWindowSpec&, float* out_x, float* out_y, float* out_w, float* out_h),
                        void (*end_window)()) {
    if (!begin_window || !end_window) return;
    const bool overlay_open = a.open.load(std::memory_order_relaxed);
    if (!overlay_open) {
        poll_active_hotkey_capture(a, ui);
    }
    const bool interactive = a.is_interactive();
    const size_t lang = a.locale.display_index;
    const float ui_s = std::clamp(a.current_ui_scale, 0.85f, 2.0f);
    const float popout_alpha = interactive
        ? (static_cast<float>(std::clamp(a.config.overlay_alpha, 50, 100)) / 100.0f)
        : (static_cast<float>(std::clamp(a.config.pinned_alpha, 20, 100)) / 100.0f);
    rec_panel_id = 0; rec_widget_id = 0; rec_is_native = false;
    rec_expand_key.clear(); rec_button_cmd.clear(); rec_setting_key.clear(); rec_items_nul.clear();
    auto push_title_tint = [&](const bsx_lua_ui_panel_v6& panel) -> bool {
        if (!ui.push_style_color || !ui.pop_style_color) return false;
        if (panel.theme_mask & BSX_LUA_UI_THEME_TITLE_BG) {
            ui.push_style_color(BSX_LUA_UI_COLOR_TITLE_BG_ACTIVE, panel.theme_title_bg);
            return true;
        }
        if (panel.theme_mask & BSX_LUA_UI_THEME_HEADER) {
            ui.push_style_color(BSX_LUA_UI_COLOR_TITLE_BG_ACTIVE, panel.theme_header);
            return true;
        }
        if (panel.theme_mask & BSX_LUA_UI_THEME_ACCENT) {
            const float title_col[4]{
                0.06f + 0.36f * panel.theme_accent[0],
                0.06f + 0.36f * panel.theme_accent[1],
                0.06f + 0.36f * panel.theme_accent[2],
                1.0f
            };
            ui.push_style_color(BSX_LUA_UI_COLOR_TITLE_BG_ACTIVE, title_col);
            return true;
        }
        return false;
    };
    auto is_owner_paused = [&](std::string_view owner) -> bool {
        for (const auto& sr : a.model.script_rows) {
            if (sr.folder == owner) return sr.is_paused;
        }
        return false;
    };
    size_t popout_idx = 0;
    for (auto& panel : a.model.script_panels) {
        HudPanelConfig cfg{};
        const bool is_native_hud = panel_hud_config(panel, cfg);
        if (is_native_hud && cfg.hide_when_closed && !overlay_open) continue;
        float alpha = cfg.alpha, x = cfg.x, y = cfg.y;
        const bool is_popout = !is_native_hud && a.popout_owners.count(panel.owner) > 0 && a.solo_owners.count(panel.owner) == 0;
        if (!is_native_hud && !is_popout) continue;
        if (is_popout) {
            alpha = popout_alpha;
            x = 28.0f + static_cast<float>((popout_idx % 6) * 28);
            y = 28.0f + static_cast<float>((popout_idx % 6) * 28);
            ++popout_idx;
        }
        // Keep the initial HUD storage key stable for this panel_id across live title translations.
        const auto pk_it = a.hud_panel_keys.emplace(panel.panel_id, hud_pos_key(panel.owner, panel.title)).first;
        const std::string& pos_key = pk_it->second;
        const auto saved_it = a.hud_positions.find(pos_key);
        if (saved_it != a.hud_positions.end()) {
            x = saved_it->second.first;
            y = saved_it->second.second;
        }
        float w = is_native_hud ? (panel.hud_width > 0.0f ? panel.hud_width : cfg.w) : 0.0f;
        float h = is_native_hud ? (panel.hud_height > 0.0f ? panel.hud_height : cfg.h) : 0.0f;
        const bool resizable = is_native_hud &&
            (((panel.hud_flags & BSX_LUA_UI_HUD_FLAG_RESIZABLE) != 0u) || (cfg.w > 0.0f || cfg.h > 0.0f));
        const bool no_title_bar = is_native_hud && (panel.hud_flags & BSX_LUA_UI_HUD_FLAG_NO_TITLE_BAR) != 0u;
        const auto sz_it = a.hud_sizes.find(pos_key);
        if (resizable && sz_it != a.hud_sizes.end()) {
            w = sz_it->second.first;
            h = sz_it->second.second;
        }
        rec_panel_id = panel.panel_id;
        rec_is_native = false;
        const std::string win_title = safe_label(panel.title) + " [" + safe_label(panel.owner) + "]##hud_" +
            std::to_string(panel.panel_id);
        ui.push_id(static_cast<int>(0x10000000u + (panel.panel_id & 0x0FFFFFFFull)));
        const bool tinted = push_title_tint(panel);
        const bool win_bg_tinted = (panel.theme_mask & BSX_LUA_UI_THEME_WINDOW_BG) && ui.push_style_color && ui.pop_style_color;
        if (win_bg_tinted) ui.push_style_color(BSX_LUA_UI_COLOR_WINDOW_BG, panel.theme_window_bg);
        HudWindowSpec spec{win_title.c_str(), alpha, x, y, w, h, interactive, resizable, no_title_bar};
        float out_x = -1.0f, out_y = -1.0f, out_w = 0.0f, out_h = 0.0f;
        if (begin_window(spec, &out_x, &out_y, &out_w, &out_h)) {
            if (is_popout && interactive) {
                const std::string dock_lbl = std::string(tr(lang, StrId::ModsDock)) + "##pop_dock";
                if (ui.button(dock_lbl.c_str())) {
                    handle_overlay_command(a, "@popout_toggle:" + std::string(panel.owner));
                }
                ui.separator();
            }
            draw_themed_lua_widgets(a, ui, panel, is_popout && is_owner_paused(panel.owner));
            if (interactive && std::isfinite(out_x) && std::isfinite(out_y) &&
                out_x >= 0.0f && out_y >= 0.0f && out_x <= 16384.0f && out_y <= 16384.0f) {
                const bool changed = saved_it == a.hud_positions.end() ||
                    std::fabs(out_x - saved_it->second.first) > 1.5f ||
                    std::fabs(out_y - saved_it->second.second) > 1.5f;
                if (changed) {
                    a.hud_positions[pos_key] = {out_x, out_y};
                    a.hud_positions_dirty = true;
                }
            }
            if (interactive && resizable && std::isfinite(out_w) && std::isfinite(out_h) &&
                out_w >= 120.0f && out_h >= 60.0f && out_w <= 16384.0f && out_h <= 16384.0f) {
                const bool sz_changed = sz_it == a.hud_sizes.end() ||
                    std::fabs(out_w - sz_it->second.first) > 1.5f ||
                    std::fabs(out_h - sz_it->second.second) > 1.5f;
                if (sz_changed) {
                    a.hud_sizes[pos_key] = {out_w, out_h};
                    a.hud_positions_dirty = true;
                }
            }
        }
        end_window();
        if (win_bg_tinted) ui.pop_style_color(1);
        if (tinted) ui.pop_style_color(1);
        ui.pop_id();
        rec_panel_id = 0;
    }
    if (!a.popout_owners.empty()) {
        for (auto& np : a.model.native_panels) {
            if (a.popout_owners.count(np.owner) == 0 || a.solo_owners.count(np.owner) > 0) continue;
            const std::string pos_key = hud_pos_key(np.owner, np.title);
            float x = 28.0f + static_cast<float>((popout_idx % 6) * 28);
            float y = 28.0f + static_cast<float>((popout_idx % 6) * 28);
            ++popout_idx;
            const auto saved_it = a.hud_positions.find(pos_key);
            if (saved_it != a.hud_positions.end()) {
                x = saved_it->second.first;
                y = saved_it->second.second;
            }
            rec_panel_id = np.panel_id;
            rec_is_native = true;
            const std::string win_title = safe_label(np.title) + " [" + safe_label(np.owner) + "]##nhud_" +
                std::to_string(np.panel_id);
            ui.push_id(static_cast<int>(0x28000000u + (np.panel_id & 0x0FFFFFFFull)));
            HudWindowSpec spec{win_title.c_str(), popout_alpha, x, y, 0.0f, 0.0f, interactive, false, false};
            float out_x = -1.0f, out_y = -1.0f, out_w = 0.0f, out_h = 0.0f;
            if (begin_window(spec, &out_x, &out_y, &out_w, &out_h)) {
                if (interactive) {
                    const std::string dock_lbl = std::string(tr(lang, StrId::ModsDock)) + "##npop_dock";
                    if (ui.button(dock_lbl.c_str())) {
                        handle_overlay_command(a, std::string("@popout_toggle:") + np.owner);
                    }
                    ui.separator();
                }
                draw_retained_widgets(a, ui, np.panel_id, np.widgets.data(),
                                      static_cast<uint32_t>(np.widgets.size()),
                                      uint32_t(BSX_OVERLAY_UI_MAX_WIDGETS), true);
                if (interactive && std::isfinite(out_x) && std::isfinite(out_y) &&
                    out_x >= 0.0f && out_y >= 0.0f && out_x <= 16384.0f && out_y <= 16384.0f) {
                    const bool changed = saved_it == a.hud_positions.end() ||
                        std::fabs(out_x - saved_it->second.first) > 1.5f ||
                        std::fabs(out_y - saved_it->second.second) > 1.5f;
                    if (changed) {
                        a.hud_positions[pos_key] = {out_x, out_y};
                        a.hud_positions_dirty = true;
                    }
                }
            }
            end_window();
            ui.pop_id();
            rec_panel_id = 0;
            rec_is_native = false;
        }
    }
    if (!a.open_solo_owners.empty()) {
        const float solo_alpha = static_cast<float>(std::clamp(a.config.overlay_alpha, 50, 100)) / 100.0f;
        const float vw = a.last_viewport_w > 64.0f ? a.last_viewport_w : 1920.0f;
        const float vh = a.last_viewport_h > 64.0f ? a.last_viewport_h : 1080.0f;
        std::vector<std::string> owners_snapshot(a.open_solo_owners.begin(), a.open_solo_owners.end());
        std::vector<std::string> to_close;
        int slot_idx = 0;
        for (const auto& owner : owners_snapshot) {
            std::vector<bsx_lua_ui_panel_v6*> lua_ps;
            std::vector<NativeUiPanel*> nat_ps;
            for (auto& sp : a.model.script_panels) {
                if (sp.owner != owner) continue;
                float ha = 0.0f, hx = 0.0f, hy = 0.0f;
                if (!panel_is_hud(sp, ha, hx, hy)) lua_ps.push_back(&sp);
            }
            for (auto& np : a.model.native_panels) {
                if (np.owner == owner) nat_ps.push_back(&np);
            }
            std::string disp_name = owner;
            for (const auto& sr : a.model.script_rows) {
                if (sr.folder == owner && !sr.name.empty()) { disp_name = sr.name; break; }
            }
            if (disp_name == owner && !lua_ps.empty() && lua_ps.front()->title[0]) {
                disp_name = lua_ps.front()->title;
            } else if (disp_name == owner && !nat_ps.empty() && nat_ps.front()->title[0]) {
                disp_name = nat_ps.front()->title;
            }
            const std::string pos_key = "solo_" + hud_pos_key(owner, "drawer");
            const float margin = std::round(24.0f * ui_s);
            float w = (std::min)(std::round(440.0f * ui_s), (std::max)((std::min)(320.0f, vw), vw * 0.40f));
            float h = (std::min)((std::max)(std::round(460.0f * ui_s), vh * 0.78f), (std::max)(240.0f, vh - margin * 2.0f));
            const float stagger = static_cast<float>((slot_idx % 4) * 32) * ui_s;
            float x = std::clamp(vw - w - margin - stagger, 0.0f, (std::max)(0.0f, vw - w));
            float y = std::clamp((vh - h) * 0.5f, 0.0f, (std::max)(0.0f, vh - h));
            ++slot_idx;

            const auto saved_it = a.hud_positions.find(pos_key);
            if (saved_it != a.hud_positions.end()) {
                x = saved_it->second.first;
                y = saved_it->second.second;
            }
            const auto sz_it = a.hud_sizes.find(pos_key);
            if (sz_it != a.hud_sizes.end()) {
                w = sz_it->second.first;
                h = sz_it->second.second;
            }
            const std::string win_title = safe_label(disp_name) + "###solo_" + owner;
            ui.push_id(static_cast<int>(0x30000000u + (std::hash<std::string>{}(owner) & 0x0FFFFFFFu)));
            bool tinted = false;
            bool win_bg_tinted = false;
            if (!lua_ps.empty()) {
                tinted = push_title_tint(*lua_ps.front());
                win_bg_tinted = (lua_ps.front()->theme_mask & BSX_LUA_UI_THEME_WINDOW_BG) &&
                    ui.push_style_color && ui.pop_style_color;
                if (win_bg_tinted) ui.push_style_color(BSX_LUA_UI_COLOR_WINDOW_BG, lua_ps.front()->theme_window_bg);
            }
            bool open_flag = true;
            HudWindowSpec spec{win_title.c_str(), solo_alpha, x, y, w, h, true, true, false, &open_flag};
            float out_x = -1.0f, out_y = -1.0f, out_w = 0.0f, out_h = 0.0f;
            if (begin_window(spec, &out_x, &out_y, &out_w, &out_h)) {
                const std::string hub_lbl = std::string(tr(lang, StrId::ModsMoveToHub)) + "##solo_to_hub";
                if (ui.button(hub_lbl.c_str())) {
                    handle_overlay_command(a, "@solo_mode:" + owner);
                }
                if (ui.same_line) ui.same_line();
                const bool cap_this = a.capturing_hotkey && a.capture_mod_hotkey_owner == owner;
                const auto hk_it = a.mod_hotkeys.find(owner);
                const std::string hk_val = cap_this
                    ? std::string(tr(lang, StrId::WidgetHotkeyPress))
                    : ((hk_it != a.mod_hotkeys.end() && !hk_it->second.empty())
                        ? hk_it->second
                        : std::string(tr(lang, StrId::WidgetHotkeyNone)));
                const std::string hk_lbl = tr_fmt(lang, StrId::ModsWindowHotkey, {{"key", hk_val}}) + "##solo_hk";
                if (ui.button(hk_lbl.c_str())) {
                    handle_overlay_command(a, "@rebind_mod_hk:" + owner);
                }
                if (ui.same_line) ui.same_line();
                const std::string cls_lbl = std::string(tr(lang, StrId::ModsCloseSolo)) + "##solo_cls";
                if (ui.button(cls_lbl.c_str())) {
                    open_flag = false;
                }
                ui.separator();

                const size_t pc = lua_ps.size() + nat_ps.size();
                const bool paused_lua = is_owner_paused(owner);
                if (pc == 0) {
                    ui.text(tr(lang, StrId::ModsNoUiPanels));
                } else if (pc == 1 || !ui.begin_tab_bar || !ui.begin_tab_item || !ui.end_tab_item || !ui.end_tab_bar) {
                    for (auto* lp : lua_ps) {
                        rec_panel_id = lp->panel_id; rec_is_native = false;
                        ui.push_id(static_cast<int>(lp->panel_id & 0x7FFFFFFFull));
                        draw_themed_lua_widgets(a, ui, *lp, paused_lua);
                        ui.pop_id();
                        rec_panel_id = 0; rec_widget_id = 0;
                    }
                    for (auto* np : nat_ps) {
                        rec_panel_id = np->panel_id; rec_is_native = true;
                        ui.push_id(static_cast<int>(0x20000000u + (np->panel_id & 0x0FFFFFFFull)));
                        draw_retained_widgets(a, ui, np->panel_id, np->widgets.data(),
                                              static_cast<uint32_t>(np->widgets.size()),
                                              uint32_t(BSX_OVERLAY_UI_MAX_WIDGETS), true);
                        ui.pop_id();
                        rec_panel_id = 0; rec_widget_id = 0; rec_is_native = false;
                    }
                } else {
                    const std::string tbar_id = "##solo_tabs_" + owner;
                    if (ui.begin_tab_bar(tbar_id.c_str())) {
                        for (auto* lp : lua_ps) {
                            const std::string tlbl = safe_label(lp->title) + "##sp_" + std::to_string(lp->panel_id);
                            if (ui.begin_tab_item(tlbl.c_str())) {
                                rec_panel_id = lp->panel_id; rec_is_native = false;
                                ui.push_id(static_cast<int>(lp->panel_id & 0x7FFFFFFFull));
                                draw_themed_lua_widgets(a, ui, *lp, paused_lua);
                                ui.pop_id();
                                rec_panel_id = 0; rec_widget_id = 0;
                                ui.end_tab_item();
                            }
                        }
                        for (auto* np : nat_ps) {
                            const std::string tlbl = safe_label(np->title) + "##snp_" + std::to_string(np->panel_id);
                            if (ui.begin_tab_item(tlbl.c_str())) {
                                rec_panel_id = np->panel_id; rec_is_native = true;
                                ui.push_id(static_cast<int>(0x20000000u + (np->panel_id & 0x0FFFFFFFull)));
                                draw_retained_widgets(a, ui, np->panel_id, np->widgets.data(),
                                                      static_cast<uint32_t>(np->widgets.size()),
                                                      uint32_t(BSX_OVERLAY_UI_MAX_WIDGETS), true);
                                ui.pop_id();
                                rec_panel_id = 0; rec_widget_id = 0; rec_is_native = false;
                                ui.end_tab_item();
                            }
                        }
                        ui.end_tab_bar();
                    }
                }
                ui.separator();
                const std::string ftr = (hk_it != a.mod_hotkeys.end() && !hk_it->second.empty())
                    ? tr_fmt(lang, StrId::ModsSoloFooter, {{"key", hk_it->second}})
                    : std::string(tr(lang, StrId::TopEscHint));
                if (ui.colored_text) {
                    static constexpr float c_ftr[4]{0.60f, 0.62f, 0.66f, 1.0f};
                    ui.colored_text(ftr.c_str(), c_ftr);
                } else {
                    ui.text(ftr.c_str());
                }

                if (std::isfinite(out_x) && std::isfinite(out_y) &&
                    out_x >= 0.0f && out_y >= 0.0f && out_x <= 16384.0f && out_y <= 16384.0f) {
                    const bool changed = saved_it == a.hud_positions.end() ||
                        std::fabs(out_x - saved_it->second.first) > 1.5f ||
                        std::fabs(out_y - saved_it->second.second) > 1.5f;
                    if (changed) {
                        a.hud_positions[pos_key] = {out_x, out_y};
                        a.hud_positions_dirty = true;
                    }
                }
                if (std::isfinite(out_w) && std::isfinite(out_h) &&
                    out_w >= 240.0f && out_h >= 180.0f && out_w <= 16384.0f && out_h <= 16384.0f) {
                    const bool sz_changed = sz_it == a.hud_sizes.end() ||
                        std::fabs(out_w - sz_it->second.first) > 1.5f ||
                        std::fabs(out_h - sz_it->second.second) > 1.5f;
                    if (sz_changed) {
                        a.hud_sizes[pos_key] = {out_w, out_h};
                        a.hud_positions_dirty = true;
                    }
                }
            }
            end_window();
            if (win_bg_tinted) ui.pop_style_color(1);
            if (tinted) ui.pop_style_color(1);
            ui.pop_id();
            rec_panel_id = 0;
            rec_is_native = false;
            if (!open_flag) to_close.push_back(owner);
        }
        if (!to_close.empty()) {
            for (const auto& o : to_close) a.open_solo_owners.erase(o);
            a.sync_surface_flags();
            a.clear_input.store(true, std::memory_order_relaxed);
        }
    }
}
void draw_hud_panels(App& a, const WidgetsV1& ui,
                     bool (*begin_window)(const char* title, float alpha, float x, float y, bool interactive, float* out_x, float* out_y),
                     void (*end_window)()) {
    if (!begin_window || !end_window) return;
    thread_local bool (*tl_begin)(const char*, float, float, float, bool, float*, float*) = nullptr;
    auto* prev = tl_begin;
    tl_begin = begin_window;
    draw_hud_panels_v2(a, ui,
        [](const HudWindowSpec& spec, float* ox, float* oy, float*, float*) -> bool {
            return tl_begin && tl_begin(spec.title, spec.alpha, spec.x, spec.y, spec.interactive, ox, oy);
        },
        end_window);
    tl_begin = prev;
}
void draw_hud_panels(App& a, const WidgetsV1& ui,
                     bool (*begin_window)(const char* title, float alpha, float x, float y, float w, float h, bool interactive, float* out_x, float* out_y),
                     void (*end_window)()) {
    if (!begin_window || !end_window) return;
    thread_local bool (*tl_begin_wh)(const char*, float, float, float, float, float, bool, float*, float*) = nullptr;
    auto* prev = tl_begin_wh;
    tl_begin_wh = begin_window;
    draw_hud_panels_v2(a, ui,
        [](const HudWindowSpec& spec, float* ox, float* oy, float*, float*) -> bool {
            return tl_begin_wh && tl_begin_wh(spec.title, spec.alpha, spec.x, spec.y, spec.w, spec.h, spec.interactive, ox, oy);
        },
        end_window);
    tl_begin_wh = prev;
}
void record_ui(App& a) {
    a.ui_commands.clear(); recording = &a; rec_panel_id = 0; rec_widget_id = 0;
    rec_is_native = false; rec_is_hotkey = false; rec_bval = false;
    rec_expand_key.clear(); rec_button_cmd.clear(); rec_setting_key.clear(); rec_items_nul.clear();
    WidgetsV1 recorder{
        [](const char* text) { recording->ui_commands.push_back({UiCommand::text, text ? text : ""}); },
        [] { recording->ui_commands.push_back({UiCommand::separator, {}}); },
        [](const char* label) {
            const std::string key = rec_expand_key.empty() ? std::string(label ? label : "") : rec_expand_key;
            UiCommand c{UiCommand::header, label ? label : "", 0, rec_panel_id, 0, 0, rec_is_native};
            c.expand_key = key;
            recording->ui_commands.push_back(std::move(c));
            return recording->expanded.emplace(key, true).first->second;
        },
        [](char*, size_t) { recording->ui_commands.push_back({UiCommand::input, {}}); return recording->console_enter; },
        [](const char* label) {
            if (rec_is_hotkey) {
                recording->ui_commands.push_back({UiCommand::hotkey, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_HOTKEY, rec_is_native});
                return false;
            }
            UiCommand c{UiCommand::button, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_BUTTON, rec_is_native};
            c.command = rec_button_cmd;
            recording->ui_commands.push_back(std::move(c));
            return rec_panel_id == 0 && rec_button_cmd.empty() && recording->console_run;
        },
        [](const char* label, bool* value) {
            UiCommand c{UiCommand::checkbox, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_CHECKBOX, rec_is_native, value && *value};
            c.command = rec_button_cmd;
            recording->ui_commands.push_back(std::move(c));
            return false;
        },
        [](const char* label, float* value, float lo, float hi) {
            recording->ui_commands.push_back({UiCommand::slider, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_SLIDER, rec_is_native, false, value ? *value : lo, lo, hi});
            return false;
        },
        [](int id) { recording->ui_commands.push_back({UiCommand::push_id, {}, id, rec_panel_id, rec_widget_id, 0, rec_is_native}); },
        [] { recording->ui_commands.push_back({UiCommand::pop_id, {}, 0, rec_panel_id, rec_widget_id, 0, rec_is_native}); },
        [] { recording->ui_commands.push_back({UiCommand::same_line, {}, 0, rec_panel_id, rec_widget_id, 0, rec_is_native}); },
        [](float frac, const char* ov) {
            UiCommand c{UiCommand::progress, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_PROGRESS, rec_is_native, false, frac};
            c.text_val = ov ? ov : "";
            recording->ui_commands.push_back(std::move(c));
        },
        [](const char* label, int* cur, const char* items_nul) {
            UiCommand c{UiCommand::combo, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_COMBO, rec_is_native};
            c.ival = cur ? *cur : 0;
            if (!rec_items_nul.empty()) c.items_nul = rec_items_nul;
            else {
                const size_t sz = items_nul_size(items_nul);
                if (sz) c.items_nul.assign(items_nul, sz);
            }
            recording->ui_commands.push_back(std::move(c));
            return false;
        },
        [](const char* label, char* data, size_t) {
            UiCommand c{UiCommand::input_text, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_INPUT_TEXT, rec_is_native};
            c.text_val = data ? data : "";
            c.command = rec_setting_key;
            recording->ui_commands.push_back(std::move(c));
            return false;
        },
        [](const char* label, bool default_open) {
            const std::string key = std::string(rec_is_native ? "ns:" : "s:") + std::to_string(rec_panel_id) + ":" + std::to_string(rec_widget_id);
            recording->ui_commands.push_back({UiCommand::section_header, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_SECTION, rec_is_native, default_open});
            return recording->expanded.emplace(key, default_open).first->second;
        },
        [] { recording->ui_commands.push_back({UiCommand::section_end, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_END_SECTION, rec_is_native}); },
        nullptr,
        nullptr,
        [](const char* label, float col[4]) {
            UiCommand c{UiCommand::color_picker, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_COLOR_PICKER, rec_is_native};
            if (col) for (int ci = 0; ci < 4; ++ci) c.color[ci] = col[ci];
            recording->ui_commands.push_back(std::move(c));
            return false;
        },
        [](const char* str_id) {
            recording->ui_commands.push_back({UiCommand::begin_tab_bar, str_id ? str_id : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_TAB_BAR, rec_is_native});
            return true;
        },
        [] {
            recording->ui_commands.push_back({UiCommand::end_tab_bar, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_END_TAB_BAR, rec_is_native});
        },
        [](const char* label) {
            recording->ui_commands.push_back({UiCommand::begin_tab_item, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_TAB_ITEM, rec_is_native});
            return true;
        },
        [] {
            recording->ui_commands.push_back({UiCommand::end_tab_item, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_END_TAB_ITEM, rec_is_native});
        }};
    recorder.tree_node = [](const char* label, bool default_open) {
        const std::string key = std::string("tr:") + std::to_string(rec_panel_id) + ":" + std::to_string(rec_widget_id);
        recording->ui_commands.push_back({UiCommand::tree_node, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_TREE_NODE, rec_is_native, default_open});
        return recording->expanded.emplace(key, default_open).first->second;
    };
    recorder.tree_pop = [] {
        recording->ui_commands.push_back({UiCommand::tree_pop, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_END_TREE_NODE, rec_is_native});
    };
    recorder.drag_float = [](const char* label, float* v, float speed, float vmin, float vmax) {
        UiCommand c{UiCommand::drag_float, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_DRAG_FLOAT, rec_is_native, false, v ? *v : vmin, vmin, vmax};
        c.color[0] = speed;
        recording->ui_commands.push_back(std::move(c));
        return false;
    };
    recorder.multiline = [](const char* label, char* buf, size_t, float h) {
        UiCommand c{UiCommand::multiline, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_MULTILINE, rec_is_native, false, h};
        c.text_val = buf ? buf : "";
        recording->ui_commands.push_back(std::move(c));
        return false;
    };
    recorder.begin_table = [](const char* str_id, int columns) {
        UiCommand c{UiCommand::begin_table, str_id ? str_id : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_BEGIN_TABLE, rec_is_native};
        c.ival = columns;
        recording->ui_commands.push_back(std::move(c));
        return true;
    };
    recorder.end_table = [] {
        recording->ui_commands.push_back({UiCommand::end_table, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_END_TABLE, rec_is_native});
    };
    recorder.table_next_row = [] {
        recording->ui_commands.push_back({UiCommand::table_row, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_TABLE_ROW, rec_is_native});
    };
    recorder.table_next_column = [] {
        recording->ui_commands.push_back({UiCommand::table_cell, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_TABLE_CELL, rec_is_native});
        return true;
    };
    recorder.table_setup_column = [](const char* label) {
        recording->ui_commands.push_back({UiCommand::table_setup_column, label ? label : ""});
    };
    recorder.table_headers_row = [] {
        recording->ui_commands.push_back({UiCommand::table_headers_row, {}});
    };
    recorder.colored_text = [](const char* text, const float col[4]) {
        UiCommand c{UiCommand::colored_text, text ? text : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_COLORED_TEXT, rec_is_native};
        if (col) for (int ci = 0; ci < 4; ++ci) c.color[ci] = col[ci];
        recording->ui_commands.push_back(std::move(c));
    };
    recorder.set_next_item_width = [](float w) {
        UiCommand c{UiCommand::set_next_item_width, {}, 0, 0, 0, 0, false, false, w};
        recording->ui_commands.push_back(std::move(c));
    };
    recorder.push_style_color = [](int idx, const float col[4]) {
        UiCommand c{UiCommand::push_style_color, {}, idx};
        if (col) for (int ci = 0; ci < 4; ++ci) c.color[ci] = col[ci];
        recording->ui_commands.push_back(std::move(c));
    };
    recorder.pop_style_color = [](int count) {
        recording->ui_commands.push_back({UiCommand::pop_style_color, {}, count});
    };
    recorder.input_text_live = [](const char* label, char* data, size_t) {
        UiCommand c{UiCommand::input_text, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_INPUT_TEXT, rec_is_native, true};
        c.text_val = data ? data : "";
        c.command = rec_setting_key;
        recording->ui_commands.push_back(std::move(c));
        return false;
    };
    recorder.begin_combo = [](const char* label, const char* preview) {
        UiCommand c{UiCommand::begin_combo, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_LISTBOX, rec_is_native};
        c.text_val = preview ? preview : "";
        recording->ui_commands.push_back(std::move(c));
        return true;
    };
    recorder.end_combo = [] {
        recording->ui_commands.push_back({UiCommand::end_combo, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_LISTBOX, rec_is_native});
    };
    recorder.set_keyboard_focus_here = [] {
        recording->ui_commands.push_back({UiCommand::set_keyboard_focus_here, {}});
    };
    recorder.slider_int = [](const char* label, int* v, int vmin, int vmax, const char* fmt) {
        UiCommand c{UiCommand::slider_int, label ? label : "", v ? *v : vmin, rec_panel_id, rec_widget_id, 0, rec_is_native,
                    false, static_cast<float>(vmin), static_cast<float>(vmin), static_cast<float>(vmax)};
        c.ival = v ? *v : vmin;
        c.text_val = fmt ? fmt : "%d";
        c.command = rec_setting_key;
        recording->ui_commands.push_back(std::move(c));
        return false;
    };
    recorder.text_wrapped = [](const char* text) {
        recording->ui_commands.push_back({UiCommand::text_wrapped, text ? text : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_TEXT_WRAPPED, rec_is_native});
    };
    recorder.separator_text = [](const char* label) {
        recording->ui_commands.push_back({UiCommand::separator_text, label ? label : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_SEPARATOR_TEXT, rec_is_native});
    };
    recorder.spacing = [] {
        recording->ui_commands.push_back({UiCommand::spacing, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_SPACING, rec_is_native});
    };
    recorder.indent = [](float width) {
        recording->ui_commands.push_back({UiCommand::indent, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_INDENT, rec_is_native, false, width});
    };
    recorder.unindent = [](float width) {
        recording->ui_commands.push_back({UiCommand::unindent, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_UNINDENT, rec_is_native, false, width});
    };
    recorder.begin_disabled = [](bool disabled) {
        recording->ui_commands.push_back({UiCommand::begin_disabled, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_BEGIN_DISABLED, rec_is_native, disabled});
    };
    recorder.end_disabled = [] {
        recording->ui_commands.push_back({UiCommand::end_disabled, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_END_DISABLED, rec_is_native});
    };
    recorder.begin_form = [](const char* str_id, float label_width) {
        UiCommand c{UiCommand::begin_form, str_id ? str_id : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_BEGIN_FORM, rec_is_native, false, label_width};
        recording->ui_commands.push_back(std::move(c));
        return true;
    };
    if (a.structured_ui) {
        recorder.begin_child = [](const char* str_id, float w, float h, bool border) {
            UiCommand c{UiCommand::begin_child, str_id ? str_id : "", 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_BEGIN_CHILD, rec_is_native, border, w, h};
            recording->ui_commands.push_back(std::move(c));
            return true;
        };
        recorder.end_child = [] {
            recording->ui_commands.push_back({UiCommand::end_child, {}, 0, rec_panel_id, rec_widget_id, BSX_LUA_UI_END_CHILD, rec_is_native});
        };
        recorder.selectable = [](const char* label, bool selected) {
            UiCommand c{UiCommand::selectable, label ? label : "", 0, rec_panel_id, rec_widget_id, 0, rec_is_native, selected};
            c.command = rec_button_cmd;
            recording->ui_commands.push_back(std::move(c));
            return false;
        };
    }
    contents(a, recorder); a.console_enter = false; a.console_run = false;
    rec_panel_id = 0; rec_widget_id = 0; rec_is_native = false; rec_is_hotkey = false; rec_bval = false;
    rec_expand_key.clear(); rec_button_cmd.clear(); rec_items_nul.clear(); recording = nullptr;
}
void replay_ui(App& a, const WidgetsV1& ui) {
    poll_active_hotkey_capture(a, ui);
    struct UiScope {
        enum Kind { Section, TabBar, TabItem, Tree, Table, Child, Combo, Disabled, Form } kind = Section;
        bool begun = false;
        bool need_pop = false;
        int pushed_colors = 0;
        bool disabled_flag = false;
    };
    bool header_visible = true;
    int pushed_colors = 0;
    std::vector<UiScope> scopes;
    const auto all_visible = [&]() noexcept {
        if (!header_visible) return false;
        for (const auto& sc : scopes) {
            if (sc.kind == UiScope::Disabled) continue;
            if (!sc.begun) return false;
        }
        return true;
    };
    const auto is_disabled = [&]() noexcept {
        for (const auto& sc : scopes) {
            if (sc.kind == UiScope::Disabled && sc.disabled_flag) return true;
        }
        return false;
    };
    const auto pop_one = [&](const UiScope& sc) {
        if (sc.pushed_colors > 0 && ui.pop_style_color) ui.pop_style_color(sc.pushed_colors);
        switch (sc.kind) {
        case UiScope::Section:
            if (ui.section_end) ui.section_end();
            break;
        case UiScope::TabItem:
            if (sc.need_pop && ui.end_tab_item) ui.end_tab_item();
            break;
        case UiScope::TabBar:
            if (sc.need_pop && ui.end_tab_bar) ui.end_tab_bar();
            break;
        case UiScope::Tree:
            if (sc.need_pop && ui.tree_pop) ui.tree_pop();
            break;
        case UiScope::Table:
        case UiScope::Form:
            if (sc.need_pop && ui.end_table) ui.end_table();
            break;
        case UiScope::Child:
            if (sc.need_pop && ui.end_child) ui.end_child();
            break;
        case UiScope::Combo:
            if (sc.need_pop && ui.end_combo) ui.end_combo();
            break;
        case UiScope::Disabled:
            if (sc.need_pop && ui.end_disabled) ui.end_disabled();
            break;
        }
    };
    const auto close_trailing_items = [&]() {
        for (size_t k = scopes.size(); k > 0; --k) {
            if (scopes[k - 1].kind == UiScope::TabBar) return;
            if (scopes[k - 1].kind == UiScope::TabItem) {
                while (scopes.size() >= k) {
                    pop_one(scopes.back());
                    scopes.pop_back();
                }
                return;
            }
        }
    };
    const auto unwind_kind = [&](UiScope::Kind target_kind) {
        for (size_t k = scopes.size(); k > 0; --k) {
            if (scopes[k - 1].kind == target_kind) {
                while (scopes.size() >= k) {
                    pop_one(scopes.back());
                    scopes.pop_back();
                }
                return;
            }
        }
    };
    const auto unwind_non_child = [&]() {
        while (!scopes.empty() && scopes.back().kind != UiScope::Child) {
            pop_one(scopes.back());
            scopes.pop_back();
        }
    };
    const auto current_table_begun = [&]() noexcept {
        for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
            if (it->kind == UiScope::Table || it->kind == UiScope::Form) return it->begun;
        }
        return false;
    };
    for (auto& cmd : a.ui_commands) {
        if (cmd.kind == UiCommand::push_id) { ui.push_id(cmd.id); continue; }
        if (cmd.kind == UiCommand::pop_id) { ui.pop_id(); continue; }
        if (cmd.kind == UiCommand::header) {
            unwind_non_child();
            header_visible = ui.header(cmd.label.c_str());
            const std::string key = !cmd.expand_key.empty() ? cmd.expand_key
                : (cmd.panel_id ? (std::string(cmd.is_native ? "np:" : "p:") + std::to_string(cmd.panel_id)) : cmd.label);
            a.expanded[key] = header_visible;
            continue;
        }
        if (cmd.kind == UiCommand::reset_header) {
            unwind_non_child();
            header_visible = true;
            continue;
        }
        if (cmd.kind == UiCommand::begin_child) {
            const bool parent_ok = all_visible();
            bool need_pop = false, vis = parent_ok;
            if (parent_ok && ui.begin_child) {
                vis = ui.begin_child(cmd.label.c_str(), cmd.fval, cmd.fmin, cmd.bval);
                need_pop = true;
            }
            scopes.push_back({UiScope::Child, vis, need_pop});
            continue;
        }
        if (cmd.kind == UiCommand::end_child) {
            unwind_kind(UiScope::Child);
            continue;
        }
        if (cmd.kind == UiCommand::begin_combo) {
            const bool parent_ok = all_visible();
            const bool begun = (parent_ok && ui.begin_combo) ? ui.begin_combo(cmd.label.c_str(), cmd.text_val.c_str()) : false;
            scopes.push_back({UiScope::Combo, parent_ok && begun, begun});
            continue;
        }
        if (cmd.kind == UiCommand::end_combo) {
            unwind_kind(UiScope::Combo);
            continue;
        }
        if (cmd.kind == UiCommand::begin_tab_bar) {
            const bool parent_ok = all_visible();
            const bool begun = (parent_ok && ui.begin_tab_bar) ? ui.begin_tab_bar(cmd.label.c_str()) : false;
            scopes.push_back({UiScope::TabBar, parent_ok && begun, begun});
            continue;
        }
        if (cmd.kind == UiCommand::begin_tab_item) {
            close_trailing_items();
            const bool in_open_bar = !scopes.empty() && scopes.back().kind == UiScope::TabBar && all_visible();
            const bool begun = (in_open_bar && ui.begin_tab_item) ? ui.begin_tab_item(cmd.label.c_str()) : false;
            scopes.push_back({UiScope::TabItem, in_open_bar && begun, begun});
            continue;
        }
        if (cmd.kind == UiCommand::end_tab_item) {
            close_trailing_items();
            continue;
        }
        if (cmd.kind == UiCommand::end_tab_bar) {
            close_trailing_items();
            unwind_kind(UiScope::TabBar);
            continue;
        }
        if (cmd.kind == UiCommand::tree_node) {
            const bool parent_ok = all_visible();
            bool open = false, need_pop = false;
            if (parent_ok) {
                if (ui.tree_node) {
                    open = ui.tree_node(cmd.label.c_str(), cmd.bval);
                    need_pop = open;
                } else {
                    open = ui.collapsing_header ? ui.collapsing_header(cmd.label.c_str(), cmd.bval) : ui.header(cmd.label.c_str());
                }
            }
            const std::string key = std::string("tr:") + std::to_string(cmd.panel_id) + ":" + std::to_string(cmd.widget_id);
            a.expanded[key] = open;
            scopes.push_back({UiScope::Tree, parent_ok && open, need_pop});
            continue;
        }
        if (cmd.kind == UiCommand::tree_pop) {
            unwind_kind(UiScope::Tree);
            continue;
        }
        if (cmd.kind == UiCommand::begin_table) {
            const bool parent_ok = all_visible();
            const bool begun = (parent_ok && ui.begin_table) ? ui.begin_table(cmd.label.c_str(), cmd.ival) : false;
            scopes.push_back({UiScope::Table, parent_ok && begun, begun});
            continue;
        }
        if (cmd.kind == UiCommand::table_setup_column) {
            if (current_table_begun() && ui.table_setup_column) ui.table_setup_column(cmd.label.c_str());
            continue;
        }
        if (cmd.kind == UiCommand::table_headers_row) {
            if (current_table_begun() && ui.table_headers_row) ui.table_headers_row();
            continue;
        }
        if (cmd.kind == UiCommand::table_row) {
            if (current_table_begun() && ui.table_next_row) ui.table_next_row();
            continue;
        }
        if (cmd.kind == UiCommand::table_cell) {
            if (current_table_begun() && ui.table_next_column) (void)ui.table_next_column();
            continue;
        }
        if (cmd.kind == UiCommand::end_table) {
            unwind_kind(UiScope::Table);
            continue;
        }
        if (cmd.kind == UiCommand::begin_form) {
            const bool parent_ok = all_visible();
            bool begun = false;
            if (parent_ok) {
                if (ui.begin_form) begun = ui.begin_form(cmd.label.c_str(), cmd.fval);
                else if (ui.begin_table) begun = ui.begin_table(cmd.label.c_str(), 2);
            }
            scopes.push_back({UiScope::Form, parent_ok && begun, begun});
            continue;
        }
        if (cmd.kind == UiCommand::end_form) {
            unwind_kind(UiScope::Form);
            continue;
        }
        if (cmd.kind == UiCommand::begin_disabled) {
            const bool parent_ok = all_visible();
            bool need_pop = false;
            if (parent_ok && ui.begin_disabled && ui.end_disabled) {
                ui.begin_disabled(cmd.bval);
                need_pop = true;
            }
            UiScope sc{UiScope::Disabled, true, need_pop};
            sc.disabled_flag = cmd.bval;
            scopes.push_back(sc);
            continue;
        }
        if (cmd.kind == UiCommand::end_disabled) {
            unwind_kind(UiScope::Disabled);
            continue;
        }
        if (cmd.kind == UiCommand::section_header) {
            if (!scopes.empty() && scopes.back().kind == UiScope::Section) {
                pop_one(scopes.back());
                scopes.pop_back();
            }
            const bool parent_ok = all_visible();
            const bool open = parent_ok
                ? (ui.collapsing_header ? ui.collapsing_header(cmd.label.c_str(), cmd.bval) : ui.header(cmd.label.c_str()))
                : false;
            scopes.push_back({UiScope::Section, parent_ok && open, false});
            const std::string key = std::string(cmd.is_native ? "ns:" : "s:") + std::to_string(cmd.panel_id) + ":" + std::to_string(cmd.widget_id);
            a.expanded[key] = open;
            continue;
        }
        if (cmd.kind == UiCommand::section_end) {
            unwind_kind(UiScope::Section);
            continue;
        }
        if (!all_visible()) continue;
        const bool ro = is_disabled();
        switch (cmd.kind) {
        case UiCommand::text: ui.text(cmd.label.c_str()); break;
        case UiCommand::text_wrapped:
            if (ui.text_wrapped) ui.text_wrapped(cmd.label.c_str());
            else ui.text(cmd.label.c_str());
            break;
        case UiCommand::separator_text:
            if (ui.separator_text) ui.separator_text(cmd.label.c_str());
            else { ui.separator(); if (!cmd.label.empty()) ui.text(cmd.label.c_str()); }
            break;
        case UiCommand::spacing: if (ui.spacing) ui.spacing(); break;
        case UiCommand::indent: if (ui.indent) ui.indent(cmd.fval); break;
        case UiCommand::unindent: if (ui.unindent) ui.unindent(cmd.fval); break;
        case UiCommand::colored_text:
            if (ui.colored_text) ui.colored_text(cmd.label.c_str(), cmd.color);
            else ui.text(cmd.label.c_str());
            break;
        case UiCommand::tooltip:
            if (ui.is_item_hovered && ui.begin_tooltip && ui.end_tooltip && ui.is_item_hovered()) {
                if (ui.begin_tooltip()) {
                    ui.text(cmd.label.c_str());
                    ui.end_tooltip();
                }
            }
            break;
        case UiCommand::separator: ui.separator(); break;
        case UiCommand::same_line: if (ui.same_line) ui.same_line(); break;
        case UiCommand::set_next_item_width:
            if (ui.set_next_item_width) ui.set_next_item_width(cmd.fval);
            break;
        case UiCommand::push_style_color:
            if (ui.push_style_color && ui.pop_style_color) {
                ui.push_style_color(cmd.id, cmd.color);
                auto& slot = scopes.empty() ? pushed_colors : scopes.back().pushed_colors;
                ++slot;
            }
            break;
        case UiCommand::pop_style_color: {
            auto& slot = scopes.empty() ? pushed_colors : scopes.back().pushed_colors;
            const int cnt = (std::min)(slot, (std::max)(1, cmd.id));
            if (cnt > 0 && ui.pop_style_color) {
                ui.pop_style_color(cnt);
                slot -= cnt;
            }
            break;
        }
        case UiCommand::progress:
            if (ui.progress) ui.progress(cmd.fval, cmd.text_val.c_str());
            else ui.text(cmd.text_val.empty() ? tr(a.locale.display_index, StrId::WidgetProgress) : cmd.text_val.c_str());
            break;
        case UiCommand::input:
            a.console_enter |= ui.console_input
                ? ui.console_input(a.input, sizeof a.input, console_history_callback, &a)
                : ui.input(a.input, sizeof a.input);
            break;
        case UiCommand::selectable: {
            const bool clicked = ui.selectable ? ui.selectable(cmd.label.c_str(), cmd.bval)
                                               : ui.button(cmd.label.c_str());
            if (clicked && !cmd.command.empty()) handle_overlay_command(a, cmd.command);
            break;
        }
        case UiCommand::button:
            if (ui.button(cmd.label.c_str()) && !ro) {
                if (!cmd.command.empty()) handle_overlay_command(a, cmd.command);
                else if (cmd.panel_id == 0) a.console_run = true;
                else queue_retained_action(a, cmd.is_native, cmd.panel_id, cmd.widget_id, RetainedKind::Button, false, 0.0f);
            }
            break;
        case UiCommand::hotkey:
            if (ui.button(cmd.label.c_str()) && !ro) {
                start_widget_hotkey_capture(a, cmd.is_native, cmd.panel_id, cmd.widget_id);
            }
            break;
        case UiCommand::checkbox: {
            bool v = cmd.bval;
            if (ui.checkbox(cmd.label.c_str(), &v) && !ro) {
                cmd.bval = v;
                if (cmd.panel_id == 0 && !cmd.command.empty()) {
                    handle_overlay_command(a, cmd.command);
                } else if (cmd.panel_id) {
                    queue_retained_action(a, cmd.is_native, cmd.panel_id, cmd.widget_id, RetainedKind::Checkbox, v, 0.0f);
                }
            }
            break;
        }
        case UiCommand::slider: {
            float v = cmd.fval;
            if (ui.slider(cmd.label.c_str(), &v, cmd.fmin, cmd.fmax) && !ro) {
                cmd.fval = v;
                if (cmd.panel_id)
                    queue_retained_action(a, cmd.is_native, cmd.panel_id, cmd.widget_id, RetainedKind::Slider, false, v);
                else if (cmd.command == "__overlay_alpha")
                    handle_overlay_command(a, "@overlay_alpha:" + std::to_string(static_cast<int>(std::lround(v))));
                else if (cmd.command == "__pinned_alpha")
                    handle_overlay_command(a, "@pinned_alpha:" + std::to_string(static_cast<int>(std::lround(v))));
            }
            break;
        }
        case UiCommand::set_keyboard_focus_here:
            if (ui.set_keyboard_focus_here) ui.set_keyboard_focus_here();
            break;
        case UiCommand::slider_int: {
            int v = cmd.ival;
            const int lo = static_cast<int>(std::lround(cmd.fmin));
            const int hi = static_cast<int>(std::lround(cmd.fmax));
            bool chg = false;
            if (ui.slider_int) {
                chg = ui.slider_int(cmd.label.c_str(), &v, lo, hi, cmd.text_val.c_str());
            } else {
                float fv = static_cast<float>(v);
                if (ui.slider(cmd.label.c_str(), &fv, cmd.fmin, cmd.fmax)) {
                    v = static_cast<int>(std::lround(fv));
                    chg = true;
                }
            }
            if (chg) {
                cmd.ival = v;
                if (cmd.command == "__overlay_alpha")
                    handle_overlay_command(a, "@overlay_alpha:" + std::to_string(v));
                else if (cmd.command == "__pinned_alpha")
                    handle_overlay_command(a, "@pinned_alpha:" + std::to_string(v));
            }
            break;
        }
        case UiCommand::drag_float: {
            float v = cmd.fval;
            const float speed = cmd.color[0] > 0.0f ? cmd.color[0] : 0.1f;
            const bool chg = ui.drag_float ? ui.drag_float(cmd.label.c_str(), &v, speed, cmd.fmin, cmd.fmax)
                                           : ui.slider(cmd.label.c_str(), &v, cmd.fmin, cmd.fmax);
            if (chg && !ro) {
                cmd.fval = v;
                if (cmd.panel_id)
                    queue_retained_action(a, cmd.is_native, cmd.panel_id, cmd.widget_id, RetainedKind::DragFloat, false, v);
            }
            break;
        }
        case UiCommand::combo: {
            int v = cmd.ival;
            if (!cmd.items_nul.empty() && ui.combo && ui.combo(cmd.label.c_str(), &v, cmd.items_nul.data()) && !ro) {
                cmd.ival = v;
                if (cmd.panel_id)
                    queue_retained_action(a, cmd.is_native, cmd.panel_id, cmd.widget_id, RetainedKind::Combo, false, 0.0f, v);
            }
            break;
        }
        case UiCommand::input_text: {
            if (cmd.command.rfind("__lb_flt:", 0) == 0) {
                const auto sep = cmd.command.find(':', 9);
                if (sep != std::string::npos) {
                    try {
                        const uint64_t pid = std::stoull(cmd.command.substr(9, sep - 9));
                        const uint64_t wid = std::stoull(cmd.command.substr(sep + 1));
                        auto& fbuf = a.listbox_filters[std::make_pair(pid, wid)];
                        if (cmd.bval && ui.input_text_live) (void)ui.input_text_live(cmd.label.c_str(), fbuf.data(), fbuf.size());
                        else if (ui.input_text) (void)ui.input_text(cmd.label.c_str(), fbuf.data(), fbuf.size());
                    } catch (...) {}
                }
                break;
            }
            if (cmd.panel_id == 0 && !cmd.command.empty()) {
                if (cmd.command == "__mods_filter") {
                    if (ui.input_text) (void)ui.input_text(cmd.label.c_str(), a.mods_filter, sizeof a.mods_filter);
                } else if (cmd.command == "__hotkeys_filter") {
                    if (ui.input_text) (void)ui.input_text(cmd.label.c_str(), a.hotkeys_filter, sizeof a.hotkeys_filter);
                } else {
                    auto& buf = a.settings_inputs[cmd.command];
                    if (ui.input_text) (void)ui.input_text(cmd.label.c_str(), buf.data(), buf.size());
                }
                break;
            }
            const uint64_t keyed_panel = cmd.is_native ? (cmd.panel_id | (1ULL << 63)) : cmd.panel_id;
            auto& buf = a.widget_inputs[std::make_pair(keyed_panel, cmd.widget_id)];
            const bool live = cmd.bval && (ui.input_text_live != nullptr);
            const std::string before(buf.data());
            const bool chg = live
                ? ui.input_text_live(cmd.label.c_str(), buf.data(), buf.size())
                : (ui.input_text && ui.input_text(cmd.label.c_str(), buf.data(), buf.size()));
            if (chg && !ro && (!live || before != buf.data()) && cmd.panel_id) {
                a.widget_inputs_synced[std::make_pair(keyed_panel, cmd.widget_id)] = buf.data();
                queue_retained_action(a, cmd.is_native, cmd.panel_id, cmd.widget_id, RetainedKind::InputText,
                                      false, 0.0f, 0, buf.data());
            }
            break;
        }
        case UiCommand::multiline: {
            const uint64_t keyed_panel = cmd.is_native ? (cmd.panel_id | (1ULL << 63)) : cmd.panel_id;
            auto& buf = a.widget_inputs[std::make_pair(keyed_panel, cmd.widget_id)];
            const float h = cmd.fval >= 24.0f ? cmd.fval : 96.0f;
            const bool chg = ui.multiline
                ? ui.multiline(cmd.label.c_str(), buf.data(), buf.size(), h)
                : (ui.input_text && ui.input_text(cmd.label.c_str(), buf.data(), buf.size()));
            if (chg && !ro && cmd.panel_id) {
                a.widget_inputs_synced[std::make_pair(keyed_panel, cmd.widget_id)] = buf.data();
                queue_retained_action(a, cmd.is_native, cmd.panel_id, cmd.widget_id, RetainedKind::Multiline,
                                      false, 0.0f, 0, buf.data());
            }
            break;
        }
        case UiCommand::color_picker:
            if (ui.color_edit4 && ui.color_edit4(cmd.label.c_str(), cmd.color) && !ro) {
                if (cmd.panel_id) {
                    queue_retained_action(a, cmd.is_native, cmd.panel_id, cmd.widget_id,
                                          RetainedKind::ColorPicker, false, 0.0f, 0, nullptr, cmd.color);
                }
            }
            break;
        default: break;
        }
    }
    while (!scopes.empty()) {
        pop_one(scopes.back());
        scopes.pop_back();
    }
    if (pushed_colors > 0 && ui.pop_style_color) {
        ui.pop_style_color(pushed_colors);
    }
}
void draw_toasts(App& a,
                 bool (*begin_toast)(const char* id, float alpha, float right_x, float y, float* out_h),
                 void (*text_line)(uint32_t level, const char* text),
                 void (*end_toast)(),
                 float viewport_w) {
    if (!begin_toast || !text_line || !end_toast || a.model.toasts.empty()) return;
    const float right_x = viewport_w > 48.0f ? viewport_w - 24.0f : 24.0f;
    float cur_y = 24.0f;
    for (const auto& t : a.model.toasts) {
        float alpha = 0.90f;
        if (t.remaining_ms < 500u) {
            alpha = 0.90f * (static_cast<float>(t.remaining_ms) / 500.0f);
            if (alpha < 0.05f) alpha = 0.05f;
        }
        const char* tag = t.level == BSX_LUA_TOAST_OK ? "[OK] "
            : (t.level == BSX_LUA_TOAST_WARN ? "[!] " : "[i] ");
        std::string msg = std::string(tag) + safe_label(t.text);
        if (t.owner[0] != '\0') msg += " [" + safe_label(t.owner) + "]";
        const std::string id = "##bsx_toast_" + std::to_string(t.toast_id);
        float h = 0.0f;
        if (begin_toast(id.c_str(), alpha, right_x, cur_y, &h)) {
            text_line(t.level, msg.c_str());
        }
        end_toast();
        cur_y += (h > 4.0f ? h : 34.0f) + 8.0f;
    }
}
void draw_script_primitives(const App& a, const ForegroundDrawApi& fg) {
    if (a.model.draws.empty()) return;
    for (const auto& d : a.model.draws) {
        switch (d.kind) {
        case BSX_LUA_DRAW_LINE:
            if (fg.line) fg.line(d.x1, d.y1, d.x2, d.y2, d.color, d.thickness > 0.0f ? d.thickness : 1.0f);
            break;
        case BSX_LUA_DRAW_RECT:
            if (fg.rect) fg.rect(d.x1, d.y1, d.x2, d.y2, d.color, d.filled != 0, d.thickness > 0.0f ? d.thickness : 1.0f);
            break;
        case BSX_LUA_DRAW_CIRCLE:
            if (fg.circle) fg.circle(d.x1, d.y1, d.radius, d.color, d.filled != 0, d.thickness > 0.0f ? d.thickness : 1.0f);
            break;
        case BSX_LUA_DRAW_TEXT:
            if (d.text[0]) {
                const float scale = (d.font_scale > 0.0f) ? d.font_scale : 1.0f;
                if (fg.text_styled) fg.text_styled(d.x1, d.y1, d.color, scale, d.font_id, d.text_style, d.text);
                else if (fg.text_scaled) fg.text_scaled(d.x1, d.y1, d.color, scale, d.text);
                else if (fg.text) fg.text(d.x1, d.y1, d.color, d.text);
            }
            break;
        case BSX_LUA_DRAW_TRIANGLE:
            if (fg.triangle) {
                fg.triangle(d.x1, d.y1, d.x2, d.y2, d.x3, d.y3, d.color, d.filled != 0,
                            d.thickness > 0.0f ? d.thickness : 1.0f);
            }
            break;
        case BSX_LUA_DRAW_IMAGE:
            if (fg.image && d.texture_id) {
                fg.image(d.texture_id, d.x1, d.y1, d.x2, d.y2, d.color);
            }
            break;
        default: break;
        }
    }
}
namespace {
void native_ui_defer_callback(void* user) {
    auto* a = static_cast<App*>(user);
    if (a && !a->off) a->native_ui.dispatch_pending();
}
void custom_ui_defer_callback(void* user) {
    auto* a = static_cast<App*>(user);
    if (a && !a->off) a->custom_ui.dispatch_pending();
}
}
void App::init_native_ui() {
    if (!api.defer || !api.self) {
        native_ui.set_defer(nullptr, nullptr);
        return;
    }
    native_ui.set_defer([](void* user) noexcept {
        auto* a = static_cast<App*>(user);
        if (a && !a->off && a->api.defer && a->api.self) {
            return a->api.defer(a->api.self, native_ui_defer_callback, a) == BSX_OK;
        }
        return false;
    }, this);
}
void App::init_custom_ui() {
    if (!api.defer || !api.self) {
        custom_ui.set_defer(nullptr, nullptr);
        return;
    }
    custom_ui.set_defer([](void* user) noexcept {
        auto* a = static_cast<App*>(user);
        if (a && !a->off && a->api.defer && a->api.self) {
            return a->api.defer(a->api.self, custom_ui_defer_callback, a) == BSX_OK;
        }
        return false;
    }, this);
}
}
