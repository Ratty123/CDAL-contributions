// Built-in Theme Presets and Starter Surface Templates for CDAL Studio's Visual UI Builder.
// Schema contract: "bsx.ui/1".

import world from "../../../../bsx/overlay/layouts/world.json";
import wardrobe from "../../../../bsx/overlay/layouts/wardrobe.json";
import photo from "../../../../bsx/overlay/layouts/photo.json";
import lens from "../../../../bsx/overlay/layouts/lens.json";
import performancePanel from "../../../../bsx/overlay/layouts/performance.json";
import mixer from "../../../../bsx/overlay/layouts/mixer.json";
import focus from "../../../../bsx/overlay/layouts/focus.json";
import waypoint from "../../../../bsx/overlay/layouts/waypoint.json";
import cameraStudio from "../../../../bsx/overlay/layouts/camera_studio.json";
import type { UiPanelSnapshot } from "./api";
import {
  UI_SCHEMA_VERSION,
  cloneDoc,
  collectAllIds,
  sanitizeUiId,
  uniqueUiId,
  type UiNode,
  type UiDocument,
  type UiSurface,
} from "./ui_schema";

import { getThemePreset } from "./ui_palette";
export { UI_THEME_PRESETS, applyThemePreset, getThemePreset, type UiThemePreset } from "./ui_palette";

interface TemplateContext {
  owner:string;
  panels:UiPanelSnapshot[];
  state:Record<string,unknown>;
}

export interface UiSurfaceTemplate {
  id: string;
  name: string;
  kind: UiSurface["kind"];
  description: string;
  build: (existingIds:Set<string>, context:TemplateContext) => UiSurface;
}

const samples={focus,waypoint,mixer,performance:performancePanel};
export function createDesignSample(name: keyof typeof samples): UiDocument {
  return structuredClone(samples[name]) as unknown as UiDocument;
}

function samplePage(id:string, name:string, description:string, source:(owner:string,panels:UiPanelSnapshot[])=>UiDocument): UiSurfaceTemplate {
  return {id, name, kind:"card", description,
    build(used,context) {
      const doc=source(context.owner,context.panels);
      Object.assign(context.state,doc.state);
      const surface=doc.surfaces[0];
      // Inserted pages inherit the destination colors, but keep the
      // measurements they were designed with.
      const {padding,spacing,radius,border_width,font_size}=doc.theme;
      surface.style={padding,spacing,radius,border_width,font_size,...surface.style};
      function rename(n:UiSurface|UiNode) {
        n.id=uniqueUiId(n.id,used);
        n.children?.forEach(rename);
      }
      rename(surface);
      return surface;
    }
  };
}

