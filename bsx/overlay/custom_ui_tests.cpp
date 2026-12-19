// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "custom_ui_renderer.hpp"
#include "custom_ui_schema.hpp"
#include <imgui.h>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::string("CHECK failed: ") + #x); } while (false)

namespace {

using namespace bsx::overlay;

void test_json_parser_and_serializer() {
    JsonValue v;
    std::string err;

    CHECK(parse_json(R"({"a":1,"b":true,"c":null,"d":"hello\n\u0041","e":[1,2.5,-3,false]})", v, err));
    CHECK(v.is_object());
    CHECK(v.find("a") && v.find("a")->as_number() == 1.0);
    CHECK(v.find("b") && v.find("b")->as_bool());
    CHECK(v.find("c") && v.find("c")->is_null());
    CHECK(v.find("d") && v.find("d")->str_val == "hello\nA");
    CHECK(v.find("e") && v.find("e")->is_array() && v.find("e")->arr_val.size() == 4);

    // Surrogate pair decoding (U+1F525 fire emoji -> 4-byte UTF-8 F0 9F 94 A5)
    CHECK(parse_json("\"\\uD83D\\uDD25\"", v, err));
    CHECK(v.is_string() && v.str_val.size() == 4);
    CHECK(static_cast<unsigned char>(v.str_val[0]) == 0xF0u);

    // Round-trip serialization
    JsonValue obj = JsonValue::make_object();
    obj.set("text", JsonValue::make_string("a\"b\\c\nd"));
    obj.set("num", JsonValue::make_number(42.0));
    obj.set("flag", JsonValue::make_bool(true));
    const std::string ser = serialize_json(obj);
    JsonValue back;
    CHECK(parse_json(ser, back, err));
    CHECK(back.find("text")->str_val == "a\"b\\c\nd");
    CHECK(back.find("num")->num_val == 42.0);
    CHECK(back.find("flag")->bool_val == true);

    // Strict rejection cases
    CHECK(!parse_json("{bad:1}", v, err));
    CHECK(!parse_json("{\"a\":01}", v, err));
    CHECK(!parse_json("{\"a\":1} trailing", v, err));
    CHECK(!parse_json("\"unterminated", v, err));
    CHECK(!parse_json("{\"a\":\"\\x20\"}", v, err));
    // Depth limit
    std::string deep(40, '[');
    deep += std::string(40, ']');
    CHECK(!parse_json(deep, v, err, 1024, 16, 1024));
    // Byte limit
    CHECK(!parse_json("{\"k\":\"1234567890\"}", v, err, 8, 16, 1024));

    std::cout << "PASS json parser and serializer\n";
}

void test_schema_validation_and_inheritance() {
    CustomUiDoc doc;
    std::string err;

    // Missing/wrong schema
    CHECK(!parse_custom_ui_doc(R"({"schema":"wrong/1","surfaces":[{"id":"s"}]})", "mod", "d1", "", doc, err));
    CHECK(err.find("bsx.ui/1") != std::string::npos);

    // Empty surfaces
    CHECK(!parse_custom_ui_doc(R"({"schema":"bsx.ui/1","surfaces":[]})", "mod", "d1", "", doc, err));

    // Invalid anchor
    CHECK(!parse_custom_ui_doc(R"({"schema":"bsx.ui/1","surfaces":[{"id":"s","anchor":"mars"}]})", "mod", "d1", "", doc, err));

    // Invalid surface kind
    CHECK(!parse_custom_ui_doc(R"({"schema":"bsx.ui/1","surfaces":[{"id":"s","kind":"invalid"}]})", "mod", "d1", "", doc, err));

    // Unknown node kind
    CHECK(!parse_custom_ui_doc(R"({"schema":"bsx.ui/1","surfaces":[{"id":"s","children":[{"kind":"warp_drive"}]}]})", "mod", "d1", "", doc, err));

    // Style inheritance: preset -> doc theme -> surface style -> node style
    const char* valid_json = R"JSON({
        "schema": "bsx.ui/1",
        "id": "combat_suite",
        "title": "Combat Suite",
        "theme": {
            "preset": "obsidian_gold",
            "accent": "#FF8800",
            "radius": 10,
            "padding": 14,
            "nine_slice": {"image": "ui/frame.png", "l": 8, "t": 8, "r": 8, "b": 8}
        },
        "fonts": [{"id": "title_font", "file": "fonts/display.ttf", "size": 20}],
        "surfaces": [{
            "id": "main",
            "kind": "window",
            "title": "Combat",
            "anchor": "top_right",
            "x": -20, "y": 24, "w": 360, "h": 420,
            "style": {"radius": 14, "border": "rgba(255, 200, 50, 0.8)"},
            "children": [{
                "id": "c1",
                "kind": "card",
                "style": {"padding": 6, "text": [0.9, 0.95, 1.0, 1.0]}
            }]
        }]
    })JSON";
    CHECK(parse_custom_ui_doc(valid_json, "combat_mod", "main_doc", "C:/fake_root", doc, err));
    CHECK(doc.theme.preset == "obsidian_gold");
    CHECK(std::fabs(doc.theme.accent.r - 1.0f) < 0.01f);
    CHECK(doc.theme.radius == 10.0f);
    CHECK(doc.theme.nine_slice.active && doc.theme.nine_slice.l == 8.0f);
    CHECK(doc.fonts.size() == 1 && doc.fonts[0].id == "title_font" && doc.fonts[0].size == 20.0f);

    const UiTheme surf_theme = merge_ui_style(doc.theme, doc.surfaces[0].style);
    CHECK(surf_theme.radius == 14.0f);
    CHECK(surf_theme.padding == 14.0f); // inherited from doc theme
    CHECK(std::fabs(surf_theme.border.a - 0.8f) < 0.02f);

    const UiTheme node_theme = merge_ui_style(surf_theme, doc.surfaces[0].children[0].style);
    CHECK(node_theme.radius == 14.0f); // inherited from surface
    CHECK(node_theme.padding == 6.0f); // overridden on node
    CHECK(std::fabs(node_theme.text.r - 0.9f) < 0.01f);

    // Preset name normalization (spaces/hyphens) and Studio presets (slate_glass, arcane_emerald)
    const UiTheme t_gold = resolve_theme_preset("Obsidian Gold");
    CHECK(t_gold.preset == "obsidian_gold");
    const UiTheme t_gold2 = resolve_theme_preset("obsidian-gold");
    CHECK(t_gold2.preset == "obsidian_gold");
    const UiTheme t_glass = resolve_theme_preset("Slate Glass");
    CHECK(t_glass.preset == "slate_glass" && t_glass.radius == 14.0f);
    const UiTheme t_em = resolve_theme_preset("Arcane Emerald");
    CHECK(t_em.preset == "arcane_emerald" && t_em.accent.g > 0.7f);

    // Studio canonical field fallbacks: center_label, fill, tint, stroke, stroke_width, style.color
    const char* studio_alias_json = R"JSON({
        "schema": "bsx.ui/1",
        "id": "aliases",
        "theme": {"preset": "Arcane Emerald"},
        "surfaces": [{
            "id": "s1",
            "kind": "window",
            "children": [
                {"id": "lbl", "kind": "label", "text": "Hi", "style": {"color": "#112233"}},
                {"id": "img", "kind": "image", "image": "a.png", "tint": "#445566"},
                {"id": "shp", "kind": "shape", "shape": "rect", "fill": "#AA0000", "stroke": "#00BB00", "stroke_width": 3.5},
                {"id": "rad", "kind": "radial_menu", "center_label": "Quick Actions", "items": [{"id": "a", "label": "A"}]}
            ]
        }]
    })JSON";
    CustomUiDoc adoc;
    CHECK(parse_custom_ui_doc(studio_alias_json, "mod", "aliases", "", adoc, err));
    CHECK(adoc.theme.preset == "arcane_emerald");
    CHECK(adoc.surfaces[0].children[0].style.text.set);
    CHECK(adoc.surfaces[0].children[1].fill_color.set);
    CHECK(adoc.surfaces[0].children[2].fill_color.set && adoc.surfaces[0].children[2].stroke_color.set);
    CHECK(std::fabs(adoc.surfaces[0].children[2].thickness - 3.5f) < 0.01f);
    CHECK(adoc.surfaces[0].children[3].label == "Quick Actions");

    std::cout << "PASS schema validation and style token inheritance\n";
}

