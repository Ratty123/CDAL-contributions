//! Stateful, offline UI authoring. One draft per stdio session.
//! Disk access is limited to the explicit authoring folder. A tool call never deploys.
use super::McpConfig;
use crate::scripter;
use serde_json::{json, Value};
use std::collections::BTreeSet;
use std::fs;
use std::io::Write;
use std::path::Path;
use std::sync::{Arc, Mutex};

type Result<T> = std::result::Result<T, String>;
const CONTAINERS: &[&str] = &["column", "row", "grid", "stack", "card", "tabs", "tab", "section", "scroll"];
const WIDGETS: &[&str] = &[
    "spacer",
    "divider",
    "label",
    "heading",
    "badge",
    "button",
    "toggle",
    "checkbox",
    "slider",
    "segmented",
    "dropdown",
    "listbox",
    "color",
    "input",
    "hotkey",
    "xy_pad",
    "ring",
    "bar",
    "radial_menu",
    "image",
    "shape",
    "chart",
    "icon",
];
const SURFACES: &[&str] = &["window", "drawer", "hud", "card", "radial"];
const BINDINGS: &[&str] = &[
    "bind",
    "bind_widget",
    "bind_widget_x",
    "bind_widget_y",
    "bind_x",
    "bind_y",
    "action",
    "action_widget",
    "visible_when",
    "disabled_when",
    "set_state",
    "selected_when",
    "toggle_state",
    "step_state",
    "data_bind",
    "compare_bind",
];
const TEMPLATES: &[&str] = &[
    "blank",
    "photo",
    "world",
    "wardrobe",
    "waypoint",
    "mixer",
    "lens",
    "focus",
    "performance",
    "camera_studio",
];
const MAX_BYTES: usize = 256 * 1024;
const HISTORY: usize = 24;
const ROOT: &str = "@document";
const UI_FILE: &str = "ui.json";
const SKIN_FILE: &str = "skin.json";

#[derive(Debug, Default, Clone)]
pub struct Designer(Arc<Mutex<Session>>);

#[derive(Debug, Default)]
struct Session {
    current: Option<Draft>,
    undo: Vec<Draft>,
    redo: Vec<Draft>,
    revision: u64,
    disk: std::collections::BTreeMap<&'static str, Vec<u8>>,
    panels: Option<Value>,
}
#[derive(Debug, Clone)]
struct Draft {
    doc: Value,
    skin: Option<Value>,
}
impl Draft {
    fn file(&self) -> &'static str {
        if self.skin.is_some() {
            SKIN_FILE
        } else {
            UI_FILE
        }
    }
    fn export(&self) -> Value {
        if let Some(mut sk) = self.skin.clone() {
            sk["player_page"] = self.doc.clone();
            sk
        } else {
            self.doc.clone()
        }
    }
    fn import(mut doc: Value) -> Result<Self> {
        if doc["schema"] == "bsx.skin/1" {
            let page = doc
                .as_object_mut()
                .unwrap()
                .remove("player_page")
                .ok_or("skin needs an editable player_page")?;
            Ok(Self {
                doc: page,
                skin: Some(doc),
            })
        } else {
            Ok(Self { doc, skin: None })
        }
    }
    fn validate(&self) -> Result<Value> {
        if self.doc["schema"] != "bsx.ui/1" {
            return Err("Expected bsx.ui/1".into());
        }
        if let Some(theme) = self.doc.get("theme") {
            if !theme.is_object()
                || [
                    "bg",
                    "bg_gradient_end",
                    "surface",
                    "accent",
                    "accent_secondary",
                    "text",
                    "text_muted",
                    "border",
                ]
                .iter()
                .any(|k| theme[*k].as_str().is_some_and(|v| v.starts_with('$')))
            {
                return Err("Supply literal colors on the theme. Only layer paints accept links".into());
            }
        }
        let mut ids = BTreeSet::new();
        let mut outline = Vec::new();
        let surfaces = self.doc["surfaces"].as_array().ok_or("Missing surfaces")?;
        if surfaces.is_empty() || surfaces.len() > 16 {
            return Err("Use 1 to 16 surfaces".into());
        }
        for v in surfaces {
            walk(v, 0, ROOT, &mut ids, &mut outline)?;
        }
        if ids.len() - surfaces.len() > 512 {
            return Err("Maximum 512 nodes".into());
        }
        if self.doc.to_string().len() > MAX_BYTES {
            return Err("Document exceeds 256 KiB".into());
        }
        if let Some(sk) = &self.skin {
            if sk["schema"] != "bsx.skin/1" || !scripter::valid_ui_skin_owner(string(sk, "owner")?) || surfaces.len() != 1 {
                return Err("A skin needs one player surface and a valid owner".into());
            }
            scripter::validate_ui_skin_json(&self.export().to_string())?;
        }
        Ok(json!(outline))
    }
}

fn string<'a>(v: &'a Value, k: &str) -> Result<&'a str> {
    v[k].as_str()
        .filter(|s| !s.trim().is_empty())
        .ok_or_else(|| format!("Expected a non-empty string for {k}"))
}

fn validate_layer(node: &Value, id: &str) -> Result<()> {
    for k in [
        "locked",
        "hidden",
        "floating",
        "reverse",
        "round_caps",
        "dial",
        "hide_label",
        "show_value",
        "slider_vertical",
        "vertical",
        "smooth",
        "hatched",
        "markers",
    ] {
        if node.get(k).is_some_and(|v| !v.is_boolean()) {
            return Err(format!("{id}.{k} must be a boolean"));
        }
    }
    for (field, allowed) in [
        (
            "thumb",
            &["auto", "round", "hollow", "line", "block", "diamond", "fader", "meter"][..],
        ),
        ("plot", &["line", "area", "bars", "dots", "donut", "spokes"]),
        ("track_style", &["solid", "bipolar", "ruler", "wave", "dots", "segments"]),
        ("face", &["plain", "iris"]),
        ("pointer", &["dot", "line", "needle", "none"]),
        ("switch_style", &["auto", "pill", "slim", "outline", "rocker", "power", "led"]),
    ] {
        if node
            .get(field)
            .is_some_and(|v| !v.as_str().is_some_and(|s| allowed.contains(&s)))
        {
            return Err(format!("Invalid {id}.{field}. Expected one of {}", allowed.join(", ")));
        }
    }
    for (field, min, max) in [
        ("offset_x", -8192., 8192.),
        ("offset_y", -8192., 8192.),
        ("flex", 0.01, 1000.),
        ("min_column_width", 0., 4096.),
        ("response", 0.125, 8.),
        ("thumb_size", 0., 64.),
        ("segment_gap", 0., if node["kind"] == "chart" { 32. } else { 20. }),
        ("icon_size", 6., 512.),
        ("value_size", 0., 128.),
        ("grid_lines", 0., 12.),
        ("area_opacity", 0., 1.),
        ("segments", 0., 128.),
        ("blades", 4., 16.),
        ("switch_w", 8., 512.),
        ("switch_h", 8., 256.),
        ("track_size", 2., 32.),
    ] {
        if let Some(v) = node.get(field) {
            if !v.as_f64().is_some_and(|n| {
                (min..=max).contains(&n) && (!matches!(field, "segments" | "blades" | "grid_lines") || n.fract() == 0.)
            }) {
                return Err(format!("Invalid {id}.{field}. Expected {min}..{max}"));
            }
        }
    }
    if node["kind"] == "chart" {
        for property in ["samples", "compare", "colors", "options"] {
            if let Some(values) = node.get(property) {
                let row = values.as_array().ok_or("Expected a chart array")?;
                if row.len() > 128
                    || row.iter().any(|v| match property {
                        "options" => !v.is_string(),
                        "colors" => !v.as_str().is_some_and(|s| hex_color(s) || PAINT_ROLES.contains(&s)),
                        _ => !v.as_f64().is_some_and(|n| n.abs() <= 1e12),
                    })
                {
                    return Err(format!("Invalid chart {id}.{property} (up to 128 entries)"));
                }
            }
        }
    }
    if let Some(icon) = node.get("icon") {
        let names: Vec<String> =
            serde_json::from_str(include_str!("../../../bsx/overlay/layouts/icons.json")).expect("icon names");
        if !names.iter().any(|s| icon == s.as_str()) {
            return Err(format!("Unknown {id}.icon"));
        }
    }
    if node["kind"] == "shape" {
        if let Some(points) = node.get("points") {
            for p in points.as_array().ok_or("Expected a list of points")? {
                let pair = if p.is_object() {
                    [&p["x"], &p["y"]]
                } else if p.as_array().is_some_and(|a| a.len() == 2) {
                    [&p[0], &p[1]]
                } else {
                    return Err(format!("Malformed point in {id}"));
                };
                if pair.iter().any(|a| !a.as_f64().is_some_and(|n| n.abs() <= 16384.)) {
                    return Err(format!("Point outside the supported range in {id}"));
                }
            }
        }
    }
    Ok(())
}

