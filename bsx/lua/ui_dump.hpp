// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <bsx/lua_service.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bsx::lua {

inline constexpr std::size_t kUiDumpDefaultMaxBytes = 320u * 1024u;
inline constexpr std::size_t kUiDumpMaxListboxItems = 256u;

inline const char* ui_dump_kind_name(uint32_t kind) noexcept {
    switch (kind) {
    case BSX_LUA_UI_TEXT: return "text";
    case BSX_LUA_UI_SEPARATOR: return "separator";
    case BSX_LUA_UI_BUTTON: return "button";
    case BSX_LUA_UI_CHECKBOX: return "checkbox";
    case BSX_LUA_UI_SLIDER: return "slider";
    case BSX_LUA_UI_SAME_LINE: return "same_line";
    case BSX_LUA_UI_PROGRESS: return "progress";
    case BSX_LUA_UI_COMBO: return "combo";
    case BSX_LUA_UI_INPUT_TEXT: return "input_text";
    case BSX_LUA_UI_SECTION: return "section";
    case BSX_LUA_UI_END_SECTION: return "end_section";
    case BSX_LUA_UI_HUD_CONFIG: return "hud_config";
    case BSX_LUA_UI_HOTKEY: return "hotkey";
    case BSX_LUA_UI_COLOR_PICKER: return "color";
    case BSX_LUA_UI_TAB_BAR: return "begin_tab_bar";
    case BSX_LUA_UI_TAB_ITEM: return "tab";
    case BSX_LUA_UI_END_TAB_ITEM: return "end_tab";
    case BSX_LUA_UI_END_TAB_BAR: return "end_tab_bar";
    case BSX_LUA_UI_TOOLTIP: return "tooltip";
    case BSX_LUA_UI_TREE_NODE: return "tree";
    case BSX_LUA_UI_END_TREE_NODE: return "end_tree";
    case BSX_LUA_UI_DRAG_FLOAT: return "drag_float";
    case BSX_LUA_UI_MULTILINE: return "multiline";
    case BSX_LUA_UI_BEGIN_TABLE: return "begin_table";
    case BSX_LUA_UI_TABLE_ROW: return "table_row";
    case BSX_LUA_UI_TABLE_CELL: return "table_cell";
    case BSX_LUA_UI_END_TABLE: return "end_table";
    case BSX_LUA_UI_COLORED_TEXT: return "colored_text";
    case BSX_LUA_UI_BEGIN_CHILD: return "begin_child";
    case BSX_LUA_UI_END_CHILD: return "end_child";
    case BSX_LUA_UI_LISTBOX: return "listbox";
    case BSX_LUA_UI_SET_WIDTH: return "set_next_width";
    case BSX_LUA_UI_PUSH_STYLE_COLOR: return "push_style_color";
    case BSX_LUA_UI_POP_STYLE_COLOR: return "pop_style_color";
    case BSX_LUA_UI_TEXT_WRAPPED: return "text_wrapped";
    case BSX_LUA_UI_SEPARATOR_TEXT: return "separator_text";
    case BSX_LUA_UI_SPACING: return "spacing";
    case BSX_LUA_UI_INDENT: return "indent";
    case BSX_LUA_UI_UNINDENT: return "unindent";
    case BSX_LUA_UI_BEGIN_DISABLED: return "begin_disabled";
    case BSX_LUA_UI_END_DISABLED: return "end_disabled";
    case BSX_LUA_UI_BEGIN_FORM: return "begin_form";
    case BSX_LUA_UI_FORM_ROW: return "form_row";
    case BSX_LUA_UI_END_FORM: return "end_form";
    default: return "unknown";
    }
}

inline std::string_view ui_dump_strip_label_id(std::string_view label) noexcept {
    const std::size_t pos = label.find("##");
    return pos == std::string_view::npos ? label : label.substr(0, pos);
}