void test_expression_evaluator() {
    JsonValue st;
    std::string err;
    CHECK(parse_json(R"({"flag":true,"off":false,"mode":"photo","hp":0.35,"player":{"level":12,"name":"Kliff"}})", st, err));

    bool valid = false;
    CHECK(eval_ui_condition("", st, true, &valid) && valid);
    CHECK(!eval_ui_condition("", st, false, &valid) && valid);
    CHECK(eval_ui_condition("state.flag", st, false, &valid) && valid);
    CHECK(!eval_ui_condition("!state.flag", st, true, &valid) && valid);
    CHECK(eval_ui_condition("!state.off", st, false, &valid) && valid);
    CHECK(eval_ui_condition("state.mode == 'photo'", st, false, &valid) && valid);
    CHECK(!eval_ui_condition("state.mode == 'combat'", st, true, &valid) && valid);
    CHECK(eval_ui_condition("state.mode != 'combat'", st, false, &valid) && valid);
    CHECK(eval_ui_condition("state.hp < 0.5", st, false, &valid) && valid);
    CHECK(!eval_ui_condition("state.hp >= 0.5", st, true, &valid) && valid);
    CHECK(eval_ui_condition("state.flag && (state.hp < 0.5 || state.mode == 'combat')", st, false, &valid) && valid);
    CHECK(eval_ui_condition("state.player.level >= 10 && state.player.name == \"Kliff\"", st, false, &valid) && valid);
    CHECK(!eval_ui_condition("state.missing_key", st, true, &valid) && valid);

    // Malformed expressions fail closed safely
    CHECK(!eval_ui_condition("state.flag && (", st, true, &valid) && !valid);
    CHECK(!eval_ui_condition("state.flag == 'unterminated", st, true, &valid) && !valid);

    std::cout << "PASS safe expression evaluator\n";
}