export const UI_SURFACE_TEMPLATES: UiSurfaceTemplate[] = [
  samplePage("photo","Photo mode","Camera, composition guides and shortcuts",(owner,panels)=>createModDesign("photo",owner,panels)),
  samplePage("world","Time & weather","Time of day, weather and world speed",(owner,panels)=>createModDesign("world",owner,panels)),
  samplePage("wardrobe","Wardrobe","Saved outfits and automatic switching",(owner,panels)=>createModDesign("wardrobe",owner,panels)),
  samplePage("lens","Lens","Aperture dial, focus rail and lens presets",(owner,panels)=>createModDesign("lens",owner,panels)),
  samplePage("waypoint","Waypoint","Pin actions, marker distance and visibility",()=>createDesignSample("waypoint")),
  samplePage("focus","Focus","Subject tracking, smoothing and focal distance",()=>createDesignSample("focus")),
  samplePage("mixer","Mixer","Master and channel faders, mute and local presets",()=>createDesignSample("mixer")),
  {
    id: "mod_drawer",
    name: "Mod Menu",
    kind: "drawer",
    description: "Clean sharp-styled Mod Menu drawer with settings section, hotkey binding, and footer actions",
    build: (used) => ({
      id: uniqueUiId("mod_menu", used),
      kind: "drawer",
      title: "Mod Menu",
      anchor: "center_right",
      x: -20,
      y: 0,
      w: 360,
      h: 440,
      draggable: true,
      resizable: true,
      interactive: true,
      closable: true,
      show_title_bar: true,
      hotkey: "f8",
      animation: { enter: "slide_right", duration_ms: 160 },
      children: [
        {
          id: uniqueUiId("sec_general", used),
          kind: "section",
          title: "General",
          collapsible: true,
          default_open: true,
          children: [
            {
              id: uniqueUiId("tgl_mod_active", used),
              kind: "toggle",
              label: "Enable Mod",
              bind: "mod_enabled",
              default_value: true,
            },
            {
              id: uniqueUiId("hk_toggle", used),
              kind: "hotkey",
              label: "Menu Hotkey",
              bind: "toggle_hotkey",
              default_value: "f8",
            },
          ],
        },
        {
          id: uniqueUiId("div_footer", used),
          kind: "divider",
        },
        {
          id: uniqueUiId("row_footer", used),
          kind: "row",
          spacing: 8,
          children: [
            {
              id: uniqueUiId("btn_save", used),
              kind: "button",
              label: "Save Settings",
              variant: "primary",
              action: "save_settings",
              flex: 1,
            },
            {
              id: uniqueUiId("btn_reset", used),
              kind: "button",
              label: "Reset",
              variant: "ghost",
              action: "reset_settings",
            },
          ],
        },
      ],
    }),
  },
  samplePage("camera_studio","Camera Studio","Responsive rows for camera and time controls",(owner,panels)=>createModDesign("camera",owner,panels)),
  {
    id: "photo_studio",
    name: "Tabbed Tool Window",
    kind: "window",
    description: "Multi-tab tool window with sliders, segmented mode selector, and 2D XY pad",
    build: (used) => ({
      id: uniqueUiId("tool_window", used),
      kind: "window",
      title: "Tool Panel",
      anchor: "top_left",
      x: 24,
      y: 24,
      w: 380,
      h: 480,
      draggable: true,
      resizable: true,
      interactive: true,
      closable: true,
      show_title_bar: true,
      hotkey: "f9",
      animation: { enter: "fade", duration_ms: 160 },
      children: [
        {
          id: uniqueUiId("tabs_main", used),
          kind: "tabs",
          bind: "active_tab",
          children: [
            {
              id: uniqueUiId("tab_camera", used),
              kind: "tab",
              title: "Camera",
              children: [
                {
                  id: uniqueUiId("tgl_freecam", used),
                  kind: "toggle",
                  label: "Free Camera",
                  bind: "freecam_on",
                  default_value: false,
                },
                {
                  id: uniqueUiId("sld_fov", used),
                  kind: "slider",
                  label: "Field of View",
                  bind: "cam_fov",
                  min: 30,
                  max: 120,
                  step: 1,
                  format: "%.0f deg",
                  default_value: 68,
                },
                {
                  id: uniqueUiId("xy_offset", used),
                  kind: "xy_pad",
                  label: "Offset (X / Y)",
                  bind_x: "offset_x",
                  bind_y: "offset_y",
                  min_x: -2,
                  max_x: 2,
                  min_y: -1.5,
                  max_y: 1.5,
                  default_x: 0,
                  default_y: 0,
                  h: 128,
                },
              ],
            },
            {
              id: uniqueUiId("tab_env", used),
              kind: "tab",
              title: "Environment",
              children: [
                {
                  id: uniqueUiId("seg_weather", used),
                  kind: "segmented",
                  label: "Weather",
                  bind: "weather_preset",
                  options: ["Clear", "Fog", "Storm", "Snow"],
                  default_value: "Clear",
                },
                {
                  id: uniqueUiId("sld_hour", used),
                  kind: "slider",
                  label: "Time of Day",
                  bind: "time_hour",
                  min: 0,
                  max: 24,
                  step: 0.25,
                  format: "%.2fh",
                  default_value: 12,
                },
              ],
            },
          ],
        },
        {
          id: uniqueUiId("row_act", used),
          kind: "row",
          spacing: 8,
          children: [
            {
              id: uniqueUiId("btn_apply", used),
              kind: "button",
              label: "Apply",
              variant: "primary",
              action: "apply",
              flex: 1,
            },
            {
              id: uniqueUiId("btn_reset_rig", used),
              kind: "button",
              label: "Reset",
              variant: "secondary",
              action: "reset",
            },
          ],
        },
      ],
    }),
  },
  {
    id: "radial_wheel",
    name: "Radial Action Wheel (Opt-in)",
    kind: "radial",
    description: "Optional centered 6-sector pie/ring wheel for quick actions",
    build: (used) => ({
      id: uniqueUiId("radial_wheel", used),
      kind: "radial",
      title: "Quick Action Wheel",
      anchor: "center",
      x: 0,
      y: 0,
      w: 340,
      h: 340,
      draggable: false,
      resizable: false,
      interactive: true,
      closable: true,
      show_title_bar: false,
      hotkey: "tab",
      animation: { enter: "scale", duration_ms: 140 },
      style: {
        bg: "#00000000",
        border: "#00000000",
        border_width: 0,
        shadow_alpha: 0,
        padding: 8,
      },
      children: [
        {
          id: uniqueUiId("wheel_actions", used),
          kind: "radial_menu",
          inner_radius: 56,
          outer_radius: 146,
          gap_deg: 4,
          center_label: "Quick Wheel",
          items: [
            { id: "slot_1", label: "Action 1", sublabel: "Slot 1", color: "#F04B60FF", action: "action_1" },
            { id: "slot_2", label: "Action 2", sublabel: "Slot 2", color: "#D9A92BFF", action: "action_2" },
            { id: "slot_3", label: "Action 3", sublabel: "Slot 3", color: "#4C9BE8FF", action: "action_3" },
            { id: "slot_4", label: "Action 4", sublabel: "Slot 4", color: "#6CC08AFF", action: "action_4" },
            { id: "slot_5", label: "Action 5", sublabel: "Slot 5", color: "#A0A7B2FF", action: "action_5" },
            { id: "slot_6", label: "Reset", sublabel: "Defaults", color: "#6B727DFF", action: "action_reset" },
          ],
        },
      ],
    }),
  },
  {
    id: "ring_hud",
    name: "HUD Gauge Overlay (Opt-in)",
    kind: "hud",
    description: "Optional bottom-right HUD surface with circular arc gauges and a ticked bar",
    build: (used) => ({
      id: uniqueUiId("hud_overlay", used),
      kind: "hud",
      title: "HUD Overlay",
      anchor: "bottom_right",
      x: -24,
      y: -24,
      w: 264,
      h: 168,
      draggable: true,
      resizable: false,
      interactive: false,
      closable: false,
      show_title_bar: false,
      animation: { enter: "fade", duration_ms: 150 },
      style: {
        bg: "$bg",
        radius: 2,
        padding: 10,
        shadow_alpha: 0,
        shadow_size: 0,
      },
      children: [
        {
          id: uniqueUiId("row_hud_top", used),
          kind: "row",
          spacing: 12,
          children: [
            {
              id: uniqueUiId("ring_a", used),
              kind: "ring",
              label: "Gauge A",
              start_angle: 135,
              end_angle: 405,
              thickness: 8,
              radius: 40,
              track_color: "$track",
              fill_color: "$accent",
              fill_gradient_end: "$accent_secondary",
              glow: false,
              show_value: true,
              bind: "gauge_a",
              value: 0.84,
              min: 0,
              max: 1,
              format: "%.0f%%",
            },
            {
              id: uniqueUiId("ring_b", used),
              kind: "ring",
              label: "Gauge B",
              start_angle: 135,
              end_angle: 405,
              thickness: 8,
              radius: 40,
              track_color: "$track",
              fill_color: "$text",
              fill_gradient_end: "$text_muted",
              glow: false,
              show_value: true,
              bind: "gauge_b",
              value: 0.67,
              min: 0,
              max: 1,
              format: "%.0f%%",
            },
          ],
        },
        {
          id: uniqueUiId("bar_meter", used),
          kind: "bar",
          label: "Meter",
          ticks: 5,
          bind: "meter_ratio",
          value: 0.72,
          min: 0,
          max: 1,
          fill_color: "$accent",
          fill_gradient_end: "$accent_secondary",
          show_value: true,
        },
      ],
    }),
  },
  {
    id: "grid_console",
    name: "2-Column Mod Control Grid",
    kind: "window",
    description: "Sharp 2-column control grid with checkboxes, sliders, and a searchable item list",
    build: (used) => ({
      id: uniqueUiId("mod_grid", used),
      kind: "window",
      title: "Mod Control Grid",
      anchor: "center",
      x: 0,
      y: 0,
      w: 540,
      h: 440,
      draggable: true,
      resizable: true,
      interactive: true,
      closable: true,
      show_title_bar: true,
      hotkey: "f8",
      animation: { enter: "fade", duration_ms: 140 },
      children: [
        {
          id: uniqueUiId("grid_main", used),
          kind: "grid",
          columns: 2,
          spacing: 10,
          children: [
            {
              id: uniqueUiId("card_controls", used),
              kind: "card",
              title: "Controls",
              children: [
                {
                  id: uniqueUiId("chk_enable", used),
                  kind: "checkbox",
                  label: "Enable Feature",
                  bind: "feature_enabled",
                  default_value: true,
                },
                {
                  id: uniqueUiId("sld_strength", used),
                  kind: "slider",
                  label: "Strength",
                  bind: "strength",
                  min: 0,
                  max: 2,
                  step: 0.05,
                  format: "%.2f",
                  default_value: 1,
                },
              ],
            },
            {
              id: uniqueUiId("card_catalog", used),
              kind: "card",
              title: "Catalog",
              children: [
                {
                  id: uniqueUiId("lst_presets", used),
                  kind: "listbox",
                  label: "Presets",
                  bind: "selected_preset",
                  show_search: true,
                  h: 150,
                  options: [
                    "Camera|Default View",
                    "Camera|Close Portrait",
                    "World|Golden Hour",
                    "World|Storm Front",
                  ],
                  default_value: 0,
                },
              ],
            },
          ],
        },
      ],
    }),
  },
  samplePage("performance","Performance","Frame history and timings with sample data",()=>createDesignSample("performance")),
];