fn walk(v: &Value, depth: usize, parent: &str, ids: &mut BTreeSet<String>, out: &mut Vec<Value>) -> Result<()> {
    let id = string(v, "id")?;
    let kind = string(v, "kind")?;
    if depth > 14 || id.len() > 128 || id == ROOT || !ids.insert(id.into()) {
        return Err(format!("Duplicate, reserved, oversized or deeply nested id {id}"));
    }
    paint_key(id, v)?;
    paint_key(id, &v["style"])?;
    if let Some(v) = v["style"]["text"].as_str().filter(|v| v.starts_with('$')) {
        if !PAINT_ROLES.contains(&v) {
            return Err(format!("Unknown {id}.style.text link '{v}'"));
        }
    }
    if depth > 0 {
        validate_layer(v, id)?;
    }
    let container = CONTAINERS.contains(&kind);
    if if depth == 0 {
        !SURFACES.contains(&kind)
    } else {
        !container && !WIDGETS.contains(&kind)
    } {
        return Err(format!("Unknown kind '{kind}' on {id}"));
    }
    for k in ["w", "h", "x", "y"] {
        if let Some(value) = v.get(k) {
            let f = value.as_f64().ok_or_else(|| format!("{id}.{k} must be a number"))?;
            if f.abs() > 16384. || (matches!(k, "w" | "h") && f < 0.) {
                return Err(format!("Invalid {id}.{k}"));
            }
        }
    }
    if let Some(style) = v.get("style") {
        if !style.is_object() {
            return Err(format!("{id}.style must be an object"));
        }
        if let Some(c) = style.get("corners") {
            if !c
                .as_array()
                .is_some_and(|a| a.len() == 4 && a.iter().all(|n| n.as_f64().is_some_and(|x| (0.0..=4096.0).contains(&x))))
            {
                return Err(format!("{id}.corners requires four radii"));
            }
        }
        if let Some(edge) = style.get("edge") {
            if !matches!(edge.as_str(), Some("round" | "cut" | "square" | "pill")) {
                return Err(format!("Invalid edge on {id}"));
            }
        }
    }
    for k in ["w_pct", "h_pct"] {
        if let Some(value) = v.get(k) {
            if depth != 0 || !value.as_f64().is_some_and(|x| x > 0. && x <= 1.) {
                return Err(format!("Invalid surface fraction {id}.{k}"));
            }
        }
    }
    if let Some(values) = v.get("set_state") {
        let fields = values.as_object().ok_or("Expected set_state object")?;
        if kind != "button"
            || fields.len() > 16
            || fields.iter().any(|(k, v)| {
                k.len() > 96
                    || k.split('.').count() > 8
                    || k.split('.')
                        .any(|p| p.is_empty() || !p.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'_'))
                    || !(v.is_boolean() || v.is_number() || v.as_str().is_some_and(|s| s.len() <= 256))
            })
        {
            return Err(format!("Invalid local assignments on {id}"));
        }
    }
    if kind == "shape" {
        let n = v["points"].as_array().map_or(0, Vec::len);
        if n > 64 || (v["shape_kind"] == "bezier" && n != 4) || (v["shape_kind"] == "polyline" && n < 2) {
            return Err(format!("Invalid vector point count on {id}"));
        }
    }
    out.push(json!({"id":id,"kind":kind,"parent":parent}));
    if let Some(kids) = v.get("children") {
        let kids = kids.as_array().ok_or("Children must be an array")?;
        if depth != 0 && !container && !kids.is_empty() {
            return Err(format!("{id} cannot contain children"));
        }
        for child in kids {
            walk(child, depth + 1, id, ids, out)?;
        }
    }
    Ok(())
}

pub(super) fn tools() -> Vec<Value> {
    let mut list = vec![];
    let mut add = |name: &str, description: &str, mut props: Value, required: &[&str]| {
        props["revision"] = json!({"type":"integer","minimum":0,"description":"Optional expected revision. Reject stale edits."});
        list.push(json!({"name":name,"description":description,
            "inputSchema":{"type":"object","properties":props,"required":required,"additionalProperties":false}}));
    };
    let id = json!({"type":"string","description":"Stable surface or node id, or @document for document settings."});
    let object = json!({"type":"object","additionalProperties":true});
    let index = json!({"type":"integer","minimum":0,"description":"Zero-based insertion index after removal. Omit to append."});
    let file = json!({"type":"string","enum":[UI_FILE,SKIN_FILE]});
    add(
        "ui_catalog",
        "Discover templates, node kinds, properties, bindings, limits and file permissions.",
        json!({}),
        &[],
    );
    add("ui_new","Start an in-memory document from a template or full document. Set owner to wrap it as a mod player page. No files change.",json!({
        "template":{"type":"string","enum":TEMPLATES},"document":object,"owner":{"type":"string"},
        "bind_owner":{"type":"string","description":"Opt into a template's published controls for a standalone ui.json. Defaults to owner on a player page, otherwise local values."}}),&[]);
    add(
        "ui_open",
        "Read ui.json or an exported player page skin.json under --ui-root. Starts a new undo history.",
        json!({"file":file}),
        &[],
    );
    add(
        "ui_inspect",
        "Read the outline, exported JSON or one element with all properties. Get stable IDs before editing.",
        json!({
        "view":{"type":"string","enum":["outline","document","theme","state","skin"]},"target":id}),
        &[],
    );
    add(
        "ui_theme",
        "Apply a Designer color preset or edit individual theme colors without changing geometry. Links follow the palette. Fixed artwork stays literal.",
        json!({"preset":{"type":"string","enum":palettes().iter().map(|p|&p["id"]).collect::<Vec<_>>()},
               "colors":{"type":"object","description":"Optional #RRGGBB or #RRGGBBAA overrides from ui_catalog.palette_keys"}}),
        &[],
    );
    add(
        "ui_insert",
        "Insert a complete node under a container or surface. Use parent @document to add a surface.",
        json!({"parent":id,"element":object,"index":index}),
        &["parent", "element"],
    );
    add(
        "ui_component",
        "Insert a part from the Designer library with a fresh id. Set position [x,y] in surface or stack coordinates for free placement. Use patch for style or bindings.",
        json!({"parent":id,"id":{"type":"string"},"component":{"type":"string","enum":component_keys()},
            "index":index,"position":{"type":"array","minItems":2,"maxItems":2,"items":{"type":"number"}},
            "patch":object}),
        &["parent", "id", "component"],
    );
    add(
        "ui_restyle",
        "Apply a style to a chart, icon, button, shape, toggle or numeric control. Sliders and dials are interchangeable. Retain the target ID, bindings, position, range, label and actions.",
        json!({"target":id,"component":{"type":"string","enum":component_keys()}}),
        &["target","component"],
    );
    add(
        "ui_sample",
        "Edit one chart sample and its optional label, comparison and color. Positions are zero-based. Inserting a value shifts the remaining entries together.",
        json!({"target":id,"mode":{"type":"string","enum":["insert","replace","remove"]},
            "index":{"type":"integer","minimum":0,"maximum":127},"value":{"type":"number","minimum":-1e12,"maximum":1e12},
            "label":{"type":"string"},"compare":{"type":"number"},"color":{"type":"string"}}),
        &["target","mode","index"],
    );
    add(
        "ui_point",
        "Edit a single local point on a shape. Use replace, insert or remove and a zero-based index. Beziers must retain four points.",
        json!({"target":id,"mode":{"type":"string","enum":["insert","replace","remove"]},"index":{"type":"integer","minimum":0,"maximum":63},
            "point":{"type":"array","minItems":2,"maxItems":2,"items":{"type":"number"}}}),
        &["target","mode","index"],
    );
    add(
        "ui_transform",
        "Move a selection in logical pixels, preserving layouts. Moves stacks, free layers and surfaces by position and flow children by offset. Locked layers reject the transaction.",
        json!({"targets":{"type":"array","minItems":1,"maxItems":512,"uniqueItems":true,"items":{"type":"string"}},
          "dx":{"type":"number"},"dy":{"type":"number"}}),
        &["targets"],
    );
    add(
        "ui_patch",
        "Deep merge fields into a node, surface or @document. Null removes an override. Arrays replace as a unit.",
        json!({"target":id,"patch":object}),
        &["target", "patch"],
    );
    add(
        "ui_bind",
        "Edit selected binding fields, click assignments or visibility rules on one node. Null clears a binding.",
        json!({"target":id,"bindings":object}),
        &["target", "bindings"],
    );
    add("ui_skin","Merge per-mod window, style, widgets and decorations into a skin. Use owner for a new skin. Edit its player page with node tools.",json!({"owner":{"type":"string"},"patch":object}),&["patch"]);
    add(
        "ui_move",
        "Reparent or reorder an element. Preserves its id and descendants.",
        json!({"target":id,"parent":id,"index":index}),
        &["target", "parent"],
    );
    add(
        "ui_duplicate",
        "Copy a subtree after its source. Descendants get the new id as a prefix.",
        json!({"target":id,"new_id":{"type":"string"}}),
        &["target", "new_id"],
    );
    add(
        "ui_delete",
        "Remove one surface or node and its children.",
        json!({"target":id}),
        &["target"],
    );
    add(
        "ui_batch",
        "One undoable transaction of up to 64 edits. Each op uses the corresponding ui_ tool arguments plus an op field.",
        json!({"operations":{"type":"array","minItems":1,"maxItems":64,"items":{"type":"object","required":["op"],"properties":{"op":{"type":"string","enum":["theme","insert","component","restyle","point","sample","transform","patch","move","bind","duplicate","delete","skin"]}}}}}),
        &["operations"],
    );
    add("ui_undo", "Undo one edit or batch.", json!({}), &[]);
    add("ui_redo", "Redo one undone edit or batch.", json!({}), &[]);
    add(
        "ui_assets",
        "List local mod image assets available to src properties under --ui-root.",
        json!({}),
        &[],
    );
    add("ui_controls","Run the selected script folder in the offline mock runner and cache its published controls for ui_render. No game connection.",json!({"language":{"type":"string"}}),&[]);
    add("ui_render","Render the current draft with native BSX. Returns bounds, state, events and optional PNG. Click a target by id or drag between relative points. Physical pixel inputs also work.",json!({
        "width":{"type":"integer","minimum":320,"maximum":7680},"height":{"type":"integer","minimum":240,"maximum":4320},
        "image":{"type":"boolean"},"mode":{"type":"string","enum":["custom","hub","solo"]},
        "active_panel_id":{"type":"integer","minimum":1,"description":"Select an original mod tab by panel ID from ui_controls. Omit for the player page."},
        "ui_scale":{"type":"integer","minimum":0,"maximum":175,"default":100,"description":"0 for auto or 85-175 percent"},"theme":{"type":"string"},
        "design":{"type":"object","description":"Optional dpi, alpha, advanced, name, language, useSavedLayout, playing (solo preview), visibility and state.",
            "properties":{"hover":{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":2,
                "description":"Hold the pointer over [x,y] in output pixels after replay, without clicking. Includes tooltips."},
                "gestures":{"type":"array","maxItems":24,"items":{"type":"object",
                "description":"Click target by id. Optional from/to are [x,y] fractions within its current bounds. Default is center. Or supply x,y,x2,y2 in physical pixels.",
                "properties":{"target":{"type":"string"},"parent":{"type":"string"},"wheel":{"type":"number"},
                "from":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":2,"maxItems":2},
                "to":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":2,"maxItems":2},
                "x":{"type":"number"},"y":{"type":"number"},"x2":{"type":"number"},"y2":{"type":"number"}}}}}}
    }),&[]);
    add("ui_save","Atomically save ui.json or skin.json directly under --ui-root. Existing files must first be opened and unchanged. Never deploys.",json!({}),&[]);
    list
}

