// Clean code generator for CDAL Studio's Visual UI Builder ("bsx.ui/1"):
// - Formatted ui.json
// - Companion BSX Lua starter script wired to bsx.custom_ui.mount_file("ui.json")
// - Companion C++ BSX plugin binding snippet wired to BSX.CustomUI/1

import {
  collectActionNames,
  extractBindDefaults,
  serializeUiDocument,
  type UiDocument,
  type UiNode,
} from "./ui_schema";

function luaQuote(s: string): string {
  return JSON.stringify(s);
}

function luaKey(k: string): string {
  return /^[a-zA-Z_][a-zA-Z0-9_]*$/.test(k) ? k : `[${luaQuote(k)}]`;
}

function luaLiteral(v: unknown): string {
  if (typeof v === "boolean") return v ? "true" : "false";
  if (typeof v === "number") return Number.isFinite(v) ? String(v) : "0";
  if (typeof v === "string") return luaQuote(v);
  if (v === null || v === undefined) return "nil";
  return luaQuote(String(v));
}

function cppQuote(s: string): string {
  return JSON.stringify(s);
}

function collectNodeBindMaps(doc: UiDocument): {
  scalarBinds: Record<string, string>;
  xyBinds: Record<string, { x?: string; y?: string }>;
} {
  const scalarBinds: Record<string, string> = {};
  const xyBinds: Record<string, { x?: string; y?: string }> = {};
  function walk(nodes: UiNode[] | undefined) {
    if (!nodes) return;
    for (const n of nodes) {
      if (n.kind === "xy_pad" && (n.bind_x || n.bind_y)) {
        xyBinds[n.id] = { x: n.bind_x, y: n.bind_y };
      } else if (n.bind) {
        scalarBinds[n.id] = n.bind;
      }
      if (n.children) walk(n.children);
    }
  }
  for (const s of doc.surfaces) walk(s.children);
  return { scalarBinds, xyBinds };
}

export function generateUiJson(doc: UiDocument): string {
  return serializeUiDocument(doc);
}