void test_store_state_and_events() {
    CustomUiStore store;
    bsx_custom_ui_service_v1* svc = store.service();
    CHECK(svc && svc->struct_size == sizeof(bsx_custom_ui_service_v1) && svc->api_version == 1u);

    struct CbCapture {
        std::vector<std::string> events;
    } cap;
    auto cb = [](void* user, const char* doc_id, const char* surf_id, const char* node_id,
                 const char* kind, const char* payload) {
        auto* c = static_cast<CbCapture*>(user);
        c->events.push_back(std::string(doc_id) + ":" + surf_id + ":" + node_id + ":" + kind + ":" + payload);
    };

    const char* doc_json = R"({
        "schema": "bsx.ui/1",
        "id": "demo",
        "title": "Demo UI",
        "state": {"enabled": false, "speed": 1.5, "show_hud": true},
        "surfaces": [
            {"id": "panel", "kind": "window", "title": "Panel", "visible": false, "interactive": true, "closable": true, "children": []},
            {"id": "hud", "kind": "hud", "title": "HUD", "visible": true, "visible_when": "state.show_hud", "children": []}
        ]
    })";
    char err_buf[256]{};
    CHECK(svc->mount_json(svc->context, "mod_a", "doc_1", doc_json, "", cb, &cap, err_buf, sizeof(err_buf)) == 1);
    CHECK(store.has_visible_surface());
    CHECK(!store.has_interactive_surface());
    CHECK(svc->get_surface_visible(svc->context, "mod_a", "doc_1", "panel") == 0);
    CHECK(svc->get_surface_visible(svc->context, "mod_a", "doc_1", "hud") == 1);
    CHECK(svc->get_surface_visible(svc->context, "mod_a", "doc_1", "missing") == -1);

    // State update drives visible_when
    CHECK(svc->set_state_json(svc->context, "mod_a", "doc_1", R"({"show_hud": false})") == 1);
    CHECK(svc->get_surface_visible(svc->context, "mod_a", "doc_1", "hud") == 0);
    CHECK(!store.has_visible_surface());

    // Open interactive window
    CHECK(svc->set_surface_visible(svc->context, "mod_a", "doc_1", "panel", 1) == 1);
    CHECK(store.has_visible_surface() && store.has_interactive_surface());

    // Snapshot docs JSON returns valid JSON array
    const size_t snap_need = svc->snapshot_docs_json(svc->context, nullptr, 0);
    CHECK(snap_need > 2);
    std::string snap(snap_need, '\0');
    CHECK(svc->snapshot_docs_json(svc->context, snap.data(), snap.size()) == snap_need);
    JsonValue snap_val;
    std::string perr;
    CHECK(parse_json(snap.c_str(), snap_val, perr) && snap_val.is_array() && snap_val.arr_val.size() == 1);
    CHECK(snap_val.arr_val[0].find("owner")->str_val == "mod_a");

    // Bound value round-trip + callback + poll_events_json
    store.apply_bound_value("mod_a", "doc_1", "panel", "tgl_1", "enabled", JsonValue::make_bool(true), "change");
    store.apply_xy_value("mod_a", "doc_1", "panel", "xy_1", "px", "py", 0.25f, 0.75f);
    CHECK(store.has_pending_callbacks());
    store.dispatch_pending();
    CHECK(cap.events.size() == 2);
    CHECK(cap.events[0].find("doc_1:panel:tgl_1:change:") == 0);
    CHECK(cap.events[1].find("\"x\":0.25") != std::string::npos);

    // Non-destructive size query on poll_events_json
    CHECK(svc->poll_events_json(svc->context, "other_mod", nullptr, 0) == 0);
    const size_t ev_need = svc->poll_events_json(svc->context, "mod_a", nullptr, 0);
    CHECK(ev_need > 10);
    char tiny[4]{};
    CHECK(svc->poll_events_json(svc->context, "mod_a", tiny, sizeof(tiny)) == ev_need); // still queued!
    std::string ev_buf(ev_need, '\0');
    CHECK(svc->poll_events_json(svc->context, "mod_a", ev_buf.data(), ev_buf.size()) == ev_need);
    CHECK(svc->poll_events_json(svc->context, "mod_a", nullptr, 0) == 0); // drained!

    JsonValue ev_arr;
    CHECK(parse_json(ev_buf.c_str(), ev_arr, perr) && ev_arr.is_array() && ev_arr.arr_val.size() == 2);

    // Escape closes closable interactive surface
    store.close_closable_interactive_surfaces();
    CHECK(!store.has_interactive_surface());
    CHECK(svc->get_surface_visible(svc->context, "mod_a", "doc_1", "panel") == 0);

    // Unmount
    CHECK(svc->unmount(svc->context, "mod_a", "doc_1") == 1);
    CHECK(svc->unmount(svc->context, "mod_a", "doc_1") == 0);
    CHECK(svc->mount_json(svc->context, "mod_b", "d1", doc_json, "", nullptr, nullptr, err_buf, sizeof(err_buf)) == 1);
    CHECK(svc->mount_json(svc->context, "mod_b", "d2", doc_json, "", nullptr, nullptr, err_buf, sizeof(err_buf)) == 1);
    CHECK(svc->unmount_owner(svc->context, "mod_b") == 2);

    std::cout << "PASS store state binding, events, and C ABI\n";
}