const PAINT_ROLES: &[&str] = &[
    "$bg",
    "$surface",
    "$text",
    "$text_muted",
    "$accent",
    "$accent_secondary",
    "$border",
    "$control",
    "$hover",
    "$pressed",
    "$track",
    "$on_accent",
    "$on_text",
];

fn file_palettes() -> Vec<Value> {
    serde_json::from_str(include_str!("../../../bsx/overlay/layouts/palettes.json")).expect("Designer palette catalog")
}

fn palettes() -> Vec<Value> {
    file_palettes().into_iter().filter(|p| p["legacy"] != true).collect()
}

// Resolve any implicit geometry before changing the preset in a sparse file.
fn file_palette(theme: &Value) -> Value {
    let name = theme["preset"]
        .as_str()
        .unwrap_or_default()
        .trim()
        .to_ascii_lowercase()
        .replace([' ', '-'], "_");
    let all = file_palettes();
    all.iter()
        .find(|p| p["id"] == name || p["aliases"].as_array().is_some_and(|keys| keys.iter().any(|k| k == &name)))
        .or_else(|| all.iter().find(|p| p["id"] == "crimson_dark"))
        .expect("native default")["theme"]
        .clone()
}

fn paint_key(id: &str, value: &Value) -> Result<()> {
    for name in [
        "bg",
        "bg_gradient_end",
        "surface",
        "accent",
        "accent_secondary",
        "text_muted",
        "color",
        "border",
        "hover_bg",
        "pressed_bg",
        "selected_bg",
        "selected_color",
        "fill",
        "stroke",
        "fill_color",
        "stroke_color",
        "fill_gradient_end",
        "thumb_color",
        "track_color",
        "tint",
    ] {
        if let Some(v) = value[name].as_str().filter(|v| v.starts_with('$')) {
            if !PAINT_ROLES.contains(&v) {
                return Err(format!("Unknown {id}.{name} link '{v}'"));
            }
        }
    }
    Ok(())
}

fn hex_color(value: &str) -> bool {
    value
        .strip_prefix('#')
        .is_some_and(|h| matches!(h.len(), 6 | 8) && h.bytes().all(|b| b.is_ascii_hexdigit()))
}

// Matches the editor. Only relink unchanged paint on a known, pre-link
// starter, and only when its author actually requests a theme change.
fn link_legacy_paints(doc: &mut Value) {
    fn visit(node: &mut Value, rules: &[Value], linked: &mut bool) {
        for rule in rules {
            if !rule["ids"].as_array().is_some_and(|ids| ids.contains(&node["id"])) {
                continue;
            }
            let Some(name) = rule["field"].as_str() else { continue };
            let (fields, field) = if let Some(name) = name.strip_prefix("style.") {
                (node.get_mut("style"), name)
            } else {
                (Some(&mut *node), name)
            };
            let Some(fields) = fields.and_then(Value::as_object_mut) else {
                continue;
            };
            let Some(raw) = fields.get(field).and_then(Value::as_str) else {
                continue;
            };
            if PAINT_ROLES.contains(&raw) {
                *linked = true;
                return;
            }
            if raw.eq_ignore_ascii_case(rule["old"].as_str().unwrap_or_default()) {
                if rule["link"].is_null() {
                    fields.remove(field);
                } else {
                    fields.insert(field.to_owned(), rule["link"].clone());
                }
            }
        }
        if let Some(children) = node.get_mut("children").and_then(Value::as_array_mut) {
            for child in children {
                visit(child, rules, linked);
            }
        }
    }
    let old: Value =
        serde_json::from_str(include_str!("../../../bsx/overlay/layouts/legacy_paints.json")).expect("legacy paints");
    if let Some(surfaces) = doc["surfaces"].as_array_mut() {
        for surface in surfaces {
            let Some(rules) = surface["id"].as_str().and_then(|id| old[id].as_array()) else {
                continue;
            };
            let mut next = surface.clone();
            let mut linked = false;
            visit(&mut next, rules, &mut linked);
            if !linked {
                *surface = next;
            }
        }
    }
}

const PALETTE_KEYS: [&str; 7] = ["bg", "surface", "text", "text_muted", "accent", "accent_secondary", "border"];

fn apply_theme(doc: &mut Value, a: &Value) -> Result<()> {
    let mut changes = json!({});
    if let Some(id) = a.get("preset") {
        let p = palettes()
            .into_iter()
            .find(|p| p["id"] == *id)
            .ok_or("Unknown palette in ui_theme")?;
        let previous = file_palette(&doc["theme"]);
        for k in [
            "padding",
            "spacing",
            "radius",
            "border_width",
            "shadow_alpha",
            "shadow_size",
            "font_size",
        ] {
            if doc["theme"][k].is_null() {
                changes[k] = previous[k].clone();
            }
        }
        changes["preset"] = p["id"].clone();
        changes["bg_gradient_end"] = Value::Null;
        for key in PALETTE_KEYS {
            changes[key] = p["theme"][key].clone();
        }
    }
    if let Some(raw) = a.get("colors") {
        for (key, value) in raw.as_object().ok_or("Expected colors object")? {
            if (!PALETTE_KEYS.contains(&key.as_str()) && key != "bg_gradient_end") || !value.as_str().is_some_and(hex_color) {
                return Err(format!(
                    "Invalid theme color '{key}'. Use a palette key and #RRGGBB or #RRGGBBAA"
                ));
            }
            changes[key] = value.clone();
        }
    }
    if changes.as_object().unwrap().is_empty() {
        return Err("Supply preset or colors".into());
    }
    link_legacy_paints(doc);
    merge(&mut doc["theme"], &changes);
    Ok(())
}

fn components() -> Vec<Value> {
    serde_json::from_str(include_str!("../../../bsx/overlay/layouts/components.json")).expect("built-in component catalog")
}

fn component_keys() -> Vec<Value> {
    components().into_iter().map(|p| p["key"].clone()).collect()
}

fn catalog(cfg: &McpConfig) -> Value {
    let parts: Vec<_> = components().into_iter().map(|p| {
        json!({"key":p["key"],"name":p["title"],"group":p["group"],"kind":p["node"]["kind"],"w":p["node"]["w"],"h":p["node"]["h"]})
    }).collect();
    let names: Value = serde_json::from_str(include_str!("../../../bsx/overlay/layouts/icons.json")).expect("icon names");
    json!({
        "schema":"bsx.ui/1","templates":TEMPLATES,"surfaces":SURFACES,
        "palettes":palettes(),"palette_keys":["bg","bg_gradient_end","surface","accent","accent_secondary","text","text_muted","border"],
        "paint_links":PAINT_ROLES,"paint_example":{"op":"theme","preset":"studio_light","colors":{"accent":"#C72348"}},"containers":CONTAINERS,
        "widgets":WIDGETS,"components":parts,"bindings":BINDINGS,"root":ROOT,"folder_enabled":cfg.ui_root.is_some(),
        "files":[UI_FILE,SKIN_FILE],"limits":{"surfaces":16,"nodes":512,"document_bytes":MAX_BYTES,"skin_bytes":65536,
            "points":64,"resolution":[7680,4320],"gestures":24,"history":HISTORY},
        "responsive":"For a grid, set columns (1-8 maximum), min_column_width (e.g. 238) and style.gap in logical pixels. Rows wrap by min_column_width and distribute extra space by flex. Zero or omitted keeps a fixed layout. Original mod tabs automatically stack up to three columns by available width. Use ui_skin window.section_min_width (300-4096, 0 off, default 340 for every mod).",
        "layout":"Use x, y, w, h in logical pixels. Surface w_pct and h_pct override size as viewport fractions. A stack positions its children freely. Other parents arrange children in flow. Use style.gap, style.columns and style.padding.",
        "layer":{"flags":["locked","hidden","floating"],"fields":["layer_name","offset_x","offset_y","flex","min_column_width"],
            "position":"Set floating:true on a direct surface child for free x/y placement. Stack children always use x/y. Use offset_x/y for relative shifts in automatic layouts. Row flex weights share remaining width."},
        "retained_widget":["hidden","label","width","height","accent","offset_x","offset_y"],
        "surface":["anchor","x","y","w","h","w_pct","h_pct","interactive","draggable","closable","show_title_bar","visible_when","animation","style","children"],
        "style":{"edge":["square","round","cut","pill"],"corners":"[TL, TR, BR, BL] radii",
            "border_edges":"subset of trbl","stroke_style":["solid","dashed","dotted"],
            "colors":"Use #RRGGBBAA or a paint_links entry such as $accent for layer fill, fill_color, track_color, thumb_color, stroke, or style fields bg, bg_gradient_end, surface, accent, accent_secondary, color, border, hover_bg, pressed_bg, selected_bg, selected_color",
            "text_align":["left","center","right"],"vertical_align":["top","center","bottom"],
            "text_overflow":["wrap","clip","ellipsis","shrink"],
            "numbers":["gradient_angle","border_width","radius","padding","spacing","opacity","font_size","shadow_alpha","shadow_size"]},
        "divider":{"fields":["vertical","w","h","thickness","stroke","label","tooltip","style.padding","style.opacity","style.stroke_style"],
            "stroke_style":["solid","dashed","dotted"],
            "layout":"Center a line in the layer bounds. Padding insets the ends. A horizontal label splits the line.",
            "original_panels":"Set skin.style.row_divider_opacity between 0 and 1. Zero hides the rules without changing spacing."},
        "shape":{"shape_kind":["rect","circle","arc","line","polygon","polyline","bezier","glow_ring","crosshair","frame"],
            "points":"Local [x,y] pairs. Cubic bezier uses start, handle 1, handle 2, end.","fields":["stroke","stroke_width","filled","fill","fill_gradient_end","start_angle","end_angle","radius"]},
        "button":{"selected_when":"State expression to apply style.selected_bg and selected_color",
           "toggle_state":"Dotted boolean path to invert on click",
           "step_state":{"key":"page","by":1,"min":0,"max":3,"wrap":true}},
        "icon":{"names":names,"fields":["icon","icon_size","fill"],"kinds":["icon","button"]},
        "chart":{"plot":["area","line","bars","dots","donut","spokes"],
            "fields":["samples","compare","colors","options","grid_lines","smooth","hatched","markers","thickness","segment_gap","round_caps","area_opacity","value_size","format","show_value","fill_color","fill_gradient_end","track_color"],
            "input":"samples and compare each accept up to 128 numbers. options supplies labels. Bind data_bind and compare_bind to arrays in script state. bind stores the selected index. ui_sample edits one entry."},
        "meter":{"kinds":["slider","ring"],"fields":["min","max","step","default_value","dial","label","value_size","ticks","track_color","track_size","thickness","src","slider_vertical","format",
            "start_angle","end_angle","segments","segment_gap","round_caps","blades","thumb_src","hide_label","thumb_size","thumb_color","reverse","fill_color","fill_gradient_end"],
            "response":"Power curve 0.125 to 8. 1 is linear.","thumb":["auto","round","hollow","line","block","diamond","fader","meter"],
            "track_style":["solid","segments","wave","dots","bipolar","ruler"],"face":["plain","iris"],"pointer":["dot","line","needle","none"]},
        "toggle":{"switch_style":["auto","pill","slim","outline","rocker","power","led"],
            "fields":["track_color","fill_color","thumb_color","switch_w","switch_h","thumb_size","thumb_src","hide_label"]},
        "window":["show_hub_title","hub_title","show_brand","wordmark","show_banner","place_hub","placement_scale","section_min_width","x","y","w","h","heading","subtitle","emblem"],
        "component_example":{"parent":"main","id":"gain","component":"aperture","position":[12,30],"patch":{"label":"Gain","ticks":32}},
        "example":{"parent":"main","element":{"id":"gain","kind":"ring","dial":true,"bind":"gain","label":"Gain","value":35,"min":0,"max":100}},
        "workflow":"ui_new or ui_open, ui_inspect for IDs, edit, ui_render to preview, ui_save to persist. Use ui_controls for an offline script's widget keys. Bind owner::key to bind_widget or action_widget. A button can use hide_label and set_state, e.g. {\"ready\":true}."
    })
}

