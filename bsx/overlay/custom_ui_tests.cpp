// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "custom_ui_renderer.hpp"
#include "custom_ui_schema.hpp"
#include "overlay.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <cmath>
#include <cstdlib>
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

    CHECK(resolve_theme_preset("").padding == 12);
    CHECK(resolve_theme_preset("CDAL").radius == 4);
    CHECK(resolve_theme_preset("  Studio-Light ").padding == 24);
    CHECK(resolve_theme_preset("Tactical").preset == "slate_neutral");
    CHECK(resolve_theme_preset("Neon").shadow_size == 18);

    // Resolve links once against the document palette, including accent
    // overrides. A literal paint and content beginning with '$' stay intact.
    const std::string linked_json = R"JSON({
        "schema":"bsx.ui/1", "id":"linked",
        "theme":{"preset":"studio_light","accent":"#080A0C"},
        "surfaces":[{"id":"photo","kind":"card","children":[
          {"id":"plate","kind":"shape","shape":"rect","fill":"$surface","stroke":"#512233"},
          {"id":"title","kind":"label","text":"$surface","style":{"color":"$text"}},
          {"id":"apply","kind":"button","style":{"bg":"$accent","color":"$on_accent"}},
          {"id":"amount","kind":"slider","track_color":"$track"}
        ]}]
    })JSON";
    CustomUiDoc linked;
    CHECK(parse_custom_ui_doc(linked_json, "mod", "linked", "", linked, err));
    CHECK(linked.theme.surface.r > .8f && linked.theme.text.r < .3f);
    const auto& nodes = linked.surfaces.at(0).children;
    CHECK(nodes.at(0).fill_color.r == linked.theme.surface.r);
    CHECK(std::fabs(nodes.at(0).stroke_color.r - 81.f / 255.f) < .001f);
    CHECK(nodes.at(1).style.text.g == linked.theme.text.g);
    CHECK(nodes.at(2).style.bg.b == linked.theme.accent.b);
    CHECK(nodes.at(2).style.text.g == 1.f);
    CHECK(nodes.at(3).track_color.r < linked.theme.surface.r);
    CHECK(nodes.at(3).track_color.r > linked.theme.text.r);
    CHECK(ui_ink_on(linked.theme.surface).r < .1f);
    for (const auto& k : {"$surface", "#080A0C"}) {
        std::string bad = linked_json;
        bad.replace(bad.find(k), std::string(k).size(), "$misspelled");
        CustomUiDoc rejected;
        CHECK(!parse_custom_ui_doc(bad, "mod", "linked", "", rejected, err));
        CHECK(!err.empty());
    }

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

    const char* design = R"JSON({"schema":"bsx.ui/1","surfaces":[{"id":"s","w_pct":0.5,"h_pct":0.25,
      "style":{"edge":"cut","corners":[1,12,3,14],"border_edges":"tr","stroke_style":"dashed","gradient_angle":120},
      "children":[{"kind":"button","id":"hit","hide_label":true,"style":{"text_overflow":"shrink","vertical_align":"bottom"},"set_state":{"controls.gain":0.4,"ready":true}},
        {"kind":"shape","id":"curve","shape_kind":"bezier","points":[[0,10],[4,4],[12,7],[20,5]]},
        {"kind":"ring","id":"iris","face":"iris","pointer":"line","blades":10,"floating":true,
         "thumb_size":8,"reverse":true,"response":2,"segments":22,"segment_gap":3,"round_caps":true},
        {"kind":"slider","id":"trim","track_style":"ruler","thumb":"fader","thumb_src":"assets/fader.png",
         "flex":2,"offset_x":-10,"offset_y":12},
        {"kind":"toggle","id":"on","switch_style":"rocker","hidden":true},
        {"kind":"chart","id":"activity","plot":"area","samples":[1,3,7],"compare":[4,2],
         "data_bind":"cpu","markers":true,"colors":["#AB1223FF"],"grid_lines":2},
        {"kind":"icon","id":"sound","icon":"audio"},
        {"kind":"button","id":"step","icon":"plus","selected_when":"state.open","toggle_state":"open",
         "step_state":{"key":"page","by":2,"min":0,"max":5,"wrap":true},
         "style":{"selected_bg":"#0044FF","selected_color":"#121212"}}]}]})JSON";
    CHECK(parse_custom_ui_doc(design, "mod", "design", "", adoc, err));
    const auto& panel = adoc.surfaces[0];
    CHECK(panel.w_pct == .5f && panel.h_pct == .25f && panel.style.edge == "cut");
    CHECK(panel.style.corners && panel.style.corners->at(3) == 14.f);
    CHECK(panel.style.border_edges == "tr" && panel.style.stroke_style == "dashed");
    CHECK(panel.children[0].hide_label && panel.children[0].click_values.size() == 2);
    CHECK(panel.children[1].points.size() == 4);
    const auto& iris=panel.children[2];
    CHECK(panel.children[0].style.text_overflow=="shrink" && panel.children[0].style.vertical_align=="bottom");
    CHECK(iris.face=="iris" && iris.pointer=="line" && iris.blades==10 && iris.floating);
    CHECK(iris.reverse && iris.response==2 && iris.segments==22 && iris.segment_gap==3 && iris.round_caps && iris.thumb_size==8);
    const auto& trim=panel.children[3];
    CHECK(trim.track_style=="ruler" && trim.thumb=="fader" && trim.thumb_src=="assets/fader.png");
    CHECK(trim.flex==2 && trim.offset_x==-10 && trim.offset_y==12);
    CHECK(panel.children[4].switch_style=="rocker" && panel.children[4].hidden);
    const auto& chart = panel.children[5];
    CHECK(chart.kind == UiNodeKind::Chart && chart.plot=="area" && chart.data_bind=="cpu");
    CHECK(chart.samples.size()==3 && chart.samples[2]==7 && chart.compare.size()==2 && chart.grid_lines==2);
    CHECK(chart.colors.size()==1 && panel.children[6].kind==UiNodeKind::Icon && panel.children[6].icon=="audio");
    const auto& step = panel.children[7];
    CHECK(step.toggle_state=="open" && step.step_state=="page" && step.increment==2 && step.ceiling==5 && step.wrap);
    CHECK(step.style.selected_color.set && step.style.selected_bg.set && step.selected_when=="state.open");
    JsonValue stats;
    CHECK(parse_json(R"({"cpu":[9,17]})",stats,err));
    CHECK(resolve_state_path(stats,"state.cpu.1") && resolve_state_path(stats,"state.cpu.1")->as_number()==17);
    CHECK(!resolve_state_path(stats,"cpu.2") && !resolve_state_path(stats,"cpu.bad"));
    set_state_path(stats, "state.cpu.1", JsonValue::make_number(42));
    set_state_path(stats, "cpu.broken", JsonValue::make_number(888));
    set_state_path(stats, "cpu.1.invalid", JsonValue::make_number(888));
    set_state_path(stats, "cpu.22", JsonValue::make_number(888));
    CHECK(stats.find("cpu") && stats.find("cpu")->is_array() && stats.find("cpu")->arr_val.size()==2);
    CHECK(resolve_state_path(stats,"cpu.1") && resolve_state_path(stats,"cpu.1")->as_number()==42);
    CHECK(resolve_state_path(stats,"cpu.0") && resolve_state_path(stats,"cpu.0")->as_number()==9);
    set_state_path(stats, "page.info.label", JsonValue::make_string("GPU"));
    CHECK(resolve_state_path(stats,"page.info.label") && resolve_state_path(stats,"page.info.label")->str_val=="GPU");
    for (const auto& bad : {R"({"kind":"button","set_state":{"bad..path":3}})",
                            R"({"kind":"chart","plot":"nope"})",
                            R"({"kind":"chart","samples":[3,"4"]})",
                            R"({"kind":"chart","colors":["nope"]})",
                            R"({"kind":"button","step_state":{"key":"x","by":0}})",
                            R"({"kind":"button","toggle_state":"bad..path"})",
                            R"({"kind":"label","style":{"corners":[1,2]}})",
                            R"({"kind":"label","style":{"text_overflow":"invalid"}})",
                            R"({"kind":"heading","style":{"vertical_align":"invalid"}})",
                            R"({"kind":"ring","face":"unknown"})",
                            R"({"kind":"slider","track_style":"unknown"})",
                            R"({"kind":"slider","thumb":"unknown"})",
                            R"({"kind":"toggle","switch_style":"unknown"})",
                            R"({"kind":"shape","shape_kind":"bezier","points":[[0,1]]})"}) {
        const auto invalid_doc = std::string(R"({"schema":"bsx.ui/1","surfaces":[{"id":"s","children":[)") + bad + "]}]}";
        CHECK(!parse_custom_ui_doc(invalid_doc, "mod", "bad", "", adoc, err));
    }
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
    CHECK(resolve_confined_asset_path(root_u8, "images/modern.webp", AssetKind::Image, resolved, &err));
    CHECK(resolve_confined_asset_path(root_u8, "fonts/custom.ttf", AssetKind::Font, resolved, &err));
    CHECK(resolve_confined_asset_path(root_u8, "fonts/custom.otf", AssetKind::Font, resolved, &err));

    // Reject > 8 MiB file in both resolve_confined_asset_path and decode_image_rgba_wic
    const fs::path big_img = temp_root / "images" / "oversize.png";
    {
        std::ofstream ofs(big_img, std::ios::binary);
        ofs.seekp(static_cast<std::streamoff>(kMaxAssetFileBytes + 32));
        ofs.put('\0');
    }
    CHECK(!resolve_confined_asset_path(root_u8, "images/oversize.png", AssetKind::Image, resolved, &err));
    {
        uint32_t bw = 0, bh = 0;
        std::vector<uint8_t> brgba;
        CHECK(!decode_image_rgba_wic(big_img, bw, bh, brgba, &err));
    }

    // Reject directory junction (reparse point) inside asset root
    const fs::path ext_dir = fs::temp_directory_path() / "bsx_custom_ui_ext_target";
    fs::remove_all(ext_dir, ec);
    fs::create_directories(ext_dir, ec);
    { std::ofstream ofs(ext_dir / "secret.png", std::ios::binary); ofs << "PNG"; }
    const fs::path junc = temp_root / "linked";
    const std::string mkcmd = "cmd /c mklink /J \"" + junc.string() + "\" \"" + ext_dir.string() + "\" >nul 2>&1";
    if (std::system(mkcmd.c_str()) == 0) {
        CHECK(is_reparse_point_path(junc));
        CHECK(!resolve_confined_asset_path(root_u8, "linked/secret.png", AssetKind::Image, resolved, &err));
        const std::string rmcmd = "cmd /c rmdir \"" + junc.string() + "\" >nul 2>&1";
        (void)std::system(rmcmd.c_str());
    }
    fs::remove_all(ext_dir, ec);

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

    // Magic-byte validation: BMP bytes disguised as .png, plus bad magic for .jpg/.bmp/.webp, must fail before WIC
    {
        const fs::path img_dir = temp_root / "images";
        const fs::path fake_png = img_dir / "disguised.png";
        fs::copy_file(bmp_path, fake_png, fs::copy_options::overwrite_existing, ec);
        CHECK(!ec);
        std::string merr;
        uint32_t mw = 0, mh = 0;
        std::vector<uint8_t> mrgba;
        CHECK(!decode_image_rgba_wic(fake_png, mw, mh, mrgba, &merr));
        CHECK(merr.find("header") != std::string::npos);

        const fs::path bad_jpg = img_dir / "bad.jpg";
        {
            std::ofstream f(bad_jpg, std::ios::binary);
            f << "GIF89a123456";
        }
        merr.clear();
        CHECK(!decode_image_rgba_wic(bad_jpg, mw, mh, mrgba, &merr));
        CHECK(merr.find("header") != std::string::npos);

        const fs::path bad_webp = img_dir / "bad.webp";
        {
            std::ofstream f(bad_webp, std::ios::binary);
            f << "RIFF1234WAVE";
        }
        merr.clear();
        CHECK(!decode_image_rgba_wic(bad_webp, mw, mh, mrgba, &merr));
        CHECK(merr.find("header") != std::string::npos);
    }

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