void test_path_confinement_and_wic_decode() {
    namespace fs = std::filesystem;
    const fs::path temp_root = fs::temp_directory_path() / "bsx_custom_ui_test_assets";
    std::error_code ec;
    fs::remove_all(temp_root, ec);
    fs::create_directories(temp_root / "images", ec);
    fs::create_directories(temp_root / "fonts", ec);

    const std::string root_u8 = temp_root.u8string();
    fs::path resolved;
    std::string err;

    // Valid confined paths
    CHECK(resolve_confined_asset_path(root_u8, "images/frame.png", AssetKind::Image, resolved, &err));
    CHECK(resolve_confined_asset_path(root_u8, "fonts/custom.ttf", AssetKind::Font, resolved, &err));
    CHECK(resolve_confined_asset_path(root_u8, "fonts/custom.otf", AssetKind::Font, resolved, &err));

    // Reject traversal, absolute, drive, UNC, and bad extensions
    CHECK(!resolve_confined_asset_path(root_u8, "../escape.png", AssetKind::Image, resolved, &err));
    CHECK(!resolve_confined_asset_path(root_u8, "images/../../escape.png", AssetKind::Image, resolved, &err));
    CHECK(!resolve_confined_asset_path(root_u8, "images\\..\\..\\escape.png", AssetKind::Image, resolved, &err));
    CHECK(!resolve_confined_asset_path(root_u8, "C:/Windows/Fonts/arial.ttf", AssetKind::Font, resolved, &err));
    CHECK(!resolve_confined_asset_path(root_u8, "\\\\server\\share\\x.png", AssetKind::Image, resolved, &err));
    CHECK(!resolve_confined_asset_path(root_u8, "/abs/path.png", AssetKind::Image, resolved, &err));
    CHECK(!resolve_confined_asset_path(root_u8, "images/evil.exe", AssetKind::Image, resolved, &err));
    CHECK(!resolve_confined_asset_path(root_u8, "fonts/notafont.png", AssetKind::Font, resolved, &err));
    CHECK(!resolve_confined_asset_path("", "images/frame.png", AssetKind::Image, resolved, &err));

    // Create a minimal valid 2x2 24-bit BMP and decode through WIC
    const fs::path bmp_path = temp_root / "images" / "tiny.bmp";
    {
        // 14-byte BITMAPFILEHEADER + 40-byte BITMAPINFOHEADER + 16 bytes pixel data (2 rows * 8 bytes padded)
        const uint8_t bmp[70] = {
            'B', 'M', 70, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
            40, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 24, 0,
            0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            // Bottom row (BGR): pixel(0,1)=Blue(255,0,0), pixel(1,1)=Green(0,255,0), 2 pad bytes
            255, 0, 0, 0, 255, 0, 0, 0,
            // Top row (BGR): pixel(0,0)=Red(0,0,255), pixel(1,0)=White(255,255,255), 2 pad bytes
            0, 0, 255, 255, 255, 255, 0, 0
        };
        std::ofstream ofs(bmp_path, std::ios::binary);
        ofs.write(reinterpret_cast<const char*>(bmp), sizeof(bmp));
    }
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> rgba;
    CHECK(decode_image_rgba_wic(bmp_path, w, h, rgba, &err));
    CHECK(w == 2u && h == 2u && rgba.size() == 16u);
    // Top-left pixel (0,0) should be Red (R=255, G=0, B=0, A=255)
    CHECK(rgba[0] == 255u && rgba[1] == 0u && rgba[2] == 0u && rgba[3] == 255u);
    // Top-right pixel (1,0) should be White
    CHECK(rgba[4] == 255u && rgba[5] == 255u && rgba[6] == 255u && rgba[7] == 255u);

    fs::remove_all(temp_root, ec);
    std::cout << "PASS path confinement and WIC image decoding\n";
}