fn template(name: &str) -> Result<Value> {
    let raw = match name {
        "blank" => {
            return Ok(json!({"schema":"bsx.ui/1","id":"panel","title":"Panel","surfaces":[
                {"id":"main","kind":"window","title":"Panel","anchor":"center","w":440,"h":340,"children":[]}
            ]}))
        }
        "photo" => include_str!("../../../bsx/overlay/layouts/photo.json"),
        "world" => include_str!("../../../bsx/overlay/layouts/world.json"),
        "wardrobe" => include_str!("../../../bsx/overlay/layouts/wardrobe.json"),
        "performance" => include_str!("../../../bsx/overlay/layouts/performance.json"),
        "lens" => include_str!("../../../bsx/overlay/layouts/lens.json"),
        "camera_studio" => include_str!("../../../bsx/overlay/layouts/camera_studio.json"),
        "mixer" => include_str!("../../../bsx/overlay/layouts/mixer.json"),
        "focus" => include_str!("../../../bsx/overlay/layouts/focus.json"),
        "waypoint" => include_str!("../../../bsx/overlay/layouts/waypoint.json"),
        _ => return Err(format!("Unknown template {name}")),
    };
    serde_json::from_str(raw).map_err(|e| e.to_string())
}

fn keep_bindings(node: &mut Value, owner: Option<&str>) {
    if let Some(map) = node.as_object_mut() {
        for field in ["action_widget", "bind_widget", "bind_widget_x", "bind_widget_y"] {
            if map
                .get(field)
                .and_then(Value::as_str)
                .is_some_and(|spec| !owner.is_some_and(|name| spec.split_once("::").is_some_and(|(id, _)| id == name)))
            {
                map.remove(field);
            }
        }
        if let Some(children) = map.get_mut("children").and_then(Value::as_array_mut) {
            for child in children {
                keep_bindings(child, owner);
            }
        }
    }
}

fn merge(into: &mut Value, patch: &Value) {
    if let Some(fields) = patch.as_object() {
        if !into.is_object() {
            *into = json!({});
        }
        for (k, v) in fields {
            if v.is_null() {
                into.as_object_mut().unwrap().remove(k);
            } else {
                merge(&mut into[k], v);
            }
        }
    } else {
        into.clone_from(patch);
    }
}

// Targets resolve to stable ids. Resolve again after removal to avoid stale array offsets.
fn locate(doc: &Value, id: &str) -> Result<String> {
    fn search(nodes: &Value, base: &str, id: &str) -> Option<String> {
        for (i, n) in nodes.as_array()?.iter().enumerate() {
            let p = format!("{base}/{i}");
            if n["id"] == id {
                return Some(p);
            }
            if let Some(found) = search(&n["children"], &format!("{p}/children"), id) {
                return Some(found);
            }
        }
        None
    }
    if id == ROOT {
        return Ok(String::new());
    }
    search(&doc["surfaces"], "/surfaces", id).ok_or_else(|| format!("Unknown element {id}"))
}

fn insert(doc: &mut Value, args: &Value, item: Value) -> Result<()> {
    let parent = string(args, "parent")?;
    let path = locate(doc, parent)?;
    let v = doc.pointer_mut(&path).ok_or("Parent not found")?;
    let key = if parent == ROOT { "surfaces" } else { "children" };
    if !v.is_object() {
        return Err("Invalid parent".into());
    }
    if v.get(key).is_none() {
        v[key] = json!([]);
    }
    let children = v[key].as_array_mut().ok_or("Expected a container")?;
    let i = match args.get("index") {
        Some(n) => n.as_u64().ok_or("Expected non-negative index")? as usize,
        None => children.len(),
    };
    if i > children.len() {
        return Err("Index outside destination".into());
    }
    children.insert(i, item);
    Ok(())
}

fn set_defaults(node: &mut Value, fields: &Value) {
    // Older meters use "value" while new inputs use "default_value".
    // Never let an earlier spelling silently win over the edited value.
    if fields.get("default_value").is_some() && fields.get("value").is_none() {
        if let Some(map) = node.as_object_mut() {
            map.remove("value");
        }
    } else if fields.get("value").is_some() && fields.get("default_value").is_none() {
        if let Some(map) = node.as_object_mut() {
            map.remove("default_value");
        }
    }
    merge(node, fields);
}

fn restyle(node: &mut Value, component: &str) -> Result<()> {
    let source = components()
        .into_iter()
        .find(|p| p["key"] == component)
        .ok_or_else(|| format!("Unknown component {component}"))?;
    let sample = &source["node"];
    let old = string(node, "kind")?.to_owned();
    let kind = string(sample, "kind")?;
    let numeric = matches!(kind, "slider" | "ring") && matches!(old.as_str(), "slider" | "ring");
    if !(numeric
        || (kind == "toggle" && matches!(old.as_str(), "toggle" | "checkbox"))
        || (kind == old && matches!(kind, "button" | "shape" | "chart" | "icon")))
    {
        return Err(format!("Cannot restyle {old} as {component}"));
    }
    let rules: std::collections::BTreeMap<String, Vec<String>> =
        serde_json::from_str(include_str!("../../../bsx/overlay/layouts/style_fields.json")).expect("style field catalog");
    let resize = (node["slider_vertical"] == true) != (sample["slider_vertical"] == true) || (kind != old && kind != "toggle");
    let mut style = sample.get("style").cloned().unwrap_or_else(|| json!({}));
    for k in &rules["preserve"] {
        if resize && matches!(k.as_str(), "width" | "height") {
            continue;
        }
        if let Some(v) = node["style"].get(k) {
            style[k] = v.clone();
        }
    }
    node["style"] = style;
    node["kind"] = json!(kind);
    let mut transfer = |k: &str| {
        if let Some(value) = sample.get(k) {
            node[k] = value.clone();
        } else if let Some(obj) = node.as_object_mut() {
            obj.remove(k);
        }
    };
    for field in &rules["paint"] {
        transfer(field);
    }
    if resize {
        transfer("w");
        transfer("h");
    }
    if numeric {
        for field in &rules["meter"] {
            transfer(field);
        }
        if resize {
            transfer("radius");
        }
        if kind == "slider" || old != "ring" {
            transfer("dial");
        }
    } else if kind == "chart" {
        for field in &rules["chart"] {
            transfer(field);
        }
    } else if kind == "icon" {
        transfer("icon");
    } else if kind == "shape" {
        for field in &rules["shape"] {
            transfer(field);
        }
        let ratio = |k: &str| node[k].as_f64().zip(sample[k].as_f64()).map_or(1., |(a, b)| a / b.max(1.));
        let (sx, sy) = (ratio("w"), ratio("h"));
        if let Some(r) = node["radius"].as_f64() {
            node["radius"] = json!(r * sx.min(sy));
        }
        if let Some(points) = node.get_mut("points").and_then(Value::as_array_mut) {
            for p in points {
                *p = json!([p[0].as_f64().unwrap_or_default() * sx, p[1].as_f64().unwrap_or_default() * sy]);
            }
        }
    }
    Ok(())
}