const localFields=["bind","bind_x","bind_y","data_bind","compare_bind","toggle_state"] as const;

function visitNodes(s:UiSurface|UiNode,fn:(n:UiNode)=>void) {
  for(const n of s.children??[]) {
    fn(n);
    visitNodes(n,fn);
  }
}

// Two pages can use a key like "focus" for quite different things. Rename
// just the colliding local keys in an inserted template, including references
// from buttons and conditions. Leave script actions and published keys intact.
function stateKeys(surfaces:UiSurface[],seed?:Record<string,unknown>) {
  const keys=new Set(Object.keys(seed??{}));
  const add=(name?:string)=>{if(name)keys.add(name.split(".")[0]);};
  for(const surface of surfaces) visitNodes(surface,n=>{
    localFields.forEach(k=>add(n[k]));
    add(n.step_state?.key);
    Object.keys(n.set_state??{}).forEach(add);
  });
  return keys;
}

export function insertTemplateSurface(doc:UiDocument,templateId:string,owner="",panels:UiPanelSnapshot[]=[]) {
  const tpl=UI_SURFACE_TEMPLATES.find(t=>t.id===templateId)??UI_SURFACE_TEMPLATES[0];
  const context:TemplateContext={owner,panels,state:{}};
  const surface=tpl.build(collectAllIds(doc),context);
  const existing=stateKeys(doc.surfaces,doc.state);
  const incoming=stateKeys([surface],context.state);
  const used=new Set([...existing,...incoming]);
  const names=new Map<string,string>();
  for(const key of incoming) if(existing.has(key)) names.set(key,uniqueUiId(key,used));
  const rename=(key:string)=>key.replace(/^[\w-]+/,root=>names.get(root)??root);
  if(names.size) visitNodes(surface,n=>{
    for(const k of localFields) if(n[k]) n[k]=rename(n[k]);
    if(n.step_state) n.step_state.key=rename(n.step_state.key);
    if(n.set_state) n.set_state=Object.fromEntries(Object.entries(n.set_state).map(([k,v])=>[rename(k),v]));
    for(const k of ["visible_when","disabled_when","selected_when"] as const) {
      const expr=n[k];
      if(!expr) continue;
      // Template conditions are either a single key or use state.<key>.
      n[k]=names.get(expr)??expr.replace(/\bstate\.([\w-]+)/g,(_,key:string)=>"state."+rename(key));
    }
  });
  for(const [key,value] of Object.entries(context.state)) (doc.state??={})[rename(key)]=value;
  doc.surfaces.push(surface);
  return surface;
}