export function generateLuaGlue(doc: UiDocument, relPath = "ui.json"): string {
  const stateDefaults = extractBindDefaults(doc);
  const stateKeys = Object.keys(stateDefaults);
  const actions = collectActionNames(doc);
  const { scalarBinds, xyBinds } = collectNodeBindMaps(doc);
  const scalarEntries = Object.entries(scalarBinds);
  const xyEntries = Object.entries(xyBinds);
  const hotkeys = doc.surfaces
    .filter((s) => s.hotkey && s.hotkey.trim())
    .map((s) => ({ surfaceId: s.id, title: s.title, hotkey: s.hotkey!.trim() }));

  const lines: string[] = [];
  lines.push(`-- Auto-generated BSX Custom UI binding for "${doc.title}" (${doc.schema})`);
  lines.push("-- Requires BSX.Overlay with BSX.CustomUI/1 enabled.");
  lines.push("");
  lines.push(`local DOC_ID = ${luaQuote(doc.id)}`);
  lines.push(`local UI_FILE = ${luaQuote(relPath)}`);
  lines.push("");
  lines.push("local state = {");
  if (stateKeys.length === 0) {
    lines.push("  -- Add bound control keys here");
  } else {
    for (const k of stateKeys) {
      lines.push(`  ${luaKey(k)} = ${luaLiteral(stateDefaults[k])},`);
    }
  }
  lines.push("}");
  lines.push("");
  lines.push("local NODE_BINDS = {");
  for (const [nid, bindKey] of scalarEntries) {
    lines.push(`  ${luaKey(nid)} = ${luaQuote(bindKey)},`);
  }
  lines.push("}");
  lines.push("");
  if (xyEntries.length > 0) {
    lines.push("local XY_BINDS = {");
    for (const [nid, pair] of xyEntries) {
      const xPart = pair.x ? `x = ${luaQuote(pair.x)}` : "";
      const yPart = pair.y ? `y = ${luaQuote(pair.y)}` : "";
      const inner = [xPart, yPart].filter(Boolean).join(", ");
      lines.push(`  ${luaKey(nid)} = { ${inner} },`);
    }
    lines.push("}");
    lines.push("");
  }
  lines.push("local function push_state()");
  lines.push("  if bsx.custom_ui and bsx.custom_ui.available() then");
  lines.push("    bsx.custom_ui.set_state(DOC_ID, state)");
  lines.push("  end");
  lines.push("end");
  lines.push("");
  lines.push("local function handle_action(action, ev)");
  if (actions.length === 0) {
    lines.push('  bsx.log("Custom UI action: " .. tostring(action))');
  } else {
    actions.forEach((act, idx) => {
      const kw = idx === 0 ? "if" : "elseif";
      lines.push(`  ${kw} action == ${luaQuote(act)} then`);
      lines.push(`    bsx.log(${luaQuote(`[${doc.id}] action: ${act}`)})`);
      lines.push(`    -- TODO: implement ${act}`);
    });
    lines.push("  else");
    lines.push('    bsx.log("Unhandled custom UI action: " .. tostring(action))');
    lines.push("  end");
  }
  lines.push("end");
  lines.push("");
  lines.push("local function mount_ui()");
  lines.push("  if not (bsx.custom_ui and bsx.custom_ui.available()) then");
  lines.push('    bsx.log("BSX.CustomUI/1 is unavailable (enable BSX Overlay to display custom UI).")');
  lines.push("    return");
  lines.push("  end");
  lines.push("");
  lines.push("  local ok, err = bsx.custom_ui.mount_file(DOC_ID, UI_FILE)");
  lines.push("  if not ok then");
  lines.push('    bsx.log("Failed to mount " .. UI_FILE .. ": " .. tostring(err))');
  lines.push("    return");
  lines.push("  end");
  lines.push("");
  lines.push("  push_state()");
  lines.push("");
  lines.push("  bsx.custom_ui.on_event(DOC_ID, function(ev)");
  lines.push("    if not ev then return end");
  if (xyEntries.length > 0) {
    lines.push('    if (ev.kind == "xy" or ev.kind == "change") and ev.node_id and XY_BINDS[ev.node_id] then');
    lines.push("      local pair = XY_BINDS[ev.node_id]");
    lines.push("      if pair.x and ev.x ~= nil then state[pair.x] = ev.x end");
    lines.push("      if pair.y and ev.y ~= nil then state[pair.y] = ev.y end");
    lines.push("      push_state()");
    lines.push('    elseif ev.kind == "change" and ev.node_id then');
  } else {
    lines.push('    if ev.kind == "change" and ev.node_id then');
  }
  lines.push("      local key = NODE_BINDS[ev.node_id] or ev.node_id");
  lines.push("      state[key] = ev.value");
  lines.push("      push_state()");
  lines.push('    elseif ev.action and ev.action ~= "" then');
  lines.push("      handle_action(ev.action, ev)");
  lines.push("    end");
  lines.push("  end)");
  lines.push("end");
  lines.push("");

  if (hotkeys.length > 0) {
    lines.push("-- Surface hotkeys declared in ui.json are auto-bound by BSX.Overlay via BSX.Hotkeys/1.");
    lines.push("-- Do not re-register the same chords with bsx.hotkey(...) or they will double-toggle.");
    for (const hk of hotkeys) {
      lines.push(`--   ${hk.surfaceId} (${hk.title}): "${hk.hotkey.toLowerCase()}" (manual toggle: bsx.custom_ui.toggle(DOC_ID, ${luaQuote(hk.surfaceId)}))`);
    }
    lines.push("");
  }

  lines.push('bsx.on("world_ready", function()');
  lines.push("  mount_ui()");
  lines.push("end)");
  lines.push("");
  lines.push("function on_unload()");
  lines.push("  if bsx.custom_ui and bsx.custom_ui.available() then");
  lines.push("    bsx.custom_ui.unmount(DOC_ID)");
  lines.push("  end");
  lines.push("end");
  lines.push("");
  return lines.join("\n");
}