fn edit_sample(node: &mut Value, args: &Value) -> Result<()> {
    if node["kind"] != "chart" {
        return Err("ui_sample requires a chart".into());
    }
    let i = args["index"]
        .as_u64()
        .filter(|n| *n < 128)
        .ok_or("Expected a sample index from 0 to 127")? as usize;
    let mode = string(args, "mode")?;
    let len = node["samples"].as_array().map_or(0, Vec::len);
    if i > len || (mode != "insert" && i == len) {
        return Err("Sample index out of bounds".into());
    }
    if mode == "insert" && (len == 128 || !args["value"].is_number()) {
        return Err("Insert needs a value and room for one more sample".into());
    }
    if mode == "replace"
        && ["value", "color", "label", "compare"]
            .iter()
            .all(|&key| args.get(key).is_none())
    {
        return Err("Supply a sample field".into());
    }
    for (field, key, fallback) in [
        ("samples", "value", json!(0)),
        ("compare", "compare", json!(0)),
        ("options", "label", json!("")),
        ("colors", "color", json!("#82AEFFFF")),
    ] {
        let value = args.get(key);
        if mode == "replace" && value.is_none() {
            continue;
        }
        if node.get(field).is_none() {
            if value.is_none() || mode == "remove" {
                continue;
            }
            node[field] = json!([]);
        }
        let row = node[field].as_array_mut().ok_or("Expected an array of chart data")?;
        if mode == "remove" {
            if i < row.len() {
                row.remove(i);
            }
            continue;
        }
        if row.len() < len {
            let prev = row.clone();
            for j in row.len()..len {
                row.push(if field == "colors" && !prev.is_empty() {
                    prev[j % prev.len()].clone()
                } else {
                    fallback.clone()
                });
            }
        }
        match mode {
            "insert" => row.insert(i, value.cloned().unwrap_or(fallback)),
            "replace" => row[i] = value.cloned().ok_or("Missing replacement")?,
            _ => return Err("Use insert, replace or remove".into()),
        }
    }
    if let Some(prev) = node["value"].as_u64() {
        let ix = prev.min(len.saturating_sub(1) as u64);
        node["value"] = json!(match mode {
            "insert" if len > 0 && ix >= i as u64 => ix + 1,
            "remove" if ix > i as u64 || ix + 1 == len as u64 => ix.saturating_sub(1),
            _ => ix,
        });
    }
    Ok(())
}

fn edit_point(node: &mut Value, a: &Value) -> Result<()> {
    if node["kind"] != "shape" {
        return Err("Only shapes have vector points".into());
    }
    let points = node
        .get_mut("points")
        .and_then(Value::as_array_mut)
        .ok_or("Shape has no editable points")?;
    let i = a["index"].as_u64().filter(|v| *v < 64).ok_or("Invalid point index")? as usize;
    match string(a, "mode")? {
        "insert" if i <= points.len() => points.insert(i, a["point"].clone()),
        "remove" if i < points.len() => {
            points.remove(i);
        }
        "replace" if i < points.len() => points[i] = a["point"].clone(),
        _ => return Err("Invalid point edit or index".into()),
    }
    Ok(())
}

fn insert_component(doc: &mut Value, args: &Value) -> Result<()> {
    let parent = string(args, "parent")?;
    let id = string(args, "id")?;
    let key = string(args, "component")?;
    let path = locate(doc, parent)?;
    if path.is_empty() {
        return Err("A component needs a surface or container".into());
    }
    let part = components()
        .into_iter()
        .find(|p| p["key"] == key)
        .ok_or_else(|| format!("Unknown component {key}"))?;
    let mut node = part["node"].clone();
    node["id"] = json!(id);
    node["layer_name"] = part["title"].clone();
    for (field, suffix) in [("bind", ""), ("action", ""), ("bind_x", "_x"), ("bind_y", "_y")] {
        if node[field].is_string() {
            node[field] = json!(format!("{id}{suffix}"));
        }
    }
    if let Some(fields) = args.get("patch") {
        if !fields.is_object() || ["id", "kind", "children"].iter().any(|k| fields.get(*k).is_some()) {
            return Err("Component patch must preserve id, kind and structure".into());
        }
        set_defaults(&mut node, fields);
    }
    if let Some(pos) = args.get("position") {
        let coords = pos
            .as_array()
            .filter(|v| v.len() == 2 && v.iter().all(Value::is_number))
            .ok_or("Expected a numeric [x,y] pair")?;
        if !path.contains("/children/") {
            node["floating"] = json!(true);
        } else if doc.pointer(&path).ok_or("Unknown parent")?["kind"] != "stack" {
            return Err("Free placement needs a surface or stack".into());
        }
        node["x"] = coords[0].clone();
        node["y"] = coords[1].clone();
        if let Some(style) = node.get_mut("style").and_then(Value::as_object_mut) {
            style.remove("pos_x");
            style.remove("pos_y");
        }
    }
    insert(doc, args, node)
}

fn translate_layers(doc: &mut Value, args: &Value) -> Result<()> {
    let ids = args["targets"]
        .as_array()
        .filter(|a| (1..=512).contains(&a.len()))
        .ok_or("Expected 1..512 layer IDs")?;
    let delta = |k: &str| match args.get(k) {
        Some(n) => n.as_f64().ok_or("Offsets must be numbers"),
        None => Ok(0.0),
    };
    let (dx, dy) = (delta("dx")?, delta("dy")?);
    if dx == 0. && dy == 0. {
        return Err("Supply a nonzero dx or dy".into());
    }
    let mut paths = BTreeSet::new();
    for id in ids {
        let path = locate(doc, id.as_str().ok_or("Expected layer ID")?)?;
        if path.is_empty() || !paths.insert(path) {
            return Err("Expected unique surface or layer IDs".into());
        }
    }
    for path in &paths {
        let mut ancestor = path.as_str();
        let mut covered = false;
        loop {
            let item = doc.pointer(ancestor).ok_or("Missing layer")?;
            if item["locked"] == true {
                return Err(format!("Unlock {} before moving", item["id"]));
            }
            let Some((parent, _)) = ancestor.rsplit_once("/children/") else {
                break;
            };
            covered |= paths.contains(parent);
            ancestor = parent;
        }
        // A selected child already moves with a selected ancestor.
        if covered {
            continue;
        }
        let parent = path.rsplit_once("/children/").and_then(|(p, _)| doc.pointer(p));
        let stack = parent.is_some_and(|p| p["kind"] == "stack");
        let surface = parent.is_none();
        let direct = path.matches("/children/").count() == 1;
        let item = doc.pointer_mut(path).ok_or("Missing layer")?;
        let absolute = surface || stack || (direct && item["floating"] == true);
        for (axis, alias, offset, d) in [("x", "pos_x", "offset_x", dx), ("y", "pos_y", "offset_y", dy)] {
            if d == 0.0 {
                continue;
            }
            let key = if absolute { axis } else { offset };
            let mut start = item[key].as_f64().unwrap_or_default();
            if stack {
                if let Some(st) = item.get_mut("style").and_then(Value::as_object_mut) {
                    if let Some(n) = st.remove(alias).and_then(|v| v.as_f64()) {
                        start = n;
                    }
                }
            }
            if (start + d).abs() > if absolute { 16384. } else { 8192. } {
                return Err("Movement outside the supported coordinate range".into());
            }
            item[key] = json!(start + d);
        }
    }
    Ok(())
}

fn edit(d: &mut Draft, op: &str, a: &Value) -> Result<()> {
    if op == "theme" {
        return apply_theme(&mut d.doc, a);
    }
    if op == "skin" {
        if !a["patch"].is_object() || a["patch"].get("player_page").is_some() {
            return Err("Edit player_page using node tools".into());
        }
        if d.skin.is_none() {
            let owner = string(a, "owner")?;
            d.skin = Some(json!({"schema":"bsx.skin/1","enabled":true,"owner":owner}));
        }
        merge(d.skin.as_mut().unwrap(), &a["patch"]);
        return Ok(());
    }
    if op == "component" {
        return insert_component(&mut d.doc, a);
    }
    if op == "transform" {
        return translate_layers(&mut d.doc, a);
    }
    if op == "insert" {
        return insert(&mut d.doc, a, a["element"].clone());
    }
    let id = string(a, "target")?;
    let ptr = locate(&d.doc, id)?;
    match op {
        "restyle" | "point" | "sample" => {
            let mut cursor = ptr.as_str();
            while !cursor.is_empty() {
                if d.doc.pointer(cursor).is_some_and(|v| v["locked"] == true) {
                    return Err("Unlock the target layer and its parents first".into());
                }
                let Some((parent, _)) = cursor.rsplit_once("/children/") else {
                    break;
                };
                cursor = parent;
            }
            let node = d.doc.pointer_mut(&ptr).ok_or("Missing element")?;
            if op == "sample" {
                edit_sample(node, a)?;
            } else if op == "point" {
                edit_point(node, a)?;
            } else {
                restyle(node, string(a, "component")?)?;
            }
        }
        "patch" | "bind" => {
            let fields = if op == "patch" { &a["patch"] } else { &a["bindings"] };
            let map = fields.as_object().ok_or("Expected a field object")?;
            if op == "bind" && (ptr.is_empty() || map.keys().any(|k| !BINDINGS.contains(&k.as_str()))) {
                return Err("ui_bind only accepts the binding properties from ui_catalog".into());
            }
            if map.contains_key("children") || map.contains_key("surfaces") {
                return Err("Use structural tools to change the hierarchy".into());
            }
            if id == ROOT {
                if let Some(theme) = fields.get("theme").filter(|v| v.is_object()) {
                    if let Some(id) = theme.get("preset").filter(|v| v.is_string()) {
                        apply_theme(&mut d.doc, &json!({"preset":id}))?;
                    } else if theme.get("bg_gradient_end").is_some() || PALETTE_KEYS.iter().any(|k| theme.get(*k).is_some()) {
                        link_legacy_paints(&mut d.doc);
                    }
                }
            }
            let v = d.doc.pointer_mut(&ptr).ok_or("Element missing")?;
            if !v.is_object() {
                return Err("Invalid target".into());
            }
            // A stack can have both explicit positions and old style overrides.
            for (key, alias) in [("x", "pos_x"), ("y", "pos_y"), ("w", "width"), ("h", "height")] {
                if map.contains_key(key) {
                    if let Some(st) = v.get_mut("style").and_then(Value::as_object_mut) {
                        st.remove(alias);
                    }
                }
            }
            set_defaults(v, fields);
        }
        "move" | "delete" | "duplicate" => {
            let (base, i) = ptr.rsplit_once('/').ok_or("Cannot move, duplicate or delete the document")?;
            let idx: usize = i.parse().map_err(|_| "Invalid index")?;
            let siblings = d
                .doc
                .pointer_mut(base)
                .and_then(Value::as_array_mut)
                .ok_or("Missing parent")?;
            if op == "duplicate" {
                fn rename(v: &mut Value, prefix: &str) {
                    if let Some(children) = v["children"].as_array().cloned() {
                        let mut children = children;
                        for child in &mut children {
                            if let Some(name) = child["id"].as_str() {
                                child["id"] = Value::String(format!("{prefix}_{name}"));
                            }
                            rename(child, prefix);
                        }
                        v["children"] = Value::Array(children);
                    }
                }
                let newid = string(a, "new_id")?;
                let mut copy = siblings[idx].clone();
                copy["id"] = json!(newid);
                rename(&mut copy, newid);
                siblings.insert(idx + 1, copy);
            } else {
                let el = siblings.remove(idx);
                if op == "move" {
                    if (base == "/surfaces") != (string(a, "parent")? == ROOT) {
                        return Err("Cannot convert a surface to a widget or vice versa".into());
                    }
                    insert(&mut d.doc, a, el)?;
                }
            }
        }
        _ => return Err(format!("Unknown UI edit {op}")),
    }
    Ok(())
}