void test_scroll_and_sharp_radius_rendering() {
    ImGuiContext* ctx = ImGui::CreateContext();
    CHECK(ctx != nullptr);
    ImGui::SetCurrentContext(ctx);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0f, 460.0f);
    io.DeltaTime = 1.0f / 60.0f;
    unsigned char* pixels = nullptr;
    int tw = 0, th = 0;
    io.Fonts->AddFontDefault();
    io.Fonts->GetTexDataAsRGBA32(&pixels, &tw, &th);
    CHECK(pixels != nullptr && tw > 0 && th > 0);
    io.Fonts->SetTexID(static_cast<ImTextureID>(1));

    CustomUiRenderEnv env{};
    env.viewport_w = 1280.0f;
    env.viewport_h = 460.0f;
    env.ui_scale = 1.0f;
    env.dt = 1.0f / 60.0f;
    env.interactive_allowed = true;

    // 1. Tall drawer (fixed h=280) and tall auto-height window must auto-scroll inside ##cui_scroll
    // so bottom controls like 2D Focal Vector never clip; short auto-height window stays snug.
    {
        const char* scroll_json = R"JSON({
            "schema": "bsx.ui/1",
            "id": "scroll_doc",
            "title": "Scroll Test",
            "theme": {"preset": "crimson_dark", "radius": 2, "border_width": 1, "shadow_size": 0, "shadow_alpha": 0},
            "state": {"t1": true, "t2": false, "s1": 0.5, "fx": 0.5, "fy": 0.5},
            "surfaces": [
                {
                    "id": "tall_drawer",
                    "kind": "drawer",
                    "title": "Photo Drawer",
                    "anchor": "top_left",
                    "x": 16, "y": 16, "w": 340, "h": 280,
                    "animation": {"enter": "none", "duration_ms": 0},
                    "children": [
                        {"id": "tg1", "kind": "toggle", "label": "Toggle 1", "bind": "t1"},
                        {"id": "tg2", "kind": "toggle", "label": "Toggle 2", "bind": "t2"},
                        {"id": "tg3", "kind": "toggle", "label": "Toggle 3", "bind": "t1"},
                        {"id": "tg4", "kind": "toggle", "label": "Toggle 4", "bind": "t2"},
                        {"id": "sl1", "kind": "slider", "label": "Exposure", "min": 0, "max": 2, "bind": "s1"},
                        {"id": "sl2", "kind": "slider", "label": "Contrast", "min": 0, "max": 2, "bind": "s1"},
                        {"id": "sl3", "kind": "slider", "label": "Aperture", "min": 0, "max": 2, "bind": "s1"},
                        {"id": "sl4", "kind": "slider", "label": "Focal Length", "min": 0, "max": 2, "bind": "s1"},
                        {"id": "xy_focal", "kind": "xy_pad", "label": "2D Focal Vector", "h": 160, "bind_x": "fx", "bind_y": "fy"}
                    ]
                },
                {
                    "id": "tall_auto_win",
                    "kind": "window",
                    "title": "Auto Tall Window",
                    "anchor": "top_center",
                    "y": 16, "w": 340,
                    "animation": {"enter": "none", "duration_ms": 0},
                    "children": [
                        {"id": "at1", "kind": "toggle", "label": "Opt 1", "bind": "t1"},
                        {"id": "at2", "kind": "toggle", "label": "Opt 2", "bind": "t2"},
                        {"id": "as1", "kind": "slider", "label": "Slider A", "min": 0, "max": 1, "bind": "s1"},
                        {"id": "as2", "kind": "slider", "label": "Slider B", "min": 0, "max": 1, "bind": "s1"},
                        {"id": "as3", "kind": "slider", "label": "Slider C", "min": 0, "max": 1, "bind": "s1"},
                        {"id": "as4", "kind": "slider", "label": "Slider D", "min": 0, "max": 1, "bind": "s1"},
                        {"id": "as5", "kind": "slider", "label": "Slider E", "min": 0, "max": 1, "bind": "s1"},
                        {"id": "axy", "kind": "xy_pad", "label": "2D Focal Vector", "h": 160, "bind_x": "fx", "bind_y": "fy"}
                    ]
                },
                {
                    "id": "short_auto_win",
                    "kind": "window",
                    "title": "Short Window",
                    "anchor": "top_right",
                    "x": -16, "y": 16, "w": 280,
                    "animation": {"enter": "none", "duration_ms": 0},
                    "children": [
                        {"id": "sh1", "kind": "label", "text": "Compact line 1"},
                        {"id": "sh2", "kind": "label", "text": "Compact line 2"}
                    ]
                }
            ]
        })JSON";

        CustomUiStore store;
        std::string err;
        CHECK(store.mount_json("scroll_owner", "scroll_doc", scroll_json, "", nullptr, nullptr, &err));
        CustomUiRenderer renderer;
        for (int f = 0; f < 4; ++f) {
            ImGui::NewFrame();
            renderer.render(store, env);
            ImGui::Render();
            const ImDrawData* dd = ImGui::GetDrawData();
            CHECK(dd != nullptr && dd->Valid);
        }

        auto find_scroll_child = [&](const char* surface_id) -> ImGuiWindow* {
            const std::string needle = std::string(surface_id) + "/##cui_scroll";
            for (ImGuiWindow* w : GImGui->Windows) {
                if (w && w->Name && std::strstr(w->Name, needle.c_str()) != nullptr) {
                    return w;
                }
            }
            return nullptr;
        };
        ImGuiWindow* drawer_child = find_scroll_child("tall_drawer");
        ImGuiWindow* auto_tall_child = find_scroll_child("tall_auto_win");
        ImGuiWindow* short_child = find_scroll_child("short_auto_win");
        if (drawer_child && auto_tall_child && short_child) {
            std::cout << "  scroll_max: drawer=" << drawer_child->ScrollMax.y
                      << " auto_tall=" << auto_tall_child->ScrollMax.y
                      << " short=" << short_child->ScrollMax.y << "\n";
        }
        CHECK(drawer_child != nullptr && drawer_child->ScrollMax.y > 100.0f);
        CHECK(auto_tall_child != nullptr && auto_tall_child->ScrollMax.y > 40.0f);
        CHECK(short_child != nullptr && short_child->ScrollMax.y <= 1.0f);
    }

    // 2. Sharp theme.radius <= 4.0f renders crisp rectangular toggles/sliders/controls
    // rather than forced round iOS pills and circular knobs.
    {
        auto measure_toggle_slider_vtx = [&](int radius) -> int {
            const std::string json = std::string(R"JSON({
                "schema": "bsx.ui/1",
                "id": "rad_cmp",
                "theme": {"radius": )JSON") + std::to_string(radius) + R"JSON(, "border_width": 1, "shadow_size": 0, "shadow_alpha": 0},
                "state": {"on": true, "val": 0.5},
                "surfaces": [{
                    "id": "cmp_surf",
                    "kind": "window",
                    "title": "Cmp",
                    "anchor": "top_left",
                    "x": 20, "y": 20, "w": 300, "h": 180,
                    "animation": {"enter": "none", "duration_ms": 0},
                    "children": [
                        {"id": "t", "kind": "toggle", "label": "Sharp Switch", "bind": "on"},
                        {"id": "s", "kind": "slider", "label": "Sharp Slider", "min": 0, "max": 1, "bind": "val"}
                    ]
                }]
            })JSON";
            CustomUiStore st;
            std::string err;
            const std::string doc_id = "rad_cmp_" + std::to_string(radius);
            CHECK(st.mount_json("rad_mod", doc_id.c_str(), json.c_str(), "", nullptr, nullptr, &err));
            CustomUiRenderer rend;
            int vtx = 0;
            for (int f = 0; f < 3; ++f) {
                ImGui::NewFrame();
                rend.render(st, env);
                ImGui::Render();
                const ImDrawData* dd = ImGui::GetDrawData();
                CHECK(dd != nullptr && dd->Valid);
                vtx = dd->TotalVtxCount;
            }
            return vtx;
        };

        const int sharp0_vtx = measure_toggle_slider_vtx(0);
        const int rounded12_vtx = measure_toggle_slider_vtx(12);
        CHECK(sharp0_vtx > 0 && rounded12_vtx > 0);
        CHECK(sharp0_vtx < rounded12_vtx);

        // Full sharp CDAL Dark widget pass (radius: 2) renders cleanly
        const char* sharp_suite_json = R"JSON({
            "schema": "bsx.ui/1",
            "id": "sharp_suite",
            "theme": {
                "bg": "#0D1015",
                "surface": "#171B22",
                "border": "#2A2F38",
                "text": "#F1F2F4",
                "text_muted": "#A0A7B2",
                "accent": "#F04B60",
                "accent_secondary": "#D7263D",
                "radius": 2,
                "border_width": 1,
                "shadow_size": 0,
                "shadow_alpha": 0
            },
            "state": {"on": true, "val": 0.65, "seg": "B", "dd": "Low", "col": "#F04B60FF", "txt": "Sharp", "hk": "F8", "px": 0.4, "py": 0.6, "hp": 0.5},
            "surfaces": [{
                "id": "sharp_drawer",
                "kind": "drawer",
                "title": "CDAL Sharp",
                "anchor": "top_left",
                "x": 20, "y": 20, "w": 360, "h": 400,
                "animation": {"enter": "none", "duration_ms": 0},
                "children": [
                    {"id": "c1", "kind": "card", "title": "Controls", "children": [
                        {"id": "tg", "kind": "toggle", "label": "Enable", "bind": "on"},
                        {"id": "sl", "kind": "slider", "label": "Scale", "min": 0, "max": 1, "bind": "val"},
                        {"id": "sg", "kind": "segmented", "label": "Mode", "options": ["A", "B", "C"], "bind": "seg"},
                        {"id": "bp", "kind": "button", "label": "Apply", "variant": "primary"},
                        {"id": "bs", "kind": "button", "label": "Reset", "variant": "secondary"},
                        {"id": "bg", "kind": "badge", "text": "SHARP"},
                        {"id": "dd", "kind": "dropdown", "label": "Quality", "options": ["Low", "High"], "bind": "dd"},
                        {"id": "in", "kind": "input", "label": "Name", "bind": "txt"},
                        {"id": "cl", "kind": "color", "label": "Tint", "bind": "col"},
                        {"id": "hk", "kind": "hotkey", "label": "Bind", "bind": "hk"},
                        {"id": "br", "kind": "bar", "label": "Meter", "bind": "hp"},
                        {"id": "xy", "kind": "xy_pad", "label": "Focal", "h": 110, "bind_x": "px", "bind_y": "py"}
                    ]}
                ]
            }]
        })JSON";
        CustomUiStore sstore;
        std::string serr;
        CHECK(sstore.mount_json("sharp_mod", "sharp_suite", sharp_suite_json, "", nullptr, nullptr, &serr));
        CustomUiRenderer srend;
        int svtx = 0;
        for (int f = 0; f < 3; ++f) {
            ImGui::NewFrame();
            srend.render(sstore, env);
            ImGui::Render();
            const ImDrawData* dd = ImGui::GetDrawData();
            CHECK(dd != nullptr && dd->Valid);
            svtx = dd->TotalVtxCount;
        }
        CHECK(svtx > 200);
    }

    ImGui::DestroyContext(ctx);
    std::cout << "PASS drawer/window auto-scroll and sharp theme.radius rendering\n";
}