export function createStarterUiDocument(
  modId = "custom_ui_mod",
  title = "Mod Menu",
  presetId = "cdal_dark",
): UiDocument {
  const preset = getThemePreset(presetId);
  const menu: UiSurface = {
    id:"panel", title:title.trim() || "Panel", kind:"card", anchor:"center",
    x:0, y:0, w:480, h:360, interactive:true, draggable:true, resizable:true, visible:true,
    show_title_bar:false, closable:false, animation:{enter:"none",duration_ms:0}, style:{top_rule:false}, children:[],
  };
  return {
    schema: UI_SCHEMA_VERSION,
    id: sanitizeUiId(modId, "custom_ui_mod"),
    title: title.trim() || "Mod Menu",
    theme: cloneDoc(preset.theme),
    fonts: [],
    surfaces: [menu],
  };
}

// Only compatible, published controls are linked. Standalone pages stay local.
const modDesigns={photo,camera:cameraStudio,lens,world,wardrobe};
export function createModDesign(key:keyof typeof modDesigns,owner:string,panels:UiPanelSnapshot[]):UiDocument {
  const doc=cloneDoc(modDesigns[key]) as unknown as UiDocument;
  doc.id=sanitizeUiId(owner,key);
  const widgets=panels.filter(p=>p.owner===owner).flatMap(p=>p.widgets);
  function connect(n:UiNode) {
    n.children?.forEach(connect);
    const ref=n.bind_widget??n.action_widget;
    if (!ref) return;
    const widget=widgets.find(w=>owner+"::"+w.key===ref);
    if (!widget) {
      delete n.bind_widget;
      delete n.action_widget;
    } else if (n.bind_widget) {
      n.default_value=n.kind==="toggle" ? widget.bool_value : n.kind==="dropdown" ? widget.int_value : widget.float_value;
    }
  }
  doc.surfaces[0].children.forEach(connect);
  return doc;
}