fn root(cfg: &McpConfig) -> Result<&Path> {
    let p = cfg
        .ui_root
        .as_deref()
        .ok_or("Start cdal-studio mcp --ui-root <authoring folder> for file access")?;
    if !p.is_dir() || p.ancestors().any(scripter::is_symlink_or_junction) {
        return Err("Expected a local folder without links or junctions".into());
    }
    Ok(p)
}

fn read(path: &Path) -> Result<Option<Vec<u8>>> {
    if scripter::is_symlink_or_junction(path) {
        return Err("Refusing linked document".into());
    }
    match fs::metadata(path) {
        Ok(m) if m.is_file() && m.len() <= MAX_BYTES as u64 => fs::read(path).map(Some).map_err(|e| e.to_string()),
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => Ok(None),
        _ => Err("Expected a regular document up to 256 KiB".into()),
    }
}

pub fn save_designer_document(folder: &Path, file: &str, expected: Option<&str>, text: &str) -> Result<()> {
    if !folder.is_dir() || folder.ancestors().any(scripter::is_symlink_or_junction) {
        return Err("Select a local folder without links or junctions".into());
    }
    let schema = match file {
        UI_FILE => "bsx.ui/1",
        SKIN_FILE => "bsx.skin/1",
        _ => return Err("Expected ui.json or skin.json".into()),
    };
    if text.len() > MAX_BYTES {
        return Err("Document exceeds 256 KiB".into());
    }
    let v: Value = serde_json::from_str(text.trim_start_matches('\u{feff}')).map_err(|e| e.to_string())?;
    if v["schema"] != schema {
        return Err(format!("Expected {schema}"));
    }
    if file == SKIN_FILE {
        scripter::validate_ui_skin_json(text)?;
    }
    save(&folder.join(file), expected.map(str::as_bytes), text.as_bytes())
}

/// Desktop Code panel only. The MCP file interface remains JSON-only.
/// A binding can be a new script or an import for a mod with an existing entry point.
pub fn create_designer_binding(folder: &Path, text: &str) -> Result<String> {
    if !folder.is_dir() || folder.ancestors().any(scripter::is_symlink_or_junction) {
        return Err("Select a local folder without links or junctions".into());
    }
    if text.is_empty() || text.len() > MAX_BYTES {
        return Err("Expected a Lua binding up to 256 KiB".into());
    }
    for file in ["main.lua", "ui_binding.lua"] {
        let path = folder.join(file);
        if path.try_exists().map_err(|e| e.to_string())? {
            if scripter::is_symlink_or_junction(&path) || !path.is_file() {
                return Err(format!("Expected a regular {file} file"));
            }
            if path.metadata().map_err(|e| e.to_string())?.len() == text.len() as u64
                && read(&path)?.as_deref() == Some(text.as_bytes())
            {
                return Ok(file.to_string());
            }
            continue;
        }
        save(&path, None, text.as_bytes())?;
        return Ok(file.to_string());
    }
    Err("Both main.lua and ui_binding.lua contain other code. Use Copy and merge your changes in Lua Scripter.".into())
}

fn save(path: &Path, expected: Option<&[u8]>, bytes: &[u8]) -> Result<()> {
    use std::sync::atomic::{AtomicU64, Ordering};
    static NEXT: AtomicU64 = AtomicU64::new(1);
    let temp = path.with_file_name(format!(
        ".designer-{}-{}.tmp",
        std::process::id(),
        NEXT.fetch_add(1, Ordering::Relaxed)
    ));
    let mut f = fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(&temp)
        .map_err(|e| e.to_string())?;
    let result = (|| {
        f.write_all(bytes).and_then(|_| f.sync_all()).map_err(|e| e.to_string())?;
        drop(f);
        if read(path)?.as_deref() != expected {
            return Err("File already exists or changed on disk. Reload the file before editing it.".into());
        }
        if expected.is_none() {
            // A concurrent creator must win. Never replace a file we didn't open.
            fs::hard_link(&temp, path).map_err(|e| e.to_string())?;
        } else {
            fs::rename(&temp, path).map_err(|e| e.to_string())?;
        }
        Ok(())
    })();
    let _ = fs::remove_file(temp);
    result
}

fn render(cfg: &McpConfig, d: &Draft, panels: Option<&Value>, a: &Value) -> Result<Value> {
    let mode = a["mode"].as_str().unwrap_or(match &d.skin {
        Some(skin) if skin["window"]["mode"] == "solo" => "solo",
        Some(_) => "hub",
        None => "custom",
    });
    if mode != "custom" && d.skin.is_none() {
        return Err("Use ui_skin to wrap the document first".into());
    }
    let mut design = a.get("design").cloned().unwrap_or_else(|| json!({}));
    if !design.is_object() {
        return Err("Expected design object".into());
    }
    if let Some(hover) = design.get("hover") {
        if !hover.as_array().is_some_and(|p| p.len() == 2 && p.iter().all(Value::is_number)) {
            return Err("Use hover [x,y] in output pixels".into());
        }
    }
    if let Some(gestures) = design.get_mut("gestures") {
        let gestures = gestures.as_array_mut().ok_or("Expected gestures array")?;
        if gestures.len() > 24 {
            return Err("Maximum 24 preview gestures".into());
        }
        for g in gestures {
            if let Some(target) = g.get("target") {
                if !target.as_str().is_some_and(|id| !id.is_empty()) {
                    return Err("Expected target id".into());
                }
                for key in ["from", "to"] {
                    if let Some(v) = g.get(key) {
                        if !v.as_array().is_some_and(|p| {
                            p.len() == 2 && p.iter().all(|n| n.as_f64().is_some_and(|x| (0.0..=1.0).contains(&x)))
                        }) {
                            return Err("Use normalized [x,y] pairs between 0 and 1".into());
                        }
                    }
                }
                continue;
            }
            for (p, end) in [("x", "x2"), ("y", "y2")] {
                if !g[p].is_number() {
                    return Err("Gestures require x and y".into());
                }
                if g.get(end).is_none() {
                    g[end] = g[p].clone();
                }
            }
        }
    }
    let dimension = |key: &str, min: u64, max: u64, default: u64| -> Result<u32> {
        let v = match a.get(key) {
            None => default,
            Some(val) => val.as_u64().ok_or("Expected positive integer")?,
        };
        if v < min || v > max {
            return Err(format!("{key} must be {min}..{max}"));
        }
        Ok(v as u32)
    };
    let scale = dimension("ui_scale", 0, 175, 100)?;
    if (1..85).contains(&scale) {
        return Err("Use 0 for auto scale or 85..175".into());
    }
    let owner = d
        .skin
        .as_ref()
        .and_then(|s| s["owner"].as_str())
        .or_else(|| d.doc["id"].as_str())
        .unwrap_or("preview");
    if design.get("name").is_none() {
        design["name"] = json!(owner);
    }
    let r = scripter::render_overlay_snapshot(&scripter::OverlaySnapshotRequest {
        owner: owner.into(),
        mode: mode.into(),
        panels_json: panels.map(Value::to_string).unwrap_or_default(),
        skin_json: if mode == "custom" {
            None
        } else {
            Some(d.export().to_string())
        },
        custom_ui_json: (mode == "custom").then(|| d.doc.to_string()),
        active_panel_id: match a.get("active_panel_id") {
            Some(id) => Some(id.as_u64().filter(|v| *v > 0).ok_or("Expected a positive panel ID")?),
            None => None,
        },
        game_dir: None,
        mod_dir: if cfg.ui_root.is_some() {
            Some(root(cfg)?.to_string_lossy().to_string())
        } else {
            None
        },
        sdk_dir: cfg.sdk.as_ref().map(|p| p.to_string_lossy().to_string()),
        theme: a["theme"].as_str().map(String::from),
        ui_scale: Some(scale),
        design: Some(design),
        width: dimension("width", 320, 7680, 1920)?,
        height: dimension("height", 240, 4320, 1080)?,
    })?;
    if !r.ok {
        return Err(r.error.unwrap_or_else(|| "Native preview failed".into()));
    }
    let mut result = json!({"width":r.width,"height":r.height,"bounds":r.window_rect,"layout":r.layout});
    if a["image"] != false {
        result["_png"] = json!(r.png_data_url.strip_prefix("data:image/png;base64,").ok_or("Missing PNG")?);
    }
    Ok(result)
}