void test_extended_widgets_live_binding_and_skin_draw() {
    ImGuiContext* ctx = ImGui::CreateContext();
    CHECK(ctx != nullptr);
    ImGui::SetCurrentContext(ctx);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime = 1.0f / 60.0f;
    unsigned char* pixels = nullptr;
    int tw = 0, th = 0;
    io.Fonts->AddFontDefault();
    io.Fonts->GetTexDataAsRGBA32(&pixels, &tw, &th);
    CHECK(pixels != nullptr && tw > 0 && th > 0);
    io.Fonts->SetTexID(static_cast<ImTextureID>(1));

    // 1. Hydrate a live App with a mod panel containing checkbox, slider, button, listbox
    const char* panels_json = R"JSON({
        "ok": true,
        "panels": [{
            "panel_id": 42,
            "owner": "live_mod",
            "title": "Live Mod",
            "widgets": [
                {"widget_id": 1, "kind_name": "checkbox", "label": "God Mode", "bool_value": false},
                {"widget_id": 2, "kind_name": "slider", "label": "Speed", "float_value": 2.0, "min_value": 1.0, "max_value": 5.0},
                {"widget_id": 3, "kind_name": "button", "label": "Heal Now"},
                {"widget_id": 4, "kind_name": "listbox", "label": "Gear", "bool_value": true, "int_value": 1, "items": ["Weapons|Sword", "Armor|Shield"]},
                {"widget_id": 5, "kind_name": "slider", "label": "CamX", "float_value": 0.25, "min_value": 0.0, "max_value": 1.0},
                {"widget_id": 6, "kind_name": "slider", "label": "CamY", "float_value": 0.75, "min_value": 0.0, "max_value": 1.0}
            ]
        }]
    })JSON";
    std::vector<bsx_lua_ui_panel_v6> panels;
    std::map<uint64_t, std::map<uint64_t, std::vector<std::string>>> lists;
    std::string err;
    CHECK(parse_panels_dump_json(panels_json, panels, lists, err));
    App app;
    hydrate_app_panels_from_dump(app, panels, lists);

    // 2. Mount CustomUI document exercising Checkbox, Listbox, Shape (crosshair/frame),
    // vertical Slider, Stack pos_x/pos_y, style margin/gap/columns, image_fit, replace_default_ui,
    // and live bind_widget / bind_widget_x / bind_widget_y / action_widget!
    const char* ext_json = R"JSON({
        "schema": "bsx.ui/1",
        "id": "ext_live",
        "title": "Extended Live UI",
        "replace_default_ui": true,
        "theme": {"preset": "cdal_dark"},
        "surfaces": [{
            "id": "main",
            "kind": "window",
            "title": "Live Controls",
            "anchor": "top_left",
            "x": 20, "y": 20, "w": 380, "h": 580,
            "animation": {"enter": "none", "duration_ms": 0},
            "children": [
                {"id": "chk_god", "kind": "checkbox", "label": "God Mode", "bind_widget": "checkbox:God Mode"},
                {"id": "btn_heal", "kind": "button", "label": "Heal Now", "variant": "primary", "action_widget": "live_mod::button:Heal Now"},
                {"id": "vsld", "kind": "slider", "label": "Speed", "slider_vertical": true, "h": 110, "step": 0.25, "bind_widget": "slider:Speed"},
                {"id": "lb_gear", "kind": "listbox", "label": "Gear", "h": 110, "show_search": true, "bind_widget": "listbox:Gear"},
                {"id": "xy_cam", "kind": "xy_pad", "label": "Camera", "h": 80, "bind_widget_x": "slider:CamX", "bind_widget_y": "slider:CamY"},
                {"id": "grid_s", "kind": "grid", "style": {"columns": 3, "gap": 6, "margin": 4}, "children": [
                    {"id": "sh_xh", "kind": "shape", "shape": "crosshair", "w": 40, "h": 40, "radius": 14, "fill": "#00FFAA", "stroke": "#000000"},
                    {"id": "sh_fr", "kind": "shape", "shape": "frame", "w": 60, "h": 40, "fill": "#171B22", "stroke": "#F04B60"},
                    {"id": "img_t", "kind": "image", "image": "assets/tile.png", "image_fit": "tile", "w": 60, "h": 40}
                ]},
                {"id": "stk_free", "kind": "stack", "w": 240, "h": 60, "children": [
                    {"id": "free_lbl", "kind": "label", "text": "Free Positioned", "style": {"pos_x": 32, "pos_y": 14}}
                ]}
            ]
        }]
    })JSON";
    CHECK(app.custom_ui.mount_json("live_mod", "ext_live", ext_json, "", nullptr, nullptr, &err));
    CHECK(app.custom_ui.owner_replaces_default_ui("live_mod"));
    CHECK(app.is_default_ui_replaced("live_mod"));

    // Verify parsed AST fields
    {
        CustomUiDoc parsed;
        CHECK(parse_custom_ui_doc(ext_json, "live_mod", "ext_live", "", parsed, err));
        CHECK(parsed.replace_default_ui);
        const auto& ch = parsed.surfaces[0].children;
        CHECK(ch[0].kind == UiNodeKind::Checkbox && ch[0].bind_widget == "checkbox:God Mode");
        CHECK(ch[1].kind == UiNodeKind::Button && ch[1].action_widget == "live_mod::button:Heal Now");
        CHECK(ch[2].kind == UiNodeKind::Slider && ch[2].slider_vertical && std::fabs(ch[2].step - 0.25f) < 0.001f);
        CHECK(ch[3].kind == UiNodeKind::Listbox && ch[3].show_search && ch[3].bind_widget == "listbox:Gear");
        CHECK(ch[4].kind == UiNodeKind::XyPad && ch[4].bind_widget_x == "slider:CamX" && ch[4].bind_widget_y == "slider:CamY");
        CHECK(ch[5].style.columns && *ch[5].style.columns == 3);
        CHECK(ch[5].style.gap && std::fabs(*ch[5].style.gap - 6.0f) < 0.01f);
        CHECK(ch[5].style.margin && std::fabs(*ch[5].style.margin - 4.0f) < 0.01f);
        CHECK(ch[5].children[0].shape_kind == "crosshair");
        CHECK(ch[5].children[1].shape_kind == "frame");
        CHECK(ch[5].children[2].image_fit == UiImageFit::Tile);
        CHECK(ch[6].children[0].style.pos_x && std::fabs(*ch[6].children[0].style.pos_x - 32.0f) < 0.01f);
        CHECK(ch[6].children[0].style.pos_y && std::fabs(*ch[6].children[0].style.pos_y - 14.0f) < 0.01f);
    }

    // 3. Render CustomUI with live bind_widget callbacks AND test clicking the bound Checkbox!
    CustomUiRenderer renderer;
    CustomUiRenderEnv env{};
    env.viewport_w = 1280.0f;
    env.viewport_h = 720.0f;
    env.ui_scale = 1.0f;
    env.dt = 1.0f / 60.0f;
    env.interactive_allowed = true;
    env.user = &app;
    env.resolve_texture = [](void*, const char*) -> CustomUiTextureRef {
        return {static_cast<ImTextureID>(1), 16.0f, 16.0f};
    };
    env.read_bound_widget = [](void* u, const char* def_owner, const char* spec, BoundWidgetSnapshot& out) -> bool {
        return read_app_bound_widget(*static_cast<App*>(u), def_owner, spec, out);
    };
    env.write_bound_widget = [](void* u, const char* def_owner, const char* spec, const BoundWidgetWrite& wr) -> bool {
        return write_app_bound_widget(*static_cast<App*>(u), def_owner, spec, wr);
    };

    // Frame 1: render to populate layout
    ImGui::NewFrame();
    renderer.draw_all(app.custom_ui, env);
    ImGui::Render();
    CHECK(ImGui::GetDrawData() != nullptr && ImGui::GetDrawData()->TotalVtxCount > 200);

    // Click inside the bound Checkbox (window at (20,20), pad=14, titlebar=26+2+10=38 -> checkbox y ~ 20+14+38 = 72)
    io.AddMousePosEvent(50.0f, 80.0f);
    ImGui::NewFrame(); renderer.draw_all(app.custom_ui, env); ImGui::Render();
    io.AddMouseButtonEvent(0, true);
    ImGui::NewFrame(); renderer.draw_all(app.custom_ui, env); ImGui::Render();
    io.AddMouseButtonEvent(0, false);
    ImGui::NewFrame(); renderer.draw_all(app.custom_ui, env); ImGui::Render();
    CHECK(!app.pending_ui.empty());
    CHECK(app.pending_ui.front().panel_id == 42 && app.pending_ui.front().widget_id == 1);
    CHECK(app.pending_ui.front().kind == BSX_LUA_UI_CHECKBOX && app.pending_ui.front().bool_value);

    // 4. Test draw_skin_backdrop, draw_skin_header_image, draw_skin_decorations, and draw_all_skin_hud_decorations
    {
        namespace fs = std::filesystem;
        const fs::path sdir = fs::temp_directory_path() / "bsx_skin_draw_headless_test";
        std::error_code ec;
        fs::remove_all(sdir, ec);
        fs::create_directories(sdir / "assets" / "live_mod", ec);
        app.ui_skins.set_skins_dir(sdir);
        const char* skin_json = R"JSON({
            "schema": "bsx.skin/1",
            "owner": "live_mod",
            "enabled": true,
            "window": {
                "bg_image": "bg.png",
                "bg_fit": "cover",
                "bg_opacity": 0.85,
                "nine_slice": {"image": "frame.png", "l": 8, "t": 8, "r": 8, "b": 8},
                "header_image": "hdr.png",
                "header_height": 48, "show_hub_title": false, "show_brand": true, "wordmark": "Live",
                "hub_title": "Tools", "show_banner": false
            },
            "decorations": [
                {"id": "d_bg", "kind": "rect", "layer": "menu_bg", "anchor": "top_left", "x": 4, "y": 4, "w": 40, "h": 20, "color": "#223344"},
                {"id": "d_fg", "kind": "arc", "layer": "menu_fg", "anchor": "bottom_right", "x": -8, "y": -8, "w": 32, "h": 32, "radius": 14, "color": "#F04B60"},
                {"id": "d_hud", "kind": "crosshair", "layer": "hud", "anchor": "center", "x": 0, "y": 0, "w": 24, "h": 24, "radius": 10, "color": "#00FFAA", "visible_in_gameplay": true, "visible_in_menu": false}
            ]
        })JSON";
        CHECK(app.ui_skins.set_skin_json("live_mod", skin_json, 0, false, &err));
        const auto skin = app.ui_skins.find("live_mod");
        CHECK(skin != nullptr);
        UiSkin roundtrip;
        CHECK(parse_ui_skin_json("live_mod", serialize_ui_skin_json(*skin), roundtrip, err));
        CHECK(roundtrip.window.show_hub_title == false && roundtrip.window.show_brand == true);
        CHECK(roundtrip.window.wordmark == "Live" && roundtrip.window.hub_title == "Tools");
        CHECK(roundtrip.window.show_banner == false);

        SkinRenderEnv senv{};
        senv.skins_dir = sdir;
        senv.ui_scale = 1.0f;
        senv.menu_open = false;
        senv.resolve_texture = [](void*, const char*) -> CustomUiTextureRef {
            return {static_cast<ImTextureID>(1), 64.0f, 64.0f};
        };

        ImGui::NewFrame();
        draw_all_skin_hud_decorations(ImGui::GetBackgroundDrawList(), app.ui_skins, senv, 1280.0f, 720.0f);
        ImGui::SetNextWindowPos(ImVec2(40, 40));
        ImGui::SetNextWindowSize(ImVec2(300, 220));
        if (ImGui::Begin("##skin_draw_win")) {
            const ImVec2 p0 = ImGui::GetWindowPos();
            const ImVec2 wsz = ImGui::GetWindowSize();
            const ImVec2 p1(p0.x + wsz.x, p0.y + wsz.y);
            draw_skin_backdrop(ImGui::GetWindowDrawList(), *skin, senv, p0, p1, 4.0f);
            draw_skin_decorations(ImGui::GetWindowDrawList(), *skin, UiSkinDecoLayer::MenuBg, senv, p0, p1);
            CHECK(draw_skin_header_image(*skin, senv, 260.0f));
            draw_skin_decorations(ImGui::GetWindowDrawList(), *skin, UiSkinDecoLayer::MenuFg, senv, p0, p1);
        }
        ImGui::End();
        ImGui::Render();
        const ImDrawData* dd = ImGui::GetDrawData();
        CHECK(dd != nullptr && dd->Valid && dd->TotalVtxCount > 100);
        fs::remove_all(sdir, ec);
    }

    ImGui::DestroyContext(ctx);
    std::cout << "PASS extended CustomUI widgets, live bind_widget dispatch, and skin backdrop/header/decorations rendering\n";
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
        test_scroll_and_sharp_radius_rendering();
        test_extended_widgets_live_binding_and_skin_draw();
        std::cout << "PASS bsx_overlay_custom_ui_tests\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
