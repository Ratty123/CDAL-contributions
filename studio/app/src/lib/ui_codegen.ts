// Keep the generated adapters small. The native document owns its initial
// state, widget bindings, hotkeys and visibility, including chart arrays.
import {collectActionNames, collectBoundWidgetRefs, serializeUiDocument, type UiDocument} from "./ui_schema";

function quote(s: string): string {
  // Decimal byte escapes are understood by Lua 5.1. JSON's \u escapes aren't.
  return '"' + s.replace(/["\\\x00-\x1f\x7f]/g,c => c === '"' || c === "\\"
    ? "\\" + c : "\\" + String(c.charCodeAt(0)).padStart(3,"0")) + '"';
}

function comment(s:string):string {
  return s.replace(/[\r\n\u2028\u2029]/g, " ").trim();
}

function cppQuote(s: string): string {
  return '"' + s.replace(/["\\\x00-\x1f\x7f]/g,c => c === '"' || c === "\\"
    ? "\\" + c : "\\" + c.charCodeAt(0).toString(8).padStart(3,"0")) + '"';
}

export function generateUiJson(doc: UiDocument): string {
  return serializeUiDocument(doc);
}

export function generateLuaGlue(doc: UiDocument, relPath = "ui.json"): string {
  const actions = collectActionNames(doc);
  const links = collectBoundWidgetRefs(doc);
  const lines = [
    `-- ${comment(doc.title)} · BSX.CustomUI/1 · Lua API 4+`,
    "-- Keep this script beside ui.json. Surface hotkeys and widget bindings are automatic.",
    ...links.slice(0,12).map(ref => `--   ${comment(ref)}`),
    `local DOC_ID = ${quote(doc.id)}`,
    `local UI_FILE = ${quote(relPath)}`,
    "local mounted = false",
    "",
    "-- The overlay already applied each change. Keep the latest value by path",
    "-- for your handlers. Send only intentional updates with bsx.custom_ui.set_state.",
    "local changed = {}",
    "local function on_change(path, value, ev)",
    "  if path and value ~= nil then changed[path] = value end",
    "end",
    "",
    "local function on_action(action, ev)",
  ];
  if (actions.length) {
    for (const [i,action] of actions.entries()) {
      lines.push(`  ${i ? "elseif" : "if"} action == ${quote(action)} then`);
      lines.push(`    bsx.log(${quote(`[${doc.id}] ${action}`)})`);
    }
    lines.push("  end");
  } else {
    lines.push('  bsx.log("Custom UI action " .. tostring(action))');
  }
  lines.push(
    "end",
    "",
    "local function on_event(ev)",
    "  if not ev then return end",
    '  if ev.kind == "change" or ev.kind == "xy" then',
    '    local raw = type(ev.raw) == "table" and ev.raw or {}',
    "    if ev.x ~= nil then on_change(raw.bind_x, ev.x, ev) end",
    "    if ev.y ~= nil then on_change(raw.bind_y, ev.y, ev) end",
    "    if ev.value ~= nil then on_change(raw.bind or ev.node_id, ev.value, ev) end",
    "  end",
    '  if ev.action and ev.action ~= "" then on_action(ev.action, ev) end',
    "end",
    "",
    "local function mount_ui()",
    "  if mounted then return end",
    "  if not (bsx.custom_ui and bsx.custom_ui.available()) then",
    '    bsx.log("Enable BSX Overlay to display " .. UI_FILE)',
    "    return",
    "  end",
    "  local ok, err = bsx.custom_ui.mount_file(DOC_ID, UI_FILE)",
    '  if not ok then bsx.log("Could not mount " .. UI_FILE .. " (" .. tostring(err) .. ")") return end',
    "  mounted = true",
    "  bsx.custom_ui.on_event(DOC_ID, on_event)",
    "end",
    "",
    "-- Works on reload as well as startup, even without the optional world_ready event.",
    "if bsx.custom_ui and bsx.custom_ui.available() then",
    "  mount_ui()",
    "else",
    '  bsx.on("plugins_loaded", mount_ui)',
    "end",
    "",
    "-- BSX Lua removes this owner's UI on unload. Keep the parent script's callbacks.",
    "return true",
    "",
  );
  return lines.join("\n");
}

export function generateCppGlue(doc: UiDocument, relPath = "ui.json"): string {
  const actions = collectActionNames(doc);
  return `// ${comment(doc.title)} · BSX.CustomUI/1
// Call mount_custom_ui after the service is available. Unmount before unload.
#include <bsx/bsx.h>
#include <bsx/custom_ui.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {
constexpr const char* kOwner = ${cppQuote(doc.id)};
constexpr const char* kDocId = ${cppQuote(doc.id)};
const bsx_custom_ui_service_v1* g_custom_ui = nullptr;

void on_custom_ui_event(void*, const char*, const char* surface_id,
                        const char* node_id, const char* event_kind,
                        const char* payload_json) {
    // Listen on FRAME. Decode payload_json with your plugin's JSON reader.
    // A change has bind and value, or bind_x, bind_y, x and y.
${actions.map(action => `    // Action ${cppQuote(action)}\n`).join("")}    (void)surface_id;
    (void)node_id;
    (void)event_kind;
    (void)payload_json;
}

bool mount_custom_ui(const bsx_interface* api, const std::string& asset_root) {
    if (!api || api->api_version < 2 || !api->get_service) return false;
    const auto* ui = static_cast<const bsx_custom_ui_service_v1*>(
        api->get_service(BSX_CUSTOM_UI_SERVICE_V1));
    if (!ui || ui->struct_size < sizeof(*ui) || ui->api_version < BSX_CUSTOM_UI_API_VERSION ||
        !ui->mount_json || !ui->unmount) return false;

    std::ifstream in(std::filesystem::u8path(asset_root) / std::filesystem::u8path(${cppQuote(relPath)}),
                     std::ios::binary);
    if (!in) return false;
    std::ostringstream data;
    data << in.rdbuf();
    char err[256] = {};
    if (!ui->mount_json(ui->context, kOwner, kDocId, data.str().c_str(), asset_root.c_str(),
                        &on_custom_ui_event, nullptr, err, sizeof(err))) return false;
    g_custom_ui = ui;
    return true;
}

void unmount_custom_ui() {
    if (g_custom_ui) {
        g_custom_ui->unmount(g_custom_ui->context, kOwner, kDocId);
        g_custom_ui = nullptr;
    }
}
} // namespace
`;
}