impl Designer {
    pub(super) fn call(&self, cfg: &McpConfig, name: &str, a: &Value) -> Result<Value> {
        if name == "ui_catalog" {
            return Ok(catalog(cfg));
        }
        let mut s = self.0.lock().map_err(|_| "Designer session unavailable")?;
        if let Some(v) = a.get("revision") {
            if v.as_u64() != Some(s.revision) {
                return Err(format!("Stale draft. Current revision is {}", s.revision));
            }
        }
        let mut result = match name {
            "ui_assets" => {
                let mut assets = serde_json::to_value(scripter::list_ui_assets("mod", None, None, Some(root(cfg)?))?)
                    .map_err(|e| e.to_string())?;
                if let Some(list) = assets.as_array_mut() {
                    for obj in list.iter_mut().filter_map(Value::as_object_mut) {
                        obj.remove("data_url");
                    }
                }
                json!({"assets":assets})
            }
            "ui_controls" => {
                let dump = scripter::inspect_mod_ui_offline(root(cfg)?, cfg.sdk.as_deref(), a["language"].as_str())?;
                let mut controls = vec![];
                for p in dump["panels"].as_array().ok_or("Missing panels")? {
                    for w in p["widgets"]
                        .as_array()
                        .into_iter()
                        .flatten()
                        .filter(|w| w["key"].as_str().is_some_and(|k| !k.is_empty()))
                    {
                        controls.push(json!({"owner":p["owner"],"panel":p["title"],"key":w["key"],"kind":w["kind_name"],"label":w["label"],"min":w["min_value"],"max":w["max_value"]}));
                    }
                }
                s.panels = Some(dump);
                json!({"controls":controls})
            }
            "ui_new" | "ui_open" => {
                let (d, bytes) = if name == "ui_open" {
                    let filename = match a["file"].as_str().unwrap_or(UI_FILE) {
                        UI_FILE => UI_FILE,
                        SKIN_FILE => SKIN_FILE,
                        _ => return Err("Use ui.json or skin.json".into()),
                    };
                    let b = read(&root(cfg)?.join(filename))?.ok_or("No such document")?;
                    let d = Draft::import(
                        serde_json::from_slice(b.strip_prefix(&[239, 187, 191]).unwrap_or(&b)).map_err(|e| e.to_string())?,
                    )?;
                    if d.file() != filename {
                        return Err("Wrong schema for this file".into());
                    }
                    (d, Some(b))
                } else {
                    let mut d = Draft::import(match a.get("document") {
                        Some(v) => v.clone(),
                        None => {
                            let mut doc = template(a["template"].as_str().unwrap_or("blank"))?;
                            let owner = a.get("bind_owner").or_else(|| a.get("owner")).and_then(Value::as_str);
                            if a.get("owner").is_some() && a["owner"].as_str() != owner {
                                return Err("Player page bindings must match owner".into());
                            }
                            if let Some(surfaces) = doc["surfaces"].as_array_mut() {
                                for surface in surfaces {
                                    keep_bindings(surface, owner);
                                }
                            }
                            doc
                        }
                    })?;
                    if let Some(owner) = a.get("owner") {
                        edit(&mut d, "skin", &json!({"owner":owner,"patch":{"owner":owner}}))?;
                    }
                    (d, None)
                };
                let outline = d.validate()?;
                let file = d.file();
                s.current = Some(d);
                s.disk.clear();
                if let Some(b) = bytes {
                    s.disk.insert(file, b);
                }
                s.undo.clear();
                s.redo.clear();
                s.revision += 1;
                json!({"file":file,"outline":outline})
            }
            _ => {
                let current = s.current.as_ref().ok_or("Start with ui_new or ui_open")?;
                match name {
                    "ui_inspect" => {
                        if let Some(id) = a["target"].as_str() {
                            json!({"element":current.doc.pointer(&locate(&current.doc,id)?)})
                        } else {
                            match a["view"].as_str().unwrap_or("outline") {
                                "outline" => json!({"outline":current.validate()?}),
                                "document" => json!({"document":current.export()}),
                                "theme" | "state" => json!({"value":current.doc[a["view"].as_str().unwrap()]}),
                                "skin" => json!({"skin":current.skin}),
                                _ => return Err("Unknown inspector view".into()),
                            }
                        }
                    }
                    "ui_render" => render(cfg, current, s.panels.as_ref(), a)?,
                    "ui_save" => {
                        current.validate()?;
                        let path = root(cfg)?.join(current.file());
                        let data = serde_json::to_vec(&current.export()).map_err(|e| e.to_string())?;
                        let file = current.file();
                        save(&path, s.disk.get(file).map(Vec::as_slice), &data)?;
                        let len = data.len();
                        s.disk.insert(file, data);
                        json!({"saved":path,"bytes":len})
                    }
                    "ui_undo" | "ui_redo" => {
                        let undo = name == "ui_undo";
                        let previous = if undo { s.undo.pop() } else { s.redo.pop() }.ok_or("No more history")?;
                        let displaced = s.current.replace(previous).unwrap();
                        if undo {
                            s.redo.push(displaced);
                        } else {
                            s.undo.push(displaced);
                        }
                        s.revision += 1;
                        json!({"ok":true})
                    }
                    _ => {
                        let mut next = current.clone();
                        if name == "ui_batch" {
                            let ops = a["operations"].as_array().ok_or("Missing operations")?;
                            if !(1..=64).contains(&ops.len()) {
                                return Err("Batch requires 1..64 edits".into());
                            }
                            for (i, op) in ops.iter().enumerate() {
                                edit(&mut next, string(op, "op")?, op).map_err(|e| format!("Edit {} failed: {e}", i + 1))?;
                                next.validate().map_err(|e| format!("Edit {} failed: {e}", i + 1))?;
                            }
                        } else {
                            edit(&mut next, name.trim_start_matches("ui_"), a)?;
                            next.validate()?;
                        }
                        let previous = s.current.replace(next).unwrap();
                        if s.undo.len() == HISTORY {
                            s.undo.remove(0);
                        }
                        s.undo.push(previous);
                        s.redo.clear();
                        s.revision += 1;
                        json!({"ok":true})
                    }
                }
            }
        };
        result["revision"] = json!(s.revision);
        Ok(result)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn library_matches_the_editor_and_layer_moves_are_atomic() {
        let c = McpConfig::default();
        let run = |n: &str, a: Value| c.designer.call(&c, n, &a);
        let catalog = run("ui_catalog", json!({})).unwrap();
        let parts = catalog["components"].as_array().unwrap();
        assert!(parts.len() >= 88);
        run("ui_new", json!({"template":"blank"})).unwrap();
        for part in parts {
            let key = part["key"].as_str().unwrap();
            run(
                "ui_component",
                json!({"component":key,"id":key,"parent":"main","position":[4,8]}),
            )
            .unwrap();
        }
        let call = |id: &str| run("ui_inspect", json!({"target":id})).unwrap()["element"].clone();
        assert_eq!(call("aperture")["face"], "plain");
        assert_eq!(call("matrix")["bind_x"], "matrix_x");
        run("ui_restyle", json!({"target":"aperture","component":"cut"})).unwrap();
        assert_eq!(call("aperture")["kind"], "slider");
        assert_eq!(call("aperture")["bind"], "aperture");
        assert_eq!(call("aperture")["x"], 4);
        assert!(call("aperture")["face"].is_null());
        run("ui_patch", json!({"target":"aperture","patch":{"default_value":87}})).unwrap();
        assert!(call("aperture")["value"].is_null());
        for patch in [
            json!({"response":0}),
            json!({"thumb":"paper"}),
            json!({"segments":1.5}),
            json!({"locked":"yes"}),
        ] {
            assert!(run("ui_patch", json!({"target":"aperture","patch":patch})).is_err());
        }
        run("ui_point", json!({"target":"path","mode":"replace","index":1,"point":[3,6]})).unwrap();
        assert!(run("ui_point", json!({"target":"path","mode":"remove","index":1})).is_err());
        assert_eq!(call("path")["points"][1], json!([3, 6]));
        assert!(run("ui_restyle", json!({"target":"matrix","component":"iris"})).is_err());
        assert_eq!(call("fine")["floating"], true);
        run("ui_transform", json!({"targets":["fine","matrix"],"dx":90,"dy":-1.5})).unwrap();
        assert_eq!(call("fine")["x"].as_f64(), Some(94.));
        assert_eq!(call("matrix")["y"].as_f64(), Some(6.5));
        run("ui_undo", json!({})).unwrap();
        assert_eq!(call("fine")["x"], 4);
        run("ui_new", json!({"template":"performance"})).unwrap();
        run("ui_transform", json!({"targets":["frames","fps"],"dy":7})).unwrap();
        assert_eq!(call("frames")["y"].as_f64(), Some(62.));
        assert_eq!(call("fps")["y"].as_f64(), Some(46.));
        let data = call("fps")["samples"].clone();
        run(
            "ui_sample",
            json!({"target":"fps","mode":"insert","index":0,"value":128,"label":"Start","color":"#882ACC"}),
        )
        .unwrap();
        assert_eq!(call("fps")["value"], 8);
        assert_eq!(call("fps")["options"][0], "Start");
        assert_eq!(call("fps")["samples"][1], data[0]);
        run("ui_sample", json!({"target":"fps","mode":"replace","index":1,"value":123})).unwrap();
        assert!(run("ui_sample", json!({"target":"fps","mode":"replace","index":0,"value":"129"})).is_err());
        assert_eq!(call("fps")["samples"][0], 128);
        run("ui_sample", json!({"target":"fps","mode":"remove","index":0})).unwrap();
        run("ui_restyle", json!({"target":"fps","component":"trend"})).unwrap();
        let chart = call("fps");
        assert_eq!(chart["plot"], "area");
        assert_eq!(chart["value"], 7);
        assert_eq!(chart["samples"][0], 123);
        assert_eq!(chart["bind"], "frame");
        assert_eq!(chart["data_bind"], "fps");
        assert!(run("ui_patch", json!({"target":"fps","patch":{"samples":vec![1;129]}})).is_err());
        run("ui_patch", json!({"target":"frames","patch":{"locked":true}})).unwrap();
        assert!(run(
            "ui_batch",
            json!({"operations":[
                {"op":"component","parent":"performance","id":"extra","component":"launch"},
                {"op":"transform","targets":["fps","extra"],"dx":1}
            ]})
        )
        .is_err());
        assert!(run("ui_inspect", json!({"target":"extra"})).is_err());
        run("ui_new", json!({"template":"camera_studio"})).unwrap();
        run("ui_transform", json!({"targets":["roll"],"dx":10})).unwrap();
        assert_eq!(call("roll")["offset_x"].as_f64(), Some(10.));
        assert!(run(
            "ui_component",
            json!({"parent":"optics","component":"aperture","id":"extra","position":[1,2]})
        )
        .is_err());
    }

    #[test]
    fn designer_palettes_preserve_bindings_and_undo_as_one_edit() {
        let c = McpConfig::default();
        let run = |n: &str, a: Value| c.designer.call(&c, n, &a);
        let inspect = |id: &str| run("ui_inspect", json!({"target":id})).unwrap()["element"].clone();
        let theme = || run("ui_inspect", json!({"view":"theme"})).unwrap()["value"].clone();
        run("ui_new", json!({"template":"photo"})).unwrap();
        assert!(inspect("fov").get("bind_widget").is_none());
        run("ui_new", json!({"template":"photo","bind_owner":"crimson_frame"})).unwrap();
        let bound = inspect("fov");
        assert_eq!(bound["bind_widget"], "crimson_frame::slider:FOV (deg)");
        let before = theme();
        for bad in [
            json!({"preset":"missing"}),
            json!({"colors":{"text":"$text"}}),
            json!({"colors":{"bg":"#ABCZ00"}}),
            json!({"colors":{"radius":"#123456"}}),
        ] {
            assert!(run("ui_theme", bad).is_err());
        }
        assert!(run(
            "ui_batch",
            json!({"operations":[
                {"op":"theme","preset":"studio_light"},
                {"op":"delete","target":"missing"}
            ]})
        )
        .is_err());
        assert_eq!(theme(), before);
        run("ui_theme", json!({"preset":"studio_light","colors":{"accent":"#FC2233"}})).unwrap();
        let light = theme();
        assert_eq!(light["preset"], "studio_light");
        assert_eq!(light["accent"], "#FC2233");
        assert_ne!(light["surface"], before["surface"]);
        for k in ["radius", "padding", "spacing", "border_width"] {
            assert_eq!(light[k], before[k]);
        }
        assert_eq!(inspect("fov"), bound);
        run("ui_undo", json!({})).unwrap();
        assert_eq!(theme(), before);
        run(
            "ui_patch",
            json!({"target":"@document","patch":{"theme":{"preset":"studio_light"}}}),
        )
        .unwrap();
        assert_eq!(theme()["surface"], light["surface"]);
    }

    #[test]
    fn theme_switch_pins_implicit_native_geometry() {
        let mut bare = template("blank").unwrap();
        apply_theme(&mut bare, &json!({"preset":"studio_light"})).unwrap();
        assert_eq!(bare["theme"]["radius"], 8);
        assert_eq!(bare["theme"]["spacing"], 8);
        assert_eq!(bare["theme"]["padding"], 12);
        let mut old = json!({"theme":{"preset":"Tactical","padding":19},"surfaces":[]});
        apply_theme(&mut old, &json!({"preset":"porcelain"})).unwrap();
        assert_eq!(old["theme"]["radius"], 8);
        assert_eq!(old["theme"]["padding"], 19);
        assert_eq!(old["theme"]["shadow_size"], 14);
        assert_eq!(palettes().len(), 9);
    }

    #[test]
    fn relink_only_untouched_legacy_starter_properties() {
        let mut d = json!({"theme":{"radius":15},"surfaces":[
            {"id":"lens","children":[
                {"id":"plate","fill":"#1b1d22ff","stroke":"#904330FF"},
                {"id":"lens_title","style":{"color":"#FAFAFCFF"}}
            ]},
            {"id":"personal","children":[{"id":"plate","fill":"#1B1D22FF"}]}
        ]});
        apply_theme(&mut d, &json!({"preset":"studio_light"})).unwrap();
        assert_eq!(d["surfaces"][0]["children"][0]["fill"], "$surface");
        assert_eq!(d["surfaces"][0]["children"][0]["stroke"], "#904330FF");
        assert_eq!(d["surfaces"][0]["children"][1]["style"]["color"], "$text");
        assert_eq!(d["surfaces"][1]["children"][0]["fill"], "#1B1D22FF");
        d["surfaces"][0]["children"][0]["fill"] = json!("#1B1D22FF");
        apply_theme(&mut d, &json!({"preset":"cdal_dark"})).unwrap();
        assert_eq!(d["surfaces"][0]["children"][0]["fill"], "#1B1D22FF");
        assert_eq!(d["theme"]["radius"], 15);
    }

    #[test]
    fn edit_and_rollback_keep_stable_ids_and_sessions() {
        let c = McpConfig::default();
        let run = |n: &str, a: Value| c.designer.call(&c, n, &a);
        for id in TEMPLATES {
            run("ui_new", json!({"template":id})).unwrap();
        }
        run("ui_new", json!({"template":"camera_studio","bind_owner":"crimson_frame"})).unwrap();
        run(
            "ui_insert",
            json!({"parent":"camera","element":{"id":"tools","kind":"stack"}}),
        )
        .unwrap();
        run(
            "ui_batch",
            json!({"operations":[
                {"op":"duplicate","target":"optics","new_id":"copy"},
                {"op":"move","target":"copy","parent":"tools"},
                {"op":"bind","target":"copy_fov","bindings":{"bind_widget":null,"bind":"local_fov"}},
                {"op":"patch","target":"copy_fov","patch":{"style":{"corners":[1,2,3,4],"edge":"cut"}}}
            ]}),
        )
        .unwrap();
        let target = json!({"target":"copy_fov"});
        let before = run("ui_inspect", target.clone()).unwrap();
        assert_eq!(before["element"]["bind"], "local_fov");
        assert!(before["element"].get("bind_widget").is_none());
        for fail in [
            json!({"op":"delete","target":"missing"}),
            json!({"op":"patch","target":"camera_columns","patch":{"min_column_width":-1}}),
            json!({"op":"insert","parent":"camera","element":{"kind":"row","id":"tools"}}),
            json!({"op":"move","target":"tools","parent":"copy"}),
            json!({"op":"patch","target":"tools","patch":{"style":{"corners":[42]}}}),
        ] {
            assert!(run(
                "ui_batch",
                json!({"operations":[{"op":"patch","target":"copy_fov","patch":{"w":5}},fail]})
            )
            .is_err());
            assert_eq!(before, run("ui_inspect", target.clone()).unwrap());
        }
        run("ui_undo", json!({})).unwrap();
        assert!(run("ui_inspect", target.clone()).is_err());
        run("ui_redo", json!({})).unwrap();
        assert_eq!(run("ui_inspect", target).unwrap()["element"], before["element"]);
        assert!(run("ui_delete", json!({"target":"copy","revision":0})).is_err());
        assert!(run("ui_save", json!({})).is_err());
        let other = McpConfig::default();
        assert!(other.designer.call(&other, "ui_inspect", &json!({})).is_err());
    }

    #[test]
    fn only_save_our_open_version_and_explicit_names() {
        let dir = std::env::temp_dir().join(format!(
            "cdal-ui-draft-{}-{}",
            std::process::id(),
            std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .unwrap()
                .as_nanos()
        ));
        fs::create_dir(&dir).unwrap();
        struct Clean(std::path::PathBuf);
        impl Drop for Clean {
            fn drop(&mut self) {
                let _ = fs::remove_dir_all(&self.0);
            }
        }
        let _cleanup = Clean(dir.clone());
        let c = McpConfig {
            ui_root: Some(dir.clone()),
            ..Default::default()
        };
        let run = |n: &str, a: Value| c.designer.call(&c, n, &a);
        run("ui_new", json!({"template":"focus"})).unwrap();
        assert!(run("ui_open", json!({"file":"../ui.json"})).is_err());
        assert!(save_designer_document(&dir, "script.json", None, "{}").is_err());
        run("ui_save", json!({})).unwrap();
        let path = dir.join(UI_FILE);
        let original = fs::read_to_string(&path).unwrap();
        run("ui_new", json!({})).unwrap();
        assert!(run("ui_save", json!({})).is_err());
        run("ui_open", json!({})).unwrap();
        run("ui_patch", json!({"target":"focus_panel","patch":{"w_pct":0.4}})).unwrap();
        fs::write(&path, "updated externally").unwrap();
        assert!(run("ui_save", json!({})).is_err());
        assert_eq!(fs::read_to_string(&path).unwrap(), "updated externally");
        fs::write(&path, &original).unwrap();
        run("ui_save", json!({})).unwrap();
        run("ui_skin", json!({"owner":"sample","patch":{"window":{"show_brand":false}}})).unwrap();
        run("ui_save", json!({})).unwrap();
        run("ui_open", json!({"file":"skin.json"})).unwrap();
        assert_eq!(
            run("ui_inspect", json!({"view":"skin"})).unwrap()["skin"]["window"]["show_brand"],
            false
        );
        assert_eq!(fs::read_dir(&dir).unwrap().count(), 2);
        assert!(save_designer_document(&dir, "main.lua", None, "return true").is_err());
        assert_eq!(create_designer_binding(&dir, "-- main").unwrap(), "main.lua");
        assert_eq!(create_designer_binding(&dir, "-- main").unwrap(), "main.lua");
        assert_eq!(create_designer_binding(&dir, "-- module").unwrap(), "ui_binding.lua");
        assert!(create_designer_binding(&dir, "-- preserve both").is_err());
        assert_eq!(fs::read_to_string(dir.join("main.lua")).unwrap(), "-- main");
        assert_eq!(fs::read_to_string(dir.join("ui_binding.lua")).unwrap(), "-- module");
        assert_eq!(fs::read_dir(&dir).unwrap().count(), 4);
    }

    #[test]
    #[ignore = "requires the native BSX overlay snapshot renderer"]
    fn native_designer_mcp_interaction() {
        let c = McpConfig::default();
        let run = |n: &str, a: Value| c.designer.call(&c, n, &a).unwrap();
        run("ui_new", json!({"template":"waypoint"}));
        run(
            "ui_patch",
            json!({"target":"waypoint_panel","patch":{"w_pct":0.5,"h_pct":0.5}}),
        );
        let r = run("ui_render", json!({"width":2560,"height":1440}));
        assert_eq!(r["bounds"][2].as_f64(), Some(1280.));
        assert_eq!(r["bounds"][3].as_f64(), Some(720.));
        assert!(r["_png"].as_str().unwrap().starts_with("iVBOR"));
        let btn = &r["layout"]["items"]
            .as_array()
            .unwrap()
            .iter()
            .find(|i| i["id"] == "pin")
            .unwrap()["rect"];
        let x = btn[0].as_f64().unwrap() + 24.;
        let y = btn[1].as_f64().unwrap() + 16.;
        let result = run(
            "ui_render",
            json!({"width":2560,"height":1440,"image":false,"design":{"gestures":[{"x":x,"y":y}]}}),
        );
        assert!(result.get("_png").is_none());
        assert_eq!(result["layout"]["state"]["pinned"], true);
        let reset = run(
            "ui_render",
            json!({"width":2560,"height":1440,"image":false,"design":{"gestures":[{"target":"pin"},{"target":"release"}]}}),
        );
        assert_eq!(reset["layout"]["state"]["pinned"], false);
        assert!(result["layout"]["items"]
            .as_array()
            .unwrap()
            .iter()
            .any(|i| i["id"] == "marker_flag"));
    }
}