void test_geometry_math() {
    // 1. 9-slice UV math
    const auto quads = compute_nine_slice_quads(10.0f, 20.0f, 110.0f, 80.0f, 64.0f, 64.0f, 16.0f, 8.0f, 16.0f, 8.0f);
    CHECK(quads.size() == 9);
    // Top-left corner
    CHECK(std::fabs(quads[0].x0 - 10.0f) < 0.01f && std::fabs(quads[0].x1 - 26.0f) < 0.01f);
    CHECK(std::fabs(quads[0].u0 - 0.0f) < 0.001f && std::fabs(quads[0].u1 - 0.25f) < 0.001f);
    CHECK(std::fabs(quads[0].v0 - 0.0f) < 0.001f && std::fabs(quads[0].v1 - 0.125f) < 0.001f);
    // Center stretch quad
    CHECK(std::fabs(quads[4].x0 - 26.0f) < 0.01f && std::fabs(quads[4].x1 - 94.0f) < 0.01f);
    CHECK(std::fabs(quads[4].u0 - 0.25f) < 0.001f && std::fabs(quads[4].u1 - 0.75f) < 0.001f);
    // Cramped box clamps margins proportionally without inverted rects
    const auto cramped = compute_nine_slice_quads(0.0f, 0.0f, 16.0f, 10.0f, 64.0f, 64.0f, 16.0f, 8.0f, 16.0f, 8.0f);
    CHECK(!cramped.empty());
    for (const auto& q : cramped) {
        CHECK(q.x1 > q.x0 && q.y1 > q.y0);
    }

    // 2. Radial sector hit math (4 sectors starting at -90 deg: 0=top-right, 1=bottom-right, 2=bottom-left, 3=top-left)
    CHECK(hit_test_radial_sector(100.0f, 100.0f, 100.0f, 100.0f, 30.0f, 100.0f, 4) == -1); // inside deadzone
    CHECK(hit_test_radial_sector(250.0f, 100.0f, 100.0f, 100.0f, 30.0f, 100.0f, 4) == -1); // outside ring
    CHECK(hit_test_radial_sector(140.0f, 60.0f, 100.0f, 100.0f, 30.0f, 100.0f, 4, -90.0f) == 0);
    CHECK(hit_test_radial_sector(140.0f, 140.0f, 100.0f, 100.0f, 30.0f, 100.0f, 4, -90.0f) == 1);
    CHECK(hit_test_radial_sector(60.0f, 140.0f, 100.0f, 100.0f, 30.0f, 100.0f, 4, -90.0f) == 2);
    CHECK(hit_test_radial_sector(60.0f, 60.0f, 100.0f, 100.0f, 30.0f, 100.0f, 4, -90.0f) == 3);

    // 3. Anchor layout math
    const UiRect tl = compute_anchor_rect(UiAnchor::TopLeft, 20, 30, false, 0, false, 0, 200, 100, 1920, 1080, 1.0f);
    CHECK(std::fabs(tl.x - 20.0f) < 0.01f && std::fabs(tl.y - 30.0f) < 0.01f);
    const UiRect ctr = compute_anchor_rect(UiAnchor::Center, 0, 0, false, 0, false, 0, 400, 200, 1920, 1080, 1.0f);
    CHECK(std::fabs(ctr.x - 760.0f) < 0.01f && std::fabs(ctr.y - 440.0f) < 0.01f);
    const UiRect br = compute_anchor_rect(UiAnchor::BottomRight, -10, -20, false, 0, false, 0, 200, 100, 1920, 1080, 1.0f);
    CHECK(std::fabs(br.x - 1710.0f) < 0.01f && std::fabs(br.y - 960.0f) < 0.01f);
    const UiRect pct = compute_anchor_rect(UiAnchor::TopLeft, 0, 0, true, 0.25f, true, 0.5f, 100, 50, 1000, 800, 1.0f);
    CHECK(std::fabs(pct.x - 250.0f) < 0.01f && std::fabs(pct.y - 400.0f) < 0.01f);

    std::cout << "PASS 9-slice UV, radial sector hit, and anchor layout math\n";
}