namespace detail {

template <std::size_t N>
inline std::string_view cstr_view(const char (&buf)[N]) noexcept {
    return {buf, ::strnlen(buf, N)};
}

inline void append_json_escaped(std::string& out, std::string_view s) {
    out.reserve(out.size() + s.size() + 4u);
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20u) {
                char buf[8]{};
                std::snprintf(buf, sizeof buf, "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
}

inline void append_json_string(std::string& out, std::string_view s) {
    out.push_back('"');
    append_json_escaped(out, s);
    out.push_back('"');
}

inline void append_json_float(std::string& out, float v) {
    if (!std::isfinite(v) || v == 0.0f) {
        out.push_back('0');
        return;
    }
    char buf[48]{};
    const auto res = std::to_chars(buf, buf + sizeof(buf), v);
    if (res.ec == std::errc{}) {
        out.append(buf, static_cast<std::size_t>(res.ptr - buf));
        return;
    }
    const int n = std::snprintf(buf, sizeof buf, "%.6g", static_cast<double>(v));
    if (n > 0) {
        for (int i = 0; i < n && i < static_cast<int>(sizeof buf); ++i) {
            out.push_back(buf[i] == ',' ? '.' : buf[i]);
        }
    } else {
        out.push_back('0');
    }
}

inline void append_color_hex(std::string& out, const float c[4]) {
    auto byte_comp = [](float v) noexcept -> unsigned {
        if (!std::isfinite(v)) return 0u;
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        const long r = std::lround(v * 255.0f);
        return static_cast<unsigned>(r < 0 ? 0 : (r > 255 ? 255 : r));
    };
    char buf[16]{};
    std::snprintf(buf, sizeof buf, "#%02X%02X%02X%02X",
                  byte_comp(c[0]), byte_comp(c[1]), byte_comp(c[2]), byte_comp(c[3]));
    out.push_back('"');
    out += buf;
    out.push_back('"');
}

inline bool copy_list_entries(const bsx_lua_ui_service_v6* ui,
                              uint64_t panel_id,
                              uint64_t widget_id,
                              std::vector<std::string>& out,
                              std::size_t max_entries) {
    out.clear();
    if (!ui || !ui->copy_list_items || !panel_id || !widget_id) return false;
    uint32_t ver = 0;
    size_t needed = 0;
    if (ui->copy_list_items(ui->context, panel_id, widget_id, &ver, nullptr, 0, &needed) != 1)
        return false;
    if (needed > BSX_LUA_UI_V5_MAX_LIST_BYTES + 16u) return false;
    if (needed <= 1u) return true;
    std::string buf(needed, '\0');
    size_t copied = 0;
    int rc = ui->copy_list_items(ui->context, panel_id, widget_id, &ver, buf.data(), buf.size(), &copied);
    if (rc != 1 && copied > buf.size() && copied <= BSX_LUA_UI_V5_MAX_LIST_BYTES + 16u) {
        buf.assign(copied, '\0');
        rc = ui->copy_list_items(ui->context, panel_id, widget_id, &ver, buf.data(), buf.size(), &copied);
    }
    if (rc != 1) return false;
    const std::size_t limit = (std::min)(copied, buf.size());
    std::size_t pos = 0;
    while (pos < limit && buf[pos] != '\0' && out.size() < max_entries) {
        const void* zero = std::memchr(buf.data() + pos, 0, limit - pos);
        const std::size_t end = zero
            ? static_cast<std::size_t>(static_cast<const char*>(zero) - buf.data())
            : limit;
        if (end == pos) break;
        out.emplace_back(buf.data() + pos, end - pos);
        pos = end + 1u;
    }
    return true;
}

inline void unpack_items_nul(const char* data, std::size_t cap, std::vector<std::string>& out) {
    out.clear();
    if (!data || cap == 0) return;
    std::size_t pos = 0;
    while (pos < cap && data[pos] != '\0') {
        const void* zero = std::memchr(data + pos, 0, cap - pos);
        const std::size_t end = zero
            ? static_cast<std::size_t>(static_cast<const char*>(zero) - data)
            : cap;
        if (end == pos) break;
        out.emplace_back(data + pos, end - pos);
        pos = end + 1u;
    }
}

inline std::string serialize_theme(const bsx_lua_ui_panel_v6& panel) {
    std::string out = "{";
    bool first = true;
    auto add_slot = [&](uint32_t bit, const char* name, const float col[4]) {
        if ((panel.theme_mask & bit) == 0u) return;
        if (!first) out.push_back(',');
        first = false;
        out.push_back('"');
        out += name;
        out += "\":";
        append_color_hex(out, col);
    };
    add_slot(BSX_LUA_UI_THEME_ACCENT, "accent", panel.theme_accent);
    add_slot(BSX_LUA_UI_THEME_CHILD_BG, "child_bg", panel.theme_child_bg);
    add_slot(BSX_LUA_UI_THEME_FRAME_BG, "frame_bg", panel.theme_frame_bg);
    add_slot(BSX_LUA_UI_THEME_TEXT, "text", panel.theme_text);
    add_slot(BSX_LUA_UI_THEME_BORDER, "border", panel.theme_border);
    add_slot(BSX_LUA_UI_THEME_HEADER, "header", panel.theme_header);
    add_slot(BSX_LUA_UI_THEME_WINDOW_BG, "window_bg", panel.theme_window_bg);
    add_slot(BSX_LUA_UI_THEME_TITLE_BG, "title_bg", panel.theme_title_bg);
    add_slot(BSX_LUA_UI_THEME_CHECK_MARK, "check_mark", panel.theme_check_mark);
    add_slot(BSX_LUA_UI_THEME_SLIDER_GRAB, "slider_grab", panel.theme_slider_grab);
    add_slot(BSX_LUA_UI_THEME_TAB, "tab", panel.theme_tab);
    out.push_back('}');
    return out;
}

inline std::string serialize_widget_prefix(const bsx_lua_ui_widget_v6& w,
                                           const char* kind_name,
                                           std::string_view key,
                                           std::string_view label_full) {
    std::string out;
    out.reserve(256u + label_full.size());
    out += "{\"widget_id\":";
    out += std::to_string(w.widget_id);
    out += ",\"kind\":";
    out += std::to_string(w.kind);
    out += ",\"kind_name\":";
    append_json_string(out, kind_name);
    out += ",\"key\":";
    append_json_string(out, key);
    out += ",\"label\":";
    append_json_string(out, label_full);
    out += ",\"bool_value\":";
    out += (w.bool_value != 0 ? "true" : "false");
    out += ",\"float_value\":";
    append_json_float(out, w.float_value);
    out += ",\"min_value\":";
    append_json_float(out, w.min_value);
    out += ",\"max_value\":";
    append_json_float(out, w.max_value);
    out += ",\"int_value\":";
    out += std::to_string(w.int_value);
    out += ",\"text_value\":";
    append_json_string(out, cstr_view(w.text_value));
    out += ",\"color\":";
    append_color_hex(out, w.color);
    out += ",\"flags\":";
    out += std::to_string(w.flags);
    out += ",\"items\":[";
    return out;
}

} // namespace detail

inline std::string ui_dump_panels_json(const bsx_lua_ui_service_v6* ui,
                                       std::string_view owner_filter = {},
                                       std::string_view source = "live",
                                       std::size_t max_bytes = kUiDumpDefaultMaxBytes) {
    const std::string_view src = source.empty() ? std::string_view("live") : source;
    std::string out;
    out.reserve(4096u);
    out += "{\"ok\":true,\"source\":";
    detail::append_json_string(out, src);
    out += ",\"panels\":[";

    if (!ui || !ui->snapshot) {
        out += "]}";
        return out;
    }

    const size_t total = ui->snapshot(ui->context, nullptr, 0);
    if (total == 0) {
        out += "]}";
        return out;
    }

    const size_t cap = (std::min<size_t>)(total + 4u, BSX_LUA_UI_V6_MAX_PANELS);
    std::vector<bsx_lua_ui_panel_v6> panels(cap);
    const size_t got = ui->snapshot(ui->context, panels.data(), panels.size());
    const size_t count = (std::min<size_t>)(got, panels.size());

    // Reserve enough tail bytes to cleanly close widgets, panel, panels array, and root object.
    constexpr std::size_t kTailReserve = 32u;
    const std::size_t budget = max_bytes > (out.size() + kTailReserve)
        ? (max_bytes - kTailReserve)
        : (out.size() + 2u);

    bool first_panel = true;
    bool truncated = false;

    for (size_t pi = 0; pi < count && !truncated; ++pi) {
        const auto& panel = panels[pi];
        const std::string_view owner = detail::cstr_view(panel.owner);
        if (!owner_filter.empty() && owner != owner_filter) continue;

        const uint32_t wcount = (std::min<uint32_t>)(panel.widget_count, BSX_LUA_UI_V6_MAX_WIDGETS);

        // Extract HUD metadata from BSX_LUA_UI_HUD_CONFIG sentinel + panel v6 HUD fields.
        bool is_hud = false;
        bool hud_solo = false;
        bool hud_hide_when_closed = false;
        float hud_alpha = 0.45f;
        float hud_x = -1.0f;
        float hud_y = -1.0f;
        float cfg_w = 0.0f;
        float cfg_h = 0.0f;
        for (uint32_t wi = 0; wi < wcount; ++wi) {
            const auto& w = panel.widgets[wi];
            if (w.kind != BSX_LUA_UI_HUD_CONFIG) continue;
            is_hud = (w.bool_value != 0);
            hud_solo = (w.int_value & BSX_LUA_UI_HUD_FLAG_SOLO) != 0;
            hud_hide_when_closed = (w.int_value & BSX_LUA_UI_HUD_FLAG_HIDE_WHEN_CLOSED) != 0;
            hud_alpha = (std::isfinite(w.float_value) && w.float_value >= 0.0f && w.float_value <= 1.0f)
                ? w.float_value
                : 0.45f;
            hud_x = std::isfinite(w.min_value) ? w.min_value : -1.0f;
            hud_y = std::isfinite(w.max_value) ? w.max_value : -1.0f;
            if (std::isfinite(w.color[0]) && w.color[0] > 0.0f) cfg_w = w.color[0];
            if (std::isfinite(w.color[1]) && w.color[1] > 0.0f) cfg_h = w.color[1];
            break;
        }
        const float hud_w = (std::isfinite(panel.hud_width) && panel.hud_width > 0.0f) ? panel.hud_width : cfg_w;
        const float hud_h = (std::isfinite(panel.hud_height) && panel.hud_height > 0.0f) ? panel.hud_height : cfg_h;

        std::string panel_hdr;
        panel_hdr.reserve(384u);
        if (!first_panel) panel_hdr.push_back(',');
        panel_hdr += "{\"panel_id\":";
        panel_hdr += std::to_string(panel.panel_id);
        panel_hdr += ",\"owner\":";
        detail::append_json_string(panel_hdr, owner);
        panel_hdr += ",\"title\":";
        detail::append_json_string(panel_hdr, detail::cstr_view(panel.title));
        panel_hdr += ",\"is_hud\":";
        panel_hdr += (is_hud ? "true" : "false");
        panel_hdr += ",\"hud_solo\":";
        panel_hdr += (hud_solo ? "true" : "false");
        panel_hdr += ",\"hud_hide_when_closed\":";
        panel_hdr += (hud_hide_when_closed ? "true" : "false");
        panel_hdr += ",\"hud_alpha\":";
        detail::append_json_float(panel_hdr, hud_alpha);
        panel_hdr += ",\"hud_x\":";
        detail::append_json_float(panel_hdr, hud_x);
        panel_hdr += ",\"hud_y\":";
        detail::append_json_float(panel_hdr, hud_y);
        panel_hdr += ",\"hud_w\":";
        detail::append_json_float(panel_hdr, hud_w);
        panel_hdr += ",\"hud_h\":";
        detail::append_json_float(panel_hdr, hud_h);
        panel_hdr += ",\"hud_flags\":";
        panel_hdr += std::to_string(panel.hud_flags);
        panel_hdr += ",\"theme_mask\":";
        panel_hdr += std::to_string(panel.theme_mask);
        panel_hdr += ",\"theme\":";
        panel_hdr += detail::serialize_theme(panel);
        panel_hdr += ",\"widgets\":[";

        if (out.size() + panel_hdr.size() + 2u > budget) {
            truncated = true;
            break;
        }
        out += panel_hdr;
        first_panel = false;

        std::unordered_map<std::string, uint32_t> key_counts;
        key_counts.reserve(wcount);
        bool first_widget = true;
        std::vector<std::string> list_entries;

        for (uint32_t wi = 0; wi < wcount; ++wi) {
            const auto& w = panel.widgets[wi];
            if (w.kind == BSX_LUA_UI_HUD_CONFIG) continue;

            const char* kname = ui_dump_kind_name(w.kind);
            const std::string_view raw_label = detail::cstr_view(w.label);
            const std::string_view clean_label = ui_dump_strip_label_id(raw_label);

            std::string base_key;
            base_key.reserve(std::strlen(kname) + 1u + clean_label.size());
            base_key += kname;
            base_key.push_back(':');
            base_key.append(clean_label.data(), clean_label.size());

            const uint32_t seen = ++key_counts[base_key];
            std::string full_key = seen == 1u ? base_key : (base_key + "#" + std::to_string(seen));

            std::string overflow_label;
            std::string_view effective_label = raw_label;
            list_entries.clear();

            const bool is_overflow_text_kind =
                w.kind == BSX_LUA_UI_TEXT ||
                w.kind == BSX_LUA_UI_TOOLTIP ||
                w.kind == BSX_LUA_UI_COLORED_TEXT ||
                w.kind == BSX_LUA_UI_TEXT_WRAPPED;

            if (is_overflow_text_kind) {
                if (w.list_count > 0 &&
                    detail::copy_list_entries(ui, panel.panel_id, w.widget_id, list_entries, 1u) &&
                    !list_entries.empty()) {
                    overflow_label = std::move(list_entries[0]);
                    effective_label = overflow_label;
                }
                list_entries.clear();
            } else if (w.kind == BSX_LUA_UI_LISTBOX) {
                (void)detail::copy_list_entries(ui, panel.panel_id, w.widget_id, list_entries, kUiDumpMaxListboxItems);
            } else if (w.kind == BSX_LUA_UI_COMBO || w.kind == BSX_LUA_UI_BEGIN_TABLE) {
                if (w.list_count == 0 ||
                    !detail::copy_list_entries(ui, panel.panel_id, w.widget_id, list_entries, 64u) ||
                    list_entries.empty()) {
                    detail::unpack_items_nul(w.items_nul, sizeof(w.items_nul), list_entries);
                }
            }

            std::string w_prefix = detail::serialize_widget_prefix(w, kname, full_key, effective_label);
            const std::size_t sep_bytes = first_widget ? 0u : 1u;
            // Account for closing "]}" of widget + "]}" of panel.
            if (out.size() + sep_bytes + w_prefix.size() + 4u > budget) {
                truncated = true;
                break;
            }
            if (!first_widget) out.push_back(',');
            first_widget = false;
            out += w_prefix;

            bool first_item = true;
            for (const auto& item : list_entries) {
                std::string encoded_item;
                if (!first_item) encoded_item.push_back(',');
                detail::append_json_string(encoded_item, item);
                if (out.size() + encoded_item.size() + 4u > budget) {
                    truncated = true;
                    break;
                }
                out += encoded_item;
                first_item = false;
            }
            out += "]}";
            if (truncated) break;
        }
        out += "]}";
    }

    if (truncated) {
        out += "],\"truncated\":true}";
    } else {
        out += "]}";
    }
    return out;
}

} // namespace bsx::lua