// Match the renderer's default player page only if one panel owns every key.
export function defaultPlayerPage(owner:string,panels:UiPanelSnapshot[]):UiDocument|undefined {
  const key=owner==="crimson_frame"?"camera":owner==="world_controller"?"world":
    owner==="wardrobe_presets"?"wardrobe":null;
  if (!key) return;
  const source=modDesigns[key] as unknown as UiDocument;
  function matched(n:UiNode,keys:Set<string>):boolean {
    const ref=n.bind_widget??n.action_widget;
    return (!ref || keys.has(ref)) && (n.children?.every(c=>matched(c,keys))??true);
  }
  if (panels.some(panel=>{
    if(panel.owner!==owner) return false;
    const keys=new Set(panel.widgets.map(w=>owner+"::"+w.key));
    return source.surfaces[0].children.every(n=>matched(n,keys));
  })) return createModDesign(key,owner,panels);
}

// Recognize the unedited two-surface starter across line endings and folder
// names. Every style and every child must still match. Fail closed if unsure.
export async function isOldStarter(raw: string): Promise<boolean> {
  try {
    const doc = JSON.parse(raw);
    if (doc.theme?.preset !== "obsidian_gold" || doc.surfaces?.length !== 2 ||
      doc.surfaces[0].id !== "mod_drawer" || doc.surfaces[1].id !== "ring_hud" ||
      doc.title !== doc.id || doc.surfaces[0].title !== doc.id) return false;
    doc.surfaces[0].title = doc.id = doc.title = "template";
    const bytes = new TextEncoder().encode(JSON.stringify(doc));
    const hash = new Uint8Array(await crypto.subtle.digest("SHA-256", bytes));
    return Array.from(hash, b => b.toString(16).padStart(2,"0")).join("") ===
      "2f704b0bb9f2eb2b538c38ee19e5d15be4059452e9816bf460e1db74340f6791";
  } catch {
    return false;
  }
}