void test_headless_imgui_render_all_widgets() {
    ImGuiContext* ctx = ImGui::CreateContext();
    CHECK(ctx != nullptr);
    ImGui::SetCurrentContext(ctx);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1920.0f, 1080.0f);
    io.DeltaTime = 1.0f / 60.0f;
    unsigned char* pixels = nullptr;
    int tw = 0, th = 0;
    io.Fonts->AddFontDefault();
    io.Fonts->GetTexDataAsRGBA32(&pixels, &tw, &th);
    CHECK(pixels != nullptr && tw > 0 && th > 0);
    io.Fonts->SetTexID(static_cast<ImTextureID>(1));

    const char* kitchen_sink_json = R"({
        "schema": "bsx.ui/1",
        "id": "kitchen_sink",
        "title": "Kitchen Sink",
        "theme": {
            "preset": "glass_cyber",
            "accent": "#22E0DC",
            "accent_secondary": "#9A52F5"
        },
        "state": {
            "god_mode": true,
            "speed": 1.75,
            "mode": "Photo",
            "preset_opt": "High",
            "tint": "#FF4488FF",
            "tag": "Kliff",
            "hk": "Ctrl+F8",
            "cam_x": 0.4,
            "cam_y": 0.6,
            "hp": 0.82,
            "stamina": 64
        },
        "surfaces": [
            {
                "id": "main_win",
                "kind": "window",
                "title": "All Controls",
                "anchor": "top_left",
                "x": 24, "y": 24, "w": 420, "h": 760,
                "animation": {"enter": "slide_right", "duration_ms": 150},
                "children": [
                    {"id": "h1", "kind": "heading", "text": "Header"},
                    {"id": "b1", "kind": "badge", "text": "v1.0"},
                    {"id": "l1", "kind": "label", "text": "Status label", "tooltip": "Info"},
                    {"id": "d1", "kind": "divider"},
                    {"id": "row1", "kind": "row", "children": [
                        {"id": "btn_p", "kind": "button", "label": "Primary", "variant": "primary", "action": "go"},
                        {"id": "btn_s", "kind": "button", "label": "Secondary", "variant": "secondary"},
                        {"id": "btn_g", "kind": "button", "label": "Ghost", "variant": "ghost"},
                        {"id": "btn_d", "kind": "button", "label": "Danger", "variant": "danger"}
                    ]},
                    {"id": "card1", "kind": "card", "title": "Settings Card", "children": [
                        {"id": "tgl1", "kind": "toggle", "label": "God Mode", "bind": "god_mode"},
                        {"id": "sld1", "kind": "slider", "label": "Speed", "min": 0.5, "max": 5.0, "step": 0.25, "format": "%.2fx", "bind": "speed"},
                        {"id": "seg1", "kind": "segmented", "label": "Mode", "options": ["Normal", "Photo", "Cinematic"], "bind": "mode"},
                        {"id": "dd1", "kind": "dropdown", "label": "Quality", "options": ["Low", "Med", "High"], "bind": "preset_opt"},
                        {"id": "col1", "kind": "color", "label": "Tint", "bind": "tint"},
                        {"id": "inp1", "kind": "input", "label": "Tag", "placeholder": "Enter tag", "bind": "tag"},
                        {"id": "hk1", "kind": "hotkey", "label": "Toggle Key", "bind": "hk"}
                    ]},
                    {"id": "tabs1", "kind": "tabs", "children": [
                        {"id": "tab_a", "kind": "tab", "title": "Gauges", "children": [
                            {"id": "grid1", "kind": "grid", "columns": 2, "children": [
                                {"id": "ring1", "kind": "ring", "label": "HP", "radius": 36, "thickness": 7, "glow": true, "bind": "hp", "fill_color": "#E03848", "fill_gradient_end": "#FF9838"},
                                {"id": "xy1", "kind": "xy_pad", "label": "Camera", "w": 140, "h": 90, "bind_x": "cam_x", "bind_y": "cam_y"}
                            ]},
                            {"id": "bar1", "kind": "bar", "label": "Stamina", "min": 0, "max": 100, "ticks": 5, "bind": "stamina"}
                        ]},
                        {"id": "tab_b", "kind": "tab", "title": "Shapes", "children": [
                            {"id": "sec1", "kind": "section", "title": "Vector Shapes", "children": [
                                {"id": "scr1", "kind": "scroll", "h": 90, "children": [
                                    {"id": "stk1", "kind": "stack", "w": 240, "h": 80, "children": [
                                        {"id": "sh_rect", "kind": "shape", "shape": "rect", "x": 0, "y": 0, "w": 60, "h": 30},
                                        {"id": "sh_circ", "kind": "shape", "shape": "circle", "x": 70, "y": 0, "radius": 18},
                                        {"id": "sh_arc", "kind": "shape", "shape": "arc", "x": 115, "y": 0, "radius": 16, "start_angle": -90, "end_angle": 120},
                                        {"id": "sh_line", "kind": "shape", "shape": "line", "x": 0, "y": 42, "x2": 100, "y2": 20},
                                        {"id": "sh_poly", "kind": "shape", "shape": "polygon", "x": 110, "y": 40, "points": [[0,0],[30,10],[15,30]]},
                                        {"id": "sh_glow", "kind": "shape", "shape": "glow_ring", "x": 165, "y": 0, "radius": 20}
                                    ]}
                                ]}
                            ]}
                        ]}
                    ]},
                    {"id": "sp1", "kind": "spacer", "h": 8},
                    {"id": "img1", "kind": "image", "image": "ui/banner.png", "w": 120, "h": 48},
                    {"id": "img_ns", "kind": "image", "w": 120, "h": 48, "nine_slice": {"image": "ui/frame.png", "l": 8, "t": 8, "r": 8, "b": 8}}
                ]
            },
            {
                "id": "shapes_card",
                "kind": "card",
                "title": "Shapes Card",
                "anchor": "top_right",
                "x": -24, "y": 24, "w": 300, "h": 240,
                "children": [
                    {"id": "sec_vis", "kind": "section", "title": "Vector Shapes", "default_open": true, "children": [
                        {"id": "scr_vis", "kind": "scroll", "h": 140, "children": [
                            {"id": "stk_vis", "kind": "stack", "w": 240, "h": 90, "children": [
                                {"id": "sh_rect2", "kind": "shape", "shape": "rect", "x": 0, "y": 0, "w": 60, "h": 30},
                                {"id": "sh_circ2", "kind": "shape", "shape": "circle", "x": 70, "y": 0, "radius": 18},
                                {"id": "sh_arc2", "kind": "shape", "shape": "arc", "x": 115, "y": 0, "radius": 16, "start_angle": -90, "end_angle": 120},
                                {"id": "sh_line2", "kind": "shape", "shape": "line", "x": 0, "y": 42, "x2": 100, "y2": 20},
                                {"id": "sh_poly2", "kind": "shape", "shape": "polygon", "x": 110, "y": 40, "points": [[0,0],[30,10],[15,30]]},
                                {"id": "sh_glow2", "kind": "shape", "shape": "glow_ring", "x": 165, "y": 0, "radius": 20}
                            ]}
                        ]}
                    ]}
                ]
            },
            {
                "id": "hud_strip",
                "kind": "hud",
                "anchor": "bottom_center",
                "y": -24, "w": 260, "h": 60,
                "children": [
                    {"id": "hud_bar", "kind": "bar", "label": "HP", "bind": "hp"}
                ]
            },
            {
                "id": "wheel",
                "kind": "radial",
                "title": "Quick Wheel",
                "anchor": "center",
                "w": 320, "h": 320,
                "animation": {"enter": "scale", "duration_ms": 120},
                "children": [
                    {
                        "id": "rad1",
                        "kind": "radial_menu",
                        "label": "Actions",
                        "inner_radius": 44,
                        "outer_radius": 124,
                        "gap_deg": 4,
                        "items": [
                            {"id": "heal", "label": "Heal", "sublabel": "Potion", "color": "#38D478", "action": "heal"},
                            {"id": "horse", "label": "Mount", "sublabel": "Whistle", "color": "#E6A832", "action": "mount"},
                            {"id": "photo", "label": "Photo", "sublabel": "Camera", "color": "#3AA8F2", "action": "photo"},
                            {"id": "camp", "label": "Camp", "sublabel": "Rest", "color": "#E04452", "action": "camp"}
                        ]
                    }
                ]
            }
        ]
    })";

    CustomUiStore store;
    std::string err;
    CHECK(store.mount_json("test_owner", "sink", kitchen_sink_json, "", nullptr, nullptr, &err));
    CHECK(store.has_visible_surface() && store.has_interactive_surface());

    CustomUiRenderer renderer;
    CustomUiRenderEnv env{};
    env.viewport_w = 1920.0f;
    env.viewport_h = 1080.0f;
    env.ui_scale = 1.0f;
    env.dt = 1.0f / 60.0f;
    env.interactive_allowed = true;
    env.resolve_texture = [](void*, const char*) -> CustomUiTextureRef {
        return {static_cast<ImTextureID>(1), 64.0f, 64.0f};
    };

    // Run 4 frames so enter animations advance and card heights settle cleanly.
    int total_vtx = 0;
    int total_idx = 0;
    for (int f = 0; f < 4; ++f) {
        ImGui::NewFrame();
        renderer.render(store, env);
        ImGui::Render();
        const ImDrawData* dd = ImGui::GetDrawData();
        CHECK(dd != nullptr && dd->Valid);
        total_vtx = dd->TotalVtxCount;
        total_idx = dd->TotalIdxCount;
    }
    CHECK(total_vtx > 500 && total_idx > 500);

    // Regression: radial_menu click + release must emit exactly ONE "select" event (not two).
    {
        CustomUiStore rstore;
        const char* rjson = R"JSON({
            "schema": "bsx.ui/1",
            "id": "rad_click_test",
            "surfaces": [{
                "id": "wheel",
                "kind": "radial",
                "anchor": "center",
                "w": 320, "h": 320,
                "animation": {"enter": "none", "duration_ms": 0},
                "children": [{
                    "id": "rad1",
                    "kind": "radial_menu",
                    "center_label": "Hub",
                    "inner_radius": 40,
                    "outer_radius": 120,
                    "items": [
                        {"id": "s0", "label": "TopRight", "action": "act0"},
                        {"id": "s1", "label": "BotRight", "action": "act1"},
                        {"id": "s2", "label": "BotLeft", "action": "act2"},
                        {"id": "s3", "label": "TopLeft", "action": "act3"}
                    ]
                }]
            }]
        })JSON";
        std::string rerr;
        CHECK(rstore.mount_json("rad_mod", "rad_doc", rjson, "", nullptr, nullptr, &rerr));
        CustomUiRenderer rrend;
        // Center of 1920x1080 is (960, 540); sector 0 is top-right (+60, -60 from center).
        io.AddMousePosEvent(1020.0f, 480.0f);
        // Frame 1: settle hover
        ImGui::NewFrame(); rrend.render(rstore, env); ImGui::Render();
        // Frame 2: mouse down
        io.AddMouseButtonEvent(0, true);
        ImGui::NewFrame(); rrend.render(rstore, env); ImGui::Render();
        CHECK(rstore.poll_events_json("rad_mod", nullptr, 0) == 0);
        // Frame 3: mouse release -> emits exactly 1 select event
        io.AddMouseButtonEvent(0, false);
        ImGui::NewFrame(); rrend.render(rstore, env); ImGui::Render();
        const size_t ev_need = rstore.poll_events_json("rad_mod", nullptr, 0);
        CHECK(ev_need > 2);
        std::string ev_str(ev_need, '\0');
        CHECK(rstore.poll_events_json("rad_mod", ev_str.data(), ev_str.size()) == ev_need);
        JsonValue ev_arr;
        std::string perr;
        CHECK(parse_json(ev_str.c_str(), ev_arr, perr) && ev_arr.is_array() && ev_arr.arr_val.size() == 1);
        CHECK(ev_arr.arr_val[0].find("kind")->str_val == "select");
        CHECK(ev_arr.arr_val[0].find("payload")->find("item_id")->str_val == "s0");
    }

    ImGui::DestroyContext(ctx);
    std::cout << "PASS headless ImGui render pass across all widget kinds (vtx=" << total_vtx << ", idx=" << total_idx << ")\n";
}

} // namespace

int main() {
    try {
        test_json_parser_and_serializer();
        test_schema_validation_and_inheritance();
        test_expression_evaluator();
        test_store_state_and_events();
        test_path_confinement_and_wic_decode();
        test_geometry_math();
        test_headless_imgui_render_all_widgets();
        std::cout << "PASS bsx_overlay_custom_ui_tests\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