export function generateCppGlue(doc: UiDocument, relPath = "ui.json"): string {
  const stateDefaults = extractBindDefaults(doc);
  const actions = collectActionNames(doc);
  const initialStateJson = JSON.stringify(stateDefaults);
  const firstSurface = doc.surfaces[0]?.id ?? "main_drawer";

  const lines: string[] = [];
  lines.push(`// C++ BSX Plugin binding snippet for "${doc.title}" (${doc.schema})`);
  lines.push('#include <bsx/bsx.h>');
  lines.push('#include <bsx/custom_ui.h>');
  lines.push("#include <cstdio>");
  lines.push("#include <cstring>");
  lines.push("#include <fstream>");
  lines.push("#include <sstream>");
  lines.push("#include <string>");
  lines.push("");
  lines.push("namespace {");
  lines.push(`constexpr const char* kOwner = ${cppQuote(doc.id)};`);
  lines.push(`constexpr const char* kDocId = ${cppQuote(doc.id)};`);
  lines.push("const bsx_custom_ui_service_v1* g_custom_ui = nullptr;");
  lines.push("");
  lines.push("void on_custom_ui_event(");
  lines.push("    void* /*user*/,");
  lines.push("    const char* /*doc_id*/,");
  lines.push("    const char* surface_id,");
  lines.push("    const char* node_id,");
  lines.push("    const char* event_kind,");
  lines.push("    const char* payload_json) {");
  lines.push("  if (!event_kind || !payload_json) return;");
  if (actions.length > 0) {
    lines.push('  if (std::strcmp(event_kind, "action") == 0 ||');
    lines.push('      std::strcmp(event_kind, "click") == 0 ||');
    lines.push('      std::strcmp(event_kind, "select") == 0) {');
    actions.forEach((act, idx) => {
      const kw = idx === 0 ? "if" : "else if";
      lines.push(`    ${kw} (std::strstr(payload_json, ${cppQuote(act)}) != nullptr) {`);
      lines.push(`      // TODO: handle ${act} from surface_id / node_id`);
      lines.push("    }");
    });
    lines.push("  }");
  }
  lines.push("  (void)surface_id;");
  lines.push("  (void)node_id;");
  lines.push("}");
  lines.push("");
  lines.push("bool mount_custom_ui(const bsx_interface* api, const std::string& asset_root) {");
  lines.push("  g_custom_ui = static_cast<const bsx_custom_ui_service_v1*>(");
  lines.push("      api->get_service(BSX_CUSTOM_UI_SERVICE_V1));");
  lines.push("  if (!g_custom_ui || g_custom_ui->api_version < BSX_CUSTOM_UI_API_VERSION || !g_custom_ui->mount_json) {");
  lines.push("    return false;");
  lines.push("  }");
  lines.push("");
  lines.push(`  std::ifstream in(asset_root + "/${relPath}", std::ios::binary);`);
  lines.push("  if (!in) return false;");
  lines.push("  std::ostringstream ss;");
  lines.push("  ss << in.rdbuf();");
  lines.push("  const std::string ui_json = ss.str();");
  lines.push("");
  lines.push("  char err[256] = {};");
  lines.push("  const int ok = g_custom_ui->mount_json(");
  lines.push("      g_custom_ui->context, kOwner, kDocId,");
  lines.push("      ui_json.c_str(), asset_root.c_str(),");
  lines.push("      &on_custom_ui_event, nullptr, err, sizeof(err));");
  lines.push("  if (ok == 0) return false;");
  lines.push("");
  lines.push(`  const char* initial_state = ${cppQuote(initialStateJson)};`);
  lines.push("  g_custom_ui->set_state_json(g_custom_ui->context, kOwner, kDocId, initial_state);");
  lines.push(`  g_custom_ui->set_surface_visible(g_custom_ui->context, kOwner, kDocId, ${cppQuote(firstSurface)}, 1);`);
  lines.push("  return true;");
  lines.push("}");
  lines.push("");
  lines.push("void unmount_custom_ui() {");
  lines.push("  if (g_custom_ui && g_custom_ui->unmount_owner) {");
  lines.push("    g_custom_ui->unmount_owner(g_custom_ui->context, kOwner);");
  lines.push("  }");
  lines.push("}");
  lines.push("}  // namespace");
  lines.push("");
  return lines.join("\n");
}
