// Schema types, validation, normalization, tree helpers, expression evaluator, and history stack
// for CDAL Studio's Visual Custom UI Builder (schema "bsx.ui/1").
// Uses strictly erasable TypeScript syntax so Node.js and Vite run it identically.

import {filePalette, getThemePreset} from "./ui_palette";
import type { UiPanelSnapshot, UiWidgetSnapshot } from "./api";

export const UI_SCHEMA_VERSION = "bsx.ui/1" as const;

export type UiAnchor =
  | "top_left"
  | "top_center"
  | "top_right"
  | "center_left"
  | "center"
  | "center_right"
  | "bottom_left"
  | "bottom_center"
  | "bottom_right";

export type UiSurfaceKind = "window" | "drawer" | "hud" | "radial" | "card";

export type UiAnimationEnter = "fade" | "slide_right" | "slide_left" | "scale" | "none";

export type UiButtonVariant = "primary" | "secondary" | "ghost" | "danger";

export type UiBadgeVariant = "default" | "accent" | "ok" | "warn" | "danger";

export type UiImageFit = "contain" | "cover" | "stretch" | "tile";

export type UiShapeKind =
  | "rect"
  | "circle"
  | "arc"
  | "line"
  | "bezier"
  | "polyline"
  | "polygon"
  | "glow_ring"
  | "crosshair"
  | "frame";

export type UiNodeKind =
  // Layout
  | "column"
  | "row"
  | "grid"
  | "stack"
  | "card"
  | "tabs"
  | "tab"
  | "section"
  | "scroll"
  | "spacer"
  | "divider"
  // Controls
  | "label"
  | "heading"
  | "badge"
  | "button"
  | "toggle"
  | "checkbox"
  | "slider"
  | "segmented"
  | "dropdown"
  | "listbox"
  | "color"
  | "input"
  | "hotkey"
  | "xy_pad"
  // Visuals & Rings
  | "ring"
  | "bar"
  | "radial_menu"
  | "image"
  | "chart"
  | "icon"
  | "shape";

export interface UiNineSlice {
  image: string;
  l: number;
  t: number;
  r: number;
  b: number;
  tint?: string;
}

export interface UiTheme {
  preset?: string;
  bg: string;
  bg_gradient_end?: string;
  surface: string;
  accent: string;
  accent_secondary?: string;
  text: string;
  text_muted: string;
  border: string;
  border_width: number;
  radius: number;
  shadow_alpha: number;
  shadow_size: number;
  padding: number;
  spacing: number;
  font?: string;
  font_size: number;
  nine_slice?: UiNineSlice;
}

export interface UiFontDef {
  id: string;
  file: string;
  size: number;
}

export interface UiStyleOverride {
  edge?: "round" | "square" | "pill" | "cut";
  corners?: [number, number, number, number];
  border_edges?: string;
  stroke_style?: "solid" | "dashed" | "dotted";
  gradient_angle?: number;
  top_rule?: boolean;
  bg_gradient_dir?: string;
  hover_bg?: string;
  pressed_bg?: string;
  selected_bg?: string;
  selected_color?: string;
  text?: string;
  text_muted?: string;
  surface?: string;
  accent_secondary?: string;
  text_align?: string;
  text_overflow?: string;
  vertical_align?: string;
  bg?: string;
  bg_gradient_end?: string;
  color?: string;
  accent?: string;
  border?: string;
  border_width?: number;
  radius?: number;
  padding?: number;
  margin?: number;
  spacing?: number;
  gap?: number;
  columns?: number;
  width?: number;
  height?: number;
  min_width?: number;
  min_height?: number;
  pos_x?: number;
  pos_y?: number;
  shadow_alpha?: number;
  shadow_size?: number;
  font?: string;
  font_size?: number;
  opacity?: number;
  nine_slice?: UiNineSlice;
}

export interface UiAnimation {
  enter: UiAnimationEnter;
  duration_ms: number;
}

export interface UiRadialItem {
  id: string;
  label: string;
  sublabel?: string;
  color?: string;
  action: string;
  action_widget?: string;
}

export interface UiNode {
  id: string;
  kind: UiNodeKind;
  selected_when?: string;
  toggle_state?: string;
  step_state?: {key:string;by?:number;min?:number;max?:number;wrap?:boolean};
  set_state?: Record<string,number|string|boolean>;
  // Shared display / layout properties
  label?: string;
  text?: string;
  title?: string;
  w?: number;
  h?: number;
  flex?: number;
  min_column_width?: number;
  x?: number;
  y?: number;
  visible_when?: string;
  disabled_when?: string;
  tooltip?: string;
  draggable?: boolean;
  style?: UiStyleOverride;
  // Container properties
  children?: UiNode[];
  columns?: number;
  spacing?: number;
  padding?: number;
  collapsible?: boolean;
  default_open?: boolean;
  max_height?: number;
  size?: number;
  // Heading / badge / button
  level?: 1 | 2 | 3;
  variant?: UiButtonVariant | UiBadgeVariant;
  action?: string;
  action_widget?: string;
  // Data binding & controls
  bind?: string;
  bind_widget?: string;
  default_value?: string | number | boolean;
  min?: number;
  max?: number;
  step?: number;
  slider_vertical?: boolean;
  vertical?: boolean;
  dial?: boolean;
  thumb?: "auto" | "block" | "round" | "meter" | "diamond" | "hollow" | "line" | "fader";
  icon?: string;
  icon_size?: number;
  value_size?: number;
  plot?: "area" | "line" | "bars" | "dots" | "spokes" | "donut";
  samples?: number[];
  compare?: number[];
  colors?: string[];
  data_bind?: string;
  compare_bind?: string;
  smooth?: boolean;
  markers?: boolean;
  hatched?: boolean;
  area_opacity?: number;
  grid_lines?: number;
  thumb_size?: number;
  thumb_color?: string;
  thumb_src?: string;
  switch_style?: "auto" | "pill" | "rocker" | "outline" | "slim" | "power" | "led";
  switch_w?: number;
  switch_h?: number;
  blades?: number;
  track_style?: "solid" | "bipolar" | "ruler" | "wave" | "dots" | "segments";
  face?: "plain" | "iris";
  pointer?: "dot" | "none" | "line" | "needle";
  segments?: number;
  segment_gap?: number;
  round_caps?: boolean;
  response?: number;
  reverse?: boolean;
  offset_x?: number;
  offset_y?: number;
  hidden?: boolean;
  locked?: boolean;
  layer_name?: string;
  floating?: boolean;
  track_size?: number;
  show_search?: boolean;
  format?: string;
  options?: string[];
  placeholder?: string;
  // XY Pad
  bind_x?: string;
  bind_y?: string;
  bind_widget_x?: string;
  bind_widget_y?: string;
  min_x?: number;
  max_x?: number;
  min_y?: number;
  max_y?: number;
  default_x?: number;
  default_y?: number;
  // Ring & Bar gauges
  start_angle?: number;
  end_angle?: number;
  thickness?: number;
  radius?: number;
  track_color?: string;
  fill_color?: string;
  fill_gradient_end?: string;
  glow?: boolean;
  show_value?: boolean;
  hide_label?: boolean;
  value?: number;
  ticks?: number;
  // Radial Menu
  inner_radius?: number;
  outer_radius?: number;
  gap_deg?: number;
  center_label?: string;
  items?: UiRadialItem[];
  // Image
  src?: string;
  nine_slice?: UiNineSlice;
  tint?: string;
  fit?: UiImageFit;
  image_fit?: UiImageFit;
  // Shape
  shape_kind?: UiShapeKind;
  fill?: string;
  stroke?: string;
  stroke_width?: number;
  sides?: number;
  filled?: boolean;
  x2?: number;
  y2?: number;
  points?: ([number, number] | {x:number;y:number})[];
}

export interface UiSurface {
  id: string;
  kind: UiSurfaceKind;
  title: string;
  anchor: UiAnchor;
  x: number;
  y: number;
  w: number;
  h: number;
  w_pct?: number;
  h_pct?: number;
  x_pct?: number;
  y_pct?: number;
  draggable: boolean;
  resizable: boolean;
  interactive: boolean;
  closable: boolean;
  show_title_bar: boolean;
  hotkey?: string;
  visible?: boolean;
  visible_when?: string;
  animation: UiAnimation;
  style?: UiStyleOverride;
  children: UiNode[];
}

export interface UiDocument {
  schema: "bsx.ui/1";
  id: string;
  title: string;
  replace_default_ui?: boolean;
  state?: Record<string,unknown>;
  theme: UiTheme;
  fonts: UiFontDef[];
  surfaces: UiSurface[];
}

export type UiSelection =
  | { kind: "theme" }
  | { kind: "surface"; surfaceId: string }
  | { kind: "node"; surfaceId: string; nodeId: string };

export interface UiPaletteItem {
  kind: UiNodeKind;
  label: string;
  category: "Layout" | "Controls" | "Visuals & Rings";
  shortTag: string;
  description: string;
}

export const UI_ANCHORS: UiAnchor[] = [
  "top_left",
  "top_center",
  "top_right",
  "center_left",
  "center",
  "center_right",
  "bottom_left",
  "bottom_center",
  "bottom_right",
];

export const UI_SURFACE_KINDS: UiSurfaceKind[] = ["window", "drawer", "hud", "radial", "card"];

export const UI_ANIMATION_ENTERS: UiAnimationEnter[] = [
  "fade",
  "slide_right",
  "slide_left",
  "scale",
  "none",
];

export const UI_BUTTON_VARIANTS: UiButtonVariant[] = ["primary", "secondary", "ghost", "danger"];

export const UI_IMAGE_FITS: UiImageFit[] = ["contain", "cover", "stretch", "tile"];

export const UI_SHAPE_KINDS: UiShapeKind[] = [
  "rect",
  "circle",
  "arc",
  "line",
  "polygon",
  "bezier",
  "polyline",
  "glow_ring",
  "crosshair",
  "frame",
];

export const CONTAINER_NODE_KINDS = new Set<UiNodeKind>([
  "column",
  "row",
  "grid",
  "stack",
  "card",
  "tabs",
  "tab",
  "section",
  "scroll",
]);

export const ALL_NODE_KINDS = new Set<UiNodeKind>([
  "column",
  "row",
  "grid",
  "stack",
  "card",
  "tabs",
  "tab",
  "section",
  "scroll",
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
  "chart",
  "icon",
  "shape",
]);

export const UI_PALETTE_ITEMS: UiPaletteItem[] = [
  // Layout
  { kind: "column", label: "Column", category: "Layout", shortTag: "COL", description: "Vertical flex stack" },
  { kind: "row", label: "Row", category: "Layout", shortTag: "ROW", description: "Wrap controls by minimum width and share spare space by flex weight" },
  { kind: "grid", label: "Grid", category: "Layout", shortTag: "GRD", description: "Equal columns that stack when space is tight" },
  { kind: "stack", label: "Free Stack", category: "Layout", shortTag: "STK", description: "Layered x/y free canvas" },
  { kind: "card", label: "Card", category: "Layout", shortTag: "CRD", description: "Styled surface card or 9-slice frame" },
  { kind: "tabs", label: "Tabs", category: "Layout", shortTag: "TAB", description: "Tabbed page container" },
  { kind: "tab", label: "Tab Page", category: "Layout", shortTag: "PG", description: "Single tab inside Tabs" },
  { kind: "section", label: "Section", category: "Layout", shortTag: "SEC", description: "Titled group section" },
  { kind: "scroll", label: "Scroll Area", category: "Layout", shortTag: "SCR", description: "Scrollable container" },
  { kind: "spacer", label: "Spacer", category: "Layout", shortTag: "SPC", description: "Flexible or fixed gap" },
  { kind: "divider", label: "Divider", category: "Layout", shortTag: "DIV", description: "Horizontal or vertical separator with optional text, dashes or dots" },
  // Controls
  { kind: "heading", label: "Heading", category: "Controls", shortTag: "H1", description: "Section or panel heading" },
  { kind: "label", label: "Label", category: "Controls", shortTag: "TXT", description: "Text or live state readout" },
  { kind: "badge", label: "Badge", category: "Controls", shortTag: "BDG", description: "Compact status chip" },
  { kind: "button", label: "Button", category: "Controls", shortTag: "BTN", description: "Action or mod-widget trigger button" },
  { kind: "toggle", label: "Toggle Switch", category: "Controls", shortTag: "TGL", description: "Crisp boolean switch" },
  { kind: "checkbox", label: "Checkbox", category: "Controls", shortTag: "CHK", description: "Dear ImGui style boolean checkbox" },
  { kind: "slider", label: "Slider", category: "Controls", shortTag: "SLD", description: "Horizontal or vertical numeric slider" },
  { kind: "segmented", label: "Segmented", category: "Controls", shortTag: "SEG", description: "Multi-option segment selector" },
  { kind: "dropdown", label: "Dropdown", category: "Controls", shortTag: "DRP", description: "Select option dropdown" },
  { kind: "listbox", label: "Searchable List", category: "Controls", shortTag: "LST", description: "Filterable Category|Item list box" },
  { kind: "color", label: "Color Picker", category: "Controls", shortTag: "CLR", description: "RGBA color swatch picker" },
  { kind: "input", label: "Text Input", category: "Controls", shortTag: "INP", description: "Editable text input field" },
  { kind: "hotkey", label: "Hotkey", category: "Controls", shortTag: "KEY", description: "Key chord binding button" },
  { kind: "xy_pad", label: "2D XY Pad", category: "Controls", shortTag: "XY", description: "Interactive 2D vector pad" },
  // Visuals & Rings
  { kind: "ring", label: "Progress Ring", category: "Visuals & Rings", shortTag: "RNG", description: "Circular arc gauge" },
  { kind: "bar", label: "Progress Bar", category: "Visuals & Rings", shortTag: "BAR", description: "Meter bar with ticks" },
  { kind: "radial_menu", label: "Radial Wheel", category: "Visuals & Rings", shortTag: "RAD", description: "Interactive pie/ring action wheel" },
  { kind: "image", label: "Image / 9-Slice", category: "Visuals & Rings", shortTag: "IMG", description: "Real PNG/JPG/WebP texture or 9-slice frame" },
  { kind: "chart", label: "Chart", category: "Visuals & Rings", shortTag: "CHT", description: "Interactive lines, areas, columns, dots, spokes and donuts" },
  { kind: "icon", label: "Icon", category: "Visuals & Rings", shortTag: "ICO", description: "Scalable symbols for your controls" },
  { kind: "shape", label: "Vector Shape", category: "Visuals & Rings", shortTag: "SHP", description: "Rect, circle, arc, line, crosshair, frame, or polygon" },
];

export function isContainerKind(kind: UiNodeKind): boolean {
  return CONTAINER_NODE_KINDS.has(kind);
}

export function isContainerNode(node: UiNode): boolean {
  return CONTAINER_NODE_KINDS.has(node.kind);
}

export function sanitizeUiId(raw: string, fallback = "item"): string {
  const cleaned = raw
    .trim()
    .toLowerCase()
    .replace(/[^a-z0-9_]+/g, "_")
    .replace(/^_+/, "")
    .replace(/_+$/, "");
  if (!cleaned) return fallback;
  return /^[0-9]/.test(cleaned) ? `u_${cleaned}` : cleaned;
}

export function uniqueUiId(base: string, existing: Set<string>): string {
  const stem = sanitizeUiId(base, "item");
  if (!existing.has(stem)) {
    existing.add(stem);
    return stem;
  }
  let n = 2;
  while (existing.has(`${stem}_${n}`)) n++;
  const chosen = `${stem}_${n}`;
  existing.add(chosen);
  return chosen;
}

export function defaultUiTheme(): UiTheme {
  return {...getThemePreset("cdal_dark").theme};
}

export function defaultUiDocument(id = "custom_ui_mod", title = "Mod Menu"): UiDocument {
  return {
    schema: UI_SCHEMA_VERSION,
    id: sanitizeUiId(id, "custom_ui_mod"),
    title: title.trim() || "Mod Menu",
    theme: defaultUiTheme(),
    fonts: [],
    surfaces: [
      {
        id: "mod_menu",
        kind: "drawer",
        title: title.trim() || "Mod Menu",
        anchor: "center_right",
        x: -20,
        y: 0,
        w: 360,
        h: 420,
        draggable: true,
        resizable: true,
        interactive: true,
        closable: true,
        show_title_bar: true,
        hotkey: "f8",
        animation: { enter: "slide_right", duration_ms: 160 },
        children: [
          {
            id: "hdr_settings",
            kind: "heading",
            text: "Mod Menu",
            level: 2,
          },
          {
            id: "tgl_enabled",
            kind: "toggle",
            label: "Enable Mod",
            bind: "enabled",
            default_value: true,
          },
          {
            id: "div_actions",
            kind: "divider",
          },
          {
            id: "row_btns",
            kind: "row",
            spacing: 8,
            children: [
              {
                id: "btn_apply",
                kind: "button",
                label: "Apply",
                variant: "primary",
                action: "apply",
                flex: 1,
              },
              {
                id: "btn_reset",
                kind: "button",
                label: "Reset",
                variant: "secondary",
                action: "reset",
              },
            ],
          },
        ],
      },
    ],
  };
}

export function createDefaultNode(kind: UiNodeKind, existingIds?: Set<string>): UiNode {
  const used = existingIds ?? new Set<string>();
  const id = uniqueUiId(kind, used);
  switch (kind) {
    case "column":
      return { id, kind, spacing: 8, children: [] };
    case "row":
      return { id, kind, min_column_width: 160, spacing: 8, children: [] };
    case "grid":
      return { id, kind, columns: 2, min_column_width: 240, spacing: 8, children: [] };
    case "stack":
      return { id, kind, h: 160, children: [] };
    case "card":
      return { id, kind, title: "Card Group", children: [] };
    case "tabs":
      return {
        id,
        kind,
        bind: `${id}_tab`,
        children: [
          { id: uniqueUiId("tab_general", used), kind: "tab", title: "General", children: [] },
          { id: uniqueUiId("tab_visuals", used), kind: "tab", title: "Visuals", children: [] },
        ],
      };
    case "tab":
      return { id, kind, title: "New Tab", children: [] };
    case "section":
      return { id, kind, title: "Section", collapsible: true, default_open: true, children: [] };
    case "scroll":
      return { id, kind, max_height: 200, children: [] };
    case "spacer":
      return { id, kind, size: 12 };
    case "divider":
      return { id, kind, thickness: 1 };
    case "heading":
      return { id, kind, text: "Section Title", level: 2 };
    case "label":
      return { id, kind, text: "Status label" };
    case "badge":
      return { id, kind, text: "ACTIVE", variant: "accent" };
    case "button":
      return { id, kind, label: "Button", variant: "primary", action: `on_${id}` };
    case "toggle":
      return { id, kind, label: "Enable Feature", bind: id, default_value: true };
    case "checkbox":
      return { id, kind, label: "Enable Option", bind: id, default_value: true };
    case "slider":
      return {
        id,
        kind,
        label: "Scale",
        bind: id,
        min: 0,
        max: 2,
        step: 0.05,
        format: "%.2f",
        default_value: 1.0,
      };
    case "segmented":
      return {
        id,
        kind,
        label: "Mode",
        bind: id,
        options: ["Low", "Medium", "High"],
        default_value: "Medium",
      };
    case "dropdown":
      return {
        id,
        kind,
        label: "Preset",
        bind: id,
        options: ["Default", "Performance", "Cinematic"],
        default_value: "Default",
      };
    case "listbox":
      return {
        id,
        kind,
        label: "Items",
        bind: id,
        options: ["General|Item 1", "General|Item 2", "Extra|Item 3"],
        show_search: true,
        h: 160,
        default_value: 0,
      };
    case "color":
      return { id, kind, label: "Accent Tint", bind: id, default_value: "#F04B60FF" };
    case "input":
      return { id, kind, label: "Profile Name", bind: id, placeholder: "Enter text...", default_value: "" };
    case "hotkey":
      return { id, kind, label: "Activation Key", bind: id, default_value: "f8" };
    case "xy_pad":
      return {
        id,
        kind,
        label: "Offset XY",
        bind_x: `${id}_x`,
        bind_y: `${id}_y`,
        min_x: -1,
        max_x: 1,
        min_y: -1,
        max_y: 1,
        default_x: 0,
        default_y: 0,
        h: 132,
      };
    case "ring":
      return {
        id,
        kind,
        label: "Gauge",
        start_angle: 135,
        end_angle: 405,
        thickness: 8,
        radius: 44,
        track_color: "$track",
        fill_color: "$accent",
        fill_gradient_end: "$accent_secondary",
        glow: false,
        show_value: true,
        bind: `${id}_pct`,
        value: 0.78,
        min: 0,
        max: 1,
      };
    case "bar":
      return {
        id,
        kind,
        label: "Charge",
        ticks: 5,
        bind: `${id}_pct`,
        value: 0.65,
        min: 0,
        max: 1,
        show_value: true,
      };
    case "radial_menu":
      return {
        id,
        kind,
        inner_radius: 56,
        outer_radius: 138,
        gap_deg: 4,
        center_label: "Quick Actions",
        items: [
          { id: "slot_1", label: "Photo", sublabel: "Free Cam", color: "#E23B50FF", action: "toggle_freecam" },
          { id: "slot_2", label: "Time", sublabel: "Pause World", color: "#F59E0BFF", action: "toggle_pause" },
          { id: "slot_3", label: "Weather", sublabel: "Cycle Sky", color: "#38BDF8FF", action: "cycle_weather" },
          { id: "slot_4", label: "Heal", sublabel: "Full Restore", color: "#34D399FF", action: "full_heal" },
          { id: "slot_5", label: "Stealth", sublabel: "Shadow Cloak", color: "#A78BFAFF", action: "toggle_stealth" },
          { id: "slot_6", label: "Reset", sublabel: "Defaults", color: "#94A3B8FF", action: "reset_all" },
        ],
      };
    case "image":
      return {
        id,
        kind,
        src: "assets/banner.png",
        fit: "contain",
        image_fit: "contain",
        h: 96,
      };
    case "chart":
      return {
        id, kind, plot: "area", w: 240, h: 128, bind: id, samples: [18, 30, 25, 55, 60, 39, 49, 88, 78],
        value: 4, show_value: true, markers: true, thickness: 2, format: "%.0f", fill_color: "$accent",
      };
    case "icon":
      return {id,kind,icon:"activity",w:28,h:28};
    case "shape":
      return {
        id,
        kind,
        shape_kind: "rect",
        fill: "$surface",
        stroke: "$accent",
        stroke_width: 1,
        radius: 2,
        w: 84,
        h: 84,
      };
  }
}

export function cloneDoc<T>(val: T): T {
  return JSON.parse(JSON.stringify(val)) as T;
}

export function collectAllIds(doc: UiDocument): Set<string> {
  const ids = new Set<string>();
  function walkNodes(nodes: UiNode[] | undefined) {
    if (!nodes) return;
    for (const n of nodes) {
      if (n.id) ids.add(n.id);
      if (n.children) walkNodes(n.children);
    }
  }
  for (const s of doc.surfaces) {
    if (s.id) ids.add(s.id);
    walkNodes(s.children);
  }
  return ids;
}

export function cloneNodeWithFreshIds(node: UiNode, existingIds: Set<string>): UiNode {
  const copy = cloneDoc(node);
  function reid(n: UiNode) {
    n.id = uniqueUiId(n.id || n.kind, existingIds);
    if (n.children) {
      for (const child of n.children) reid(child);
    }
  }
  reid(copy);
  return copy;
}

export function findSurface(doc: UiDocument, surfaceId: string): UiSurface | null {
  return doc.surfaces.find((s) => s.id === surfaceId) ?? null;
}

export interface NodeLocation {
  surface: UiSurface;
  node: UiNode;
  parent: UiNode | null;
  list: UiNode[];
  index: number;
}

export function findNodeInSurface(surface: UiSurface, nodeId: string): NodeLocation | null {
  function walk(list: UiNode[], parent: UiNode | null): NodeLocation | null {
    for (let i = 0; i < list.length; i++) {
      const n = list[i];
      if (n.id === nodeId) {
        return { surface, node: n, parent, list, index: i };
      }
      if (n.children && n.children.length > 0) {
        const hit = walk(n.children, n);
        if (hit) return hit;
      }
    }
    return null;
  }
  return walk(surface.children, null);
}

export function findNodeById(doc: UiDocument, nodeId: string): NodeLocation | null {
  for (const s of doc.surfaces) {
    const hit = findNodeInSurface(s, nodeId);
    if (hit) return hit;
  }
  return null;
}

export function isDescendantOf(candidate: UiNode, ancestorId: string): boolean {
  if (candidate.id === ancestorId) return true;
  if (!candidate.children) return false;
  for (const child of candidate.children) {
    if (isDescendantOf(child, ancestorId)) return true;
  }
  return false;
}

export function insertNode(
  doc: UiDocument,
  surfaceId: string,
  parentNodeId: string | null,
  node: UiNode,
  index?: number,
): UiDocument {
  const next = cloneDoc(doc);
  const surface = findSurface(next, surfaceId);
  if (!surface) return next;
  let targetList = surface.children;
  if (parentNodeId) {
    const loc = findNodeInSurface(surface, parentNodeId);
    if (loc) {
      if (isContainerNode(loc.node)) {
        if (!Array.isArray(loc.node.children)) loc.node.children = [];
        targetList = loc.node.children;
      } else {
        targetList = loc.list;
        index = index ?? loc.index + 1;
      }
    }
  }
  if (index != null && index >= 0 && index <= targetList.length) {
    targetList.splice(index, 0, cloneDoc(node));
  } else {
    targetList.push(cloneDoc(node));
  }
  return next;
}

export function updateSurface(
  doc: UiDocument,
  surfaceId: string,
  updater: (surface: UiSurface) => void,
): UiDocument {
  const next = cloneDoc(doc);
  const surface = findSurface(next, surfaceId);
  if (surface) updater(surface);
  return next;
}

export function updateNode(
  doc: UiDocument,
  surfaceId: string,
  nodeId: string,
  updater: (node: UiNode) => void,
): UiDocument {
  const next = cloneDoc(doc);
  const surface = findSurface(next, surfaceId);
  if (!surface) return next;
  const loc = findNodeInSurface(surface, nodeId);
  if (loc) updater(loc.node);
  return next;
}

export function deleteNode(doc: UiDocument, surfaceId: string, nodeId: string): UiDocument {
  const next = cloneDoc(doc);
  const surface = findSurface(next, surfaceId);
  if (!surface) return next;
  const loc = findNodeInSurface(surface, nodeId);
  if (loc) loc.list.splice(loc.index, 1);
  return next;
}

export function duplicateNode(
  doc: UiDocument,
  surfaceId: string,
  nodeId: string,
): { doc: UiDocument; newId: string | null } {
  const next = cloneDoc(doc);
  const surface = findSurface(next, surfaceId);
  if (!surface) return { doc: next, newId: null };
  const loc = findNodeInSurface(surface, nodeId);
  if (!loc) return { doc: next, newId: null };
  const used = collectAllIds(next);
  const copy = cloneNodeWithFreshIds(loc.node, used);
  if (typeof copy.x === "number") copy.x += 16;
  if (typeof copy.y === "number") copy.y += 16;
  loc.list.splice(loc.index + 1, 0, copy);
  return { doc: next, newId: copy.id };
}

export function moveNodeStep(
  doc: UiDocument,
  surfaceId: string,
  nodeId: string,
  direction: -1 | 1,
): UiDocument {
  const next = cloneDoc(doc);
  const surface = findSurface(next, surfaceId);
  if (!surface) return next;
  const loc = findNodeInSurface(surface, nodeId);
  if (!loc) return next;
  const target = loc.index + direction;
  if (target < 0 || target >= loc.list.length) return next;
  const [item] = loc.list.splice(loc.index, 1);
  loc.list.splice(target, 0, item);
  return next;
}

export function reparentNode(
  doc: UiDocument,
  surfaceId: string,
  nodeId: string,
  targetParentId: string | null,
  targetIndex?: number,
): UiDocument {
  const next = cloneDoc(doc);
  const surface = findSurface(next, surfaceId);
  if (!surface) return next;
  const loc = findNodeInSurface(surface, nodeId);
  if (!loc) return next;
  if (targetParentId === nodeId) return next;
  if (targetParentId && isDescendantOf(loc.node, targetParentId)) return next;

  const [extracted] = loc.list.splice(loc.index, 1);
  let targetList = surface.children;
  if (targetParentId) {
    const dest = findNodeInSurface(surface, targetParentId);
    if (dest && isContainerNode(dest.node)) {
      if (!Array.isArray(dest.node.children)) dest.node.children = [];
      targetList = dest.node.children;
    }
  }
  if (targetIndex != null && targetIndex >= 0 && targetIndex <= targetList.length) {
    targetList.splice(targetIndex, 0, extracted);
  } else {
    targetList.push(extracted);
  }
  return next;
}

// ---------- Validation & Normalization ----------

function strOr(val: unknown, fallback: string): string {
  return typeof val === "string" ? val : fallback;
}

function optStr(val: unknown): string | undefined {
  return typeof val === "string" && val.length > 0 ? val : undefined;
}

function numOr(val: unknown, fallback: number): number {
  const n = Number(val);
  return val !== null && val !== undefined && val !== "" && Number.isFinite(n) ? n : fallback;
}

function optNum(val: unknown): number | undefined {
  if (val === null || val === undefined || val === "") return undefined;
  const n = Number(val);
  return Number.isFinite(n) ? n : undefined;
}

function normalizeNineSlice(raw: unknown): UiNineSlice | undefined {
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) return undefined;
  const o = raw as Record<string, unknown>;
  const image = strOr(o.image, "").trim();
  if (!image) return undefined;
  const ns: UiNineSlice = {
    image,
    l: Math.max(0, numOr(o.l, 8)),
    t: Math.max(0, numOr(o.t, 8)),
    r: Math.max(0, numOr(o.r, 8)),
    b: Math.max(0, numOr(o.b, 8)),
  };
  const tint = optStr(o.tint);
  if (tint) ns.tint = tint;
  return ns;
}

function normalizeStyle(raw: unknown): UiStyleOverride | undefined {
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) return undefined;
  const o = raw as Record<string, unknown>;
  const out: UiStyleOverride = {};
  let any = false;
  if (Array.isArray(o.corners) && o.corners.length === 4 && o.corners.every(Number.isFinite)) {
    out.corners = o.corners.map(v => Math.max(0, Math.min(4096, v))) as UiStyleOverride["corners"];
    any = true;
  }
  if (["round","square","pill","cut"].includes(String(o.edge))) { out.edge = o.edge as UiStyleOverride["edge"]; any = true; }
  if (["dashed","dotted","solid"].includes(String(o.stroke_style))) { out.stroke_style = o.stroke_style as UiStyleOverride["stroke_style"]; any = true; }
  if (typeof o.border_edges === "string" && /^[trbl]{0,4}$/.test(o.border_edges)) { out.border_edges = o.border_edges; any = true; }
  if (typeof o.top_rule === "boolean") { out.top_rule = o.top_rule; any = true; }
  const strKeys = ["bg", "bg_gradient_end", "color", "accent", "border", "font", "text", "text_muted",
    "bg_gradient_dir","hover_bg","pressed_bg","selected_bg","selected_color","text_align","text_overflow","vertical_align","surface","accent_secondary"] as const;
  for (const k of strKeys) {
    const v = optStr(o[k]);
    if (v !== undefined) {
      out[k] = v;
      any = true;
    }
  }
  const numKeys = [
    "gradient_angle",
    "border_width",
    "radius",
    "padding",
    "margin",
    "spacing",
    "gap",
    "columns",
    "width",
    "height",
    "min_width",
    "min_height",
    "pos_x",
    "pos_y",
    "shadow_alpha",
    "shadow_size",
    "font_size",
    "opacity",
  ] as const;
  for (const k of numKeys) {
    const v = optNum(o[k]);
    if (v !== undefined) {
      out[k] = v;
      any = true;
    }
  }
  const ns = normalizeNineSlice(o.nine_slice);
  if (ns) {
    out.nine_slice = ns;
    any = true;
  }
  return any ? out : undefined;
}

function normalizeTheme(raw: unknown): UiTheme {
  const o = (raw && typeof raw==="object" && !Array.isArray(raw) ? raw : {}) as Record<string, unknown>;
  const base:UiTheme = filePalette(o.preset).theme;
  const theme: UiTheme = {
    preset: base.preset,
    bg: strOr(o.bg, base.bg),
    bg_gradient_end: optStr(o.bg_gradient_end) ?? (o.bg ? undefined : base.bg_gradient_end),
    surface: strOr(o.surface, base.surface),
    accent: strOr(o.accent, base.accent),
    accent_secondary: optStr(o.accent_secondary) ?? base.accent_secondary,
    text: strOr(o.text, base.text),
    text_muted: strOr(o.text_muted, base.text_muted),
    border: strOr(o.border, base.border),
    border_width: Math.max(0, numOr(o.border_width, base.border_width)),
    radius: Math.max(0, numOr(o.radius, base.radius)),
    shadow_alpha: Math.max(0, Math.min(1, numOr(o.shadow_alpha, base.shadow_alpha))),
    shadow_size: Math.max(0, numOr(o.shadow_size, base.shadow_size)),
    padding: Math.max(0, numOr(o.padding, base.padding)),
    spacing: Math.max(0, numOr(o.spacing, base.spacing)),
    font: strOr(o.font, ""),
    font_size: Math.max(8, Math.min(48, numOr(o.font_size, base.font_size))),
  };
  const ns = normalizeNineSlice(o.nine_slice);
  if (ns) theme.nine_slice = ns;
  return theme;
}

function normalizeNode(raw: unknown, usedIds: Set<string>, warnings: string[]): UiNode | null {
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) return null;
  const o = raw as Record<string, unknown>;
  const rawKind = strOr(o.kind, "");
  if (!ALL_NODE_KINDS.has(rawKind as UiNodeKind)) {
    warnings.push(`Skipped unknown node kind "${rawKind || "(empty)"}".`);
    return null;
  }
  const kind = rawKind as UiNodeKind;
  const id = uniqueUiId(strOr(o.id, kind), usedIds);
  const node: UiNode = { id, kind };

  if (typeof o.label === "string") node.label = o.label;
  if (typeof o.text === "string") node.text = o.text;
  if (typeof o.title === "string") node.title = o.title;

  const optNums = [
    "w",
    "h",
    "flex",
    "min_column_width",
    "x",
    "y",
    "columns",
    "spacing",
    "padding",
    "max_height",
    "size",
    "min",
    "max",
    "step",
    "min_x",
    "max_x",
    "min_y",
    "max_y",
    "default_x",
    "default_y",
    "start_angle",
    "end_angle",
    "thickness",
    "track_size",
    "thumb_size",
    "switch_w",
    "switch_h",
    "value_size",
    "icon_size",
    "area_opacity",
    "grid_lines",
    "blades",
    "response",
    "segments",
    "segment_gap",
    "offset_x",
    "offset_y",
    "radius",
    "value",
    "ticks",
    "inner_radius",
    "outer_radius",
    "gap_deg",
    "stroke_width",
    "sides",
    "x2",
    "y2",
  ] as const;
  for (const k of optNums) {
    const v = optNum(o[k]);
    if (v !== undefined) {
      (node as unknown as Record<string, unknown>)[k] = v;
    }
  }

  const optStrs = [
    "visible_when",
    "disabled_when",
    "selected_when",
    "toggle_state",
    "tooltip",
    "action",
    "action_widget",
    "bind",
    "bind_widget",
    "format",
    "placeholder",
    "bind_x",
    "bind_y",
    "bind_widget_x",
    "bind_widget_y",
    "track_color",
    "thumb_color",
    "icon",
    "data_bind",
    "compare_bind",
    "thumb_src",
    "layer_name",
    "fill_color",
    "fill_gradient_end",
    "center_label",
    "src",
    "tint",
    "fill",
    "stroke",
  ] as const;
  for (const k of optStrs) {
    const v = optStr(o[k]);
    if (v !== undefined) {
      (node as unknown as Record<string, unknown>)[k] = v;
    }
  }
  if (!node.src) {
    const imgPath = optStr(o.image);
    if (imgPath) node.src = imgPath;
  }

  if (typeof o.draggable === "boolean") node.draggable = o.draggable;
  if (typeof o.collapsible === "boolean") node.collapsible = o.collapsible;
  if (typeof o.default_open === "boolean") node.default_open = o.default_open;
  if (typeof o.glow === "boolean") node.glow = o.glow;
  if (typeof o.hide_label === "boolean") node.hide_label=o.hide_label;
  if (typeof o.show_value === "boolean") node.show_value = o.show_value;
  if (kind === "chart") {
    if (["area","line","bars","dots","donut","spokes"].includes(String(o.plot))) node.plot = o.plot as UiNode["plot"];
    for (const key of ["samples", "compare"] as const) {
      const row = o[key];
      if (Array.isArray(row)) node[key] = row.slice(0,128).filter(x=>Number.isFinite(x) && Math.abs(x)<=1e12);
    }
    if (Array.isArray(o.colors)) node.colors = o.colors.slice(0,128).filter(c=>typeof c==="string");
    for (const key of ["smooth","markers","hatched"] as const) if (typeof o[key] === "boolean") node[key] = o[key];
  }
  if (typeof o.dial === "boolean") node.dial = o.dial;
  if (["auto","round","block","meter","diamond","hollow","line","fader"].includes(String(o.thumb))) node.thumb = o.thumb as UiNode["thumb"];
  if (["solid","bipolar","ruler","dots","wave","segments"].includes(String(o.track_style))) node.track_style = o.track_style as UiNode["track_style"];
  if (["auto","pill","rocker","outline","slim","power","led"].includes(String(o.switch_style)))
    node.switch_style = o.switch_style as UiNode["switch_style"];
  if (["plain","iris"].includes(String(o.face))) node.face = o.face as UiNode["face"];
  if (["dot","none","line","needle"].includes(String(o.pointer))) node.pointer = o.pointer as UiNode["pointer"];
  if (typeof o.reverse === "boolean") node.reverse = o.reverse;
  if (typeof o.round_caps === "boolean") node.round_caps = o.round_caps;
  if (typeof o.hidden === "boolean") node.hidden = o.hidden;
  if (typeof o.floating === "boolean") node.floating = o.floating;
  if (typeof o.locked === "boolean") node.locked = o.locked;
  if (typeof o.slider_vertical === "boolean") node.slider_vertical = o.slider_vertical;
  if (kind === "divider") {
    node.vertical = o.vertical === true || o.orientation === "vertical" || o.slider_vertical === true;
    delete node.slider_vertical;
    node.thickness = node.thickness ?? node.stroke_width ?? 1;
    delete node.stroke_width;
    node.stroke = optStr(o.stroke_color) ?? node.stroke;
  }
  if (typeof o.show_search === "boolean") node.show_search = o.show_search;
  if (
    typeof o.default_value === "string" ||
    typeof o.default_value === "number" ||
    typeof o.default_value === "boolean"
  ) {
    node.default_value = o.default_value;
  }
  if (o.level === 1 || o.level === 2 || o.level === 3) node.level = o.level;
  if (typeof o.variant === "string") node.variant = o.variant as UiButtonVariant | UiBadgeVariant;
  const rawFit = typeof o.image_fit === "string" ? o.image_fit : typeof o.fit === "string" ? o.fit : undefined;
  if (rawFit === "contain" || rawFit === "cover" || rawFit === "stretch" || rawFit === "tile") {
    node.image_fit = rawFit;
    node.fit = rawFit;
  }
  if (typeof o.filled === "boolean") node.filled = o.filled;
  if (kind === "button" && o.step_state && typeof o.step_state==="object" && !Array.isArray(o.step_state))
    node.step_state = o.step_state as UiNode["step_state"];
  if (kind === "button" && o.set_state && typeof o.set_state === "object" && !Array.isArray(o.set_state))
    node.set_state = o.set_state as UiNode["set_state"];
  if (Array.isArray(o.points)) node.points = o.points.slice(0,64);
  if (kind === "shape") {
    node.stroke_width = node.thickness ?? node.stroke_width;
    node.fill = node.fill_color ?? node.fill;
    node.stroke = optStr(o.stroke_color) ?? node.stroke;
    delete node.thickness;
    delete node.fill_color;
  }
  const rawShape = typeof o.shape_kind === "string" ? o.shape_kind : typeof o.shape === "string" ? o.shape : undefined;
  if (rawShape && UI_SHAPE_KINDS.includes(rawShape as UiShapeKind)) {
    node.shape_kind = rawShape as UiShapeKind;
  }
  if (Array.isArray(o.options)) {
    node.options = o.options.map((v) => String(v));
  }
  if (Array.isArray(o.items)) {
    node.items = o.items
      .filter((it): it is Record<string, unknown> => !!it && typeof it === "object" && !Array.isArray(it))
      .map((it, idx) => ({
        id: strOr(it.id, `slot_${idx + 1}`),
        label: strOr(it.label, `Slot ${idx + 1}`),
        ...(optStr(it.sublabel) ? { sublabel: optStr(it.sublabel) } : {}),
        ...(optStr(it.color) ? { color: optStr(it.color) } : {}),
        action: strOr(it.action, `radial_${idx + 1}`),
        ...(optStr(it.action_widget) ? { action_widget: optStr(it.action_widget) } : {}),
      }));
  }
  const ns = normalizeNineSlice(o.nine_slice);
  if (ns) node.nine_slice = ns;
  const style = normalizeStyle(o.style);
  if (style) node.style = style;

  if (isContainerKind(kind)) {
    const childrenRaw = Array.isArray(o.children) ? o.children : [];
    node.children = childrenRaw
      .map((c) => normalizeNode(c, usedIds, warnings))
      .filter((c): c is UiNode => c !== null);
  }
  return node;
}

function normalizeSurface(raw: unknown, idx: number, usedIds: Set<string>, warnings: string[]): UiSurface | null {
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) return null;
  const o = raw as Record<string, unknown>;
  const rawKind = strOr(o.kind, "window");
  const kind: UiSurfaceKind = UI_SURFACE_KINDS.includes(rawKind as UiSurfaceKind)
    ? (rawKind as UiSurfaceKind)
    : "window";
  const rawAnchor = strOr(o.anchor, "center");
  const anchor: UiAnchor = UI_ANCHORS.includes(rawAnchor as UiAnchor)
    ? (rawAnchor as UiAnchor)
    : "center";
  const animRaw = o.animation && typeof o.animation === "object" ? (o.animation as Record<string, unknown>) : {};
  const rawEnter = strOr(animRaw.enter, "fade");
  const enter: UiAnimationEnter = UI_ANIMATION_ENTERS.includes(rawEnter as UiAnimationEnter)
    ? (rawEnter as UiAnimationEnter)
    : "fade";

  const id = uniqueUiId(strOr(o.id, `surface_${idx + 1}`), usedIds);
  const surface: UiSurface = {
    id,
    kind,
    title: strOr(o.title, `Surface ${idx + 1}`),
    anchor,
    ...(typeof o.visible === "boolean" ? {visible:o.visible} : {}),
    x: numOr(o.x, 0),
    y: numOr(o.y, 0),
    w: Math.max(1, numOr(o.w, kind === "radial" ? 320 : 360)),
    h: Math.max(0, numOr(o.h, kind === "radial" ? 320 : 0)),
    draggable: o.draggable !== false,
    resizable: o.resizable !== false,
    interactive: o.interactive !== undefined ? Boolean(o.interactive) : kind !== "hud",
    closable: o.closable !== undefined ? Boolean(o.closable) : kind !== "hud",
    show_title_bar: o.show_title_bar !== undefined ? Boolean(o.show_title_bar) : kind === "window" || kind === "drawer",
    animation: {
      enter,
      duration_ms: Math.max(0, Math.min(2000, numOr(animRaw.duration_ms, 200))),
    },
    children: [],
  };

  if (typeof o.w_pct==="number") surface.w_pct=o.w_pct;
  if (typeof o.h_pct==="number") surface.h_pct=o.h_pct;
  const xPct = optNum(o.x_pct);
  const yPct = optNum(o.y_pct);
  if (xPct !== undefined) surface.x_pct = xPct;
  if (yPct !== undefined) surface.y_pct = yPct;
  const hotkey = optStr(o.hotkey);
  if (hotkey) surface.hotkey = hotkey;
  const visibleWhen = optStr(o.visible_when);
  if (visibleWhen) surface.visible_when = visibleWhen;
  const style = normalizeStyle(o.style);
  if (style) surface.style = style;

  const rawChildren = Array.isArray(o.children) ? o.children : [];
  surface.children = rawChildren
    .map((c) => normalizeNode(c, usedIds, warnings))
    .filter((c): c is UiNode => c !== null);

  return surface;
}

export function parseUiDocument(rawJson: string): {
  doc: UiDocument | null;
  error: string;
  warnings: string[];
} {
  const warnings: string[] = [];
  if (!rawJson || !rawJson.trim()) {
    return { doc: defaultUiDocument(), error: "", warnings };
  }
  try {
    const raw = JSON.parse(rawJson);
    if (!raw || typeof raw !== "object" || Array.isArray(raw)) {
      return { doc: null, error: "ui.json must be a JSON object.", warnings };
    }
    const o = raw as Record<string, unknown>;
    if (o.schema && o.schema !== UI_SCHEMA_VERSION) {
      warnings.push(`Expected schema "${UI_SCHEMA_VERSION}", found "${String(o.schema)}". Normalized to "${UI_SCHEMA_VERSION}".`);
    }
    const usedIds = new Set<string>();
    const fonts: UiFontDef[] = Array.isArray(o.fonts)
      ? o.fonts
          .filter((f): f is Record<string, unknown> => !!f && typeof f === "object" && !Array.isArray(f))
          .map((f, idx) => ({
            id: sanitizeUiId(strOr(f.id, `font_${idx + 1}`), `font_${idx + 1}`),
            file: strOr(f.file, ""),
            size: Math.max(8, Math.min(72, numOr(f.size, 15))),
          }))
      : [];

    const surfacesRaw = Array.isArray(o.surfaces) ? o.surfaces : [];
    const surfaces = surfacesRaw
      .map((s, idx) => normalizeSurface(s, idx, usedIds, warnings))
      .filter((s): s is UiSurface => s !== null);

    const doc: UiDocument = {
      schema: UI_SCHEMA_VERSION,
      id: sanitizeUiId(strOr(o.id, "custom_ui_mod"), "custom_ui_mod"),
      title: strOr(o.title, "Custom UI Mod").trim() || "Custom UI Mod",
      ...(o.state && typeof o.state==="object" && !Array.isArray(o.state) ? {state:o.state as Record<string,unknown>} : {}),
      ...(o.replace_default_ui === true ? { replace_default_ui: true } : {}),
      theme: normalizeTheme(o.theme),
      fonts,
      surfaces,
    };
    return { doc, error: "", warnings };
  } catch (e) {
    return { doc: null, error: String(e), warnings };
  }
}

export function serializeUiDocument(doc: UiDocument): string {
  return JSON.stringify(doc, null, 2) + "\n";
}

// ---------- State Extraction & Safe Condition Evaluator ----------

export function extractBindDefaults(doc: UiDocument): Record<string, unknown> {
  const state: Record<string, unknown> = {};
  function walk(nodes: UiNode[] | undefined) {
    if (!nodes) return;
    for (const n of nodes) {
      if (n.bind) {
        if (n.default_value !== undefined) {
          state[n.bind] = n.default_value;
        } else if (n.kind === "toggle" || n.kind === "checkbox") {
          state[n.bind] = Boolean(n.value);
        } else if (n.kind === "slider") {
          const min = n.min ?? 0;
          const max = n.max ?? 1;
          state[n.bind] = Math.max(min, Math.min(max,n.value ?? 0));
        } else if (n.kind === "segmented" || n.kind === "dropdown") {
          state[n.bind] = n.options?.[0] ?? "";
        } else if (n.kind === "listbox") {
          state[n.bind] = 0;
        } else if (n.kind === "color") {
          state[n.bind] = "#F04B60FF";
        } else if (n.kind === "hotkey") {
          state[n.bind] = "f8";
        } else if (n.kind === "ring" || n.kind === "bar") {
          state[n.bind] = n.value ?? n.min ?? 0;
        } else if (n.kind === "tabs") {
          state[n.bind] = n.children?.[0]?.id ?? "";
        } else if (!(n.bind in state)) {
          state[n.bind] = n.text ?? "";
        }
      }
      if (n.kind === "xy_pad") {
        if (n.bind_x && !(n.bind_x in state)) state[n.bind_x] = n.default_x ?? 0;
        if (n.bind_y && !(n.bind_y in state)) state[n.bind_y] = n.default_y ?? 0;
      }
      if (n.children) walk(n.children);
    }
  }
  for (const s of doc.surfaces) {
    walk(s.children);
  }
  return { ...state, ...doc.state };
}

export function collectActionNames(doc: UiDocument): string[] {
  const out = new Set<string>();
  function walk(nodes: UiNode[] | undefined) {
    if (!nodes) return;
    for (const n of nodes) {
      if (n.action && n.action.trim()) out.add(n.action.trim());
      if (n.items) {
        for (const it of n.items) {
          if (it.action && it.action.trim()) out.add(it.action.trim());
        }
      }
      if (n.children) walk(n.children);
    }
  }
  for (const s of doc.surfaces) walk(s.children);
  return [...out];
}

function resolveStateValue(token: string, state: Record<string, unknown>): unknown {
  const t = token.trim();
  if ((t.startsWith("'") && t.endsWith("'")) || (t.startsWith('"') && t.endsWith('"'))) {
    return t.slice(1, -1);
  }
  if (t === "true") return true;
  if (t === "false") return false;
  if (t === "null" || t === "nil") return null;
  if (/^-?\d+(\.\d+)?$/.test(t)) return Number(t);
  const key = t.startsWith("state.") ? t.slice(6) : t;
  return state[key];
}

function evalSimpleAtom(atom: string, state: Record<string, unknown>): boolean {
  const trimmed = atom.trim();
  if (!trimmed) return true;
  if (trimmed.startsWith("!")) {
    return !evalSimpleAtom(trimmed.slice(1), state);
  }
  const m = trimmed.match(/^(.+?)\s*(==|!=|<=|>=|<|>)\s*(.+)$/);
  if (m) {
    const lhs = resolveStateValue(m[1], state);
    const op = m[2];
    const rhs = resolveStateValue(m[3], state);
    switch (op) {
      case "==": return lhs == rhs;
      case "!=": return lhs != rhs;
      case "<": return Number(lhs) < Number(rhs);
      case "<=": return Number(lhs) <= Number(rhs);
      case ">": return Number(lhs) > Number(rhs);
      case ">=": return Number(lhs) >= Number(rhs);
    }
  }
  const v = resolveStateValue(trimmed, state);
  return Boolean(v);
}

/** Safe expression evaluator mirroring BSX CustomUI C++ visible_when / disabled_when rules. */
export function evaluateCondition(
  expr: string | undefined,
  state: Record<string, unknown>,
  fallback = true,
): boolean {
  if (!expr || !expr.trim()) return fallback;
  const orParts = expr.split("||");
  for (const orPart of orParts) {
    const andParts = orPart.split("&&");
    if (andParts.every((p) => evalSimpleAtom(p, state))) return true;
  }
  return false;
}

// ---------- Undo / Redo History Stack (50 steps) ----------

export interface UiHistoryStack {
  past: string[];
  present: string;
  future: string[];
  limit: number;
}

export function createUiHistory(initialJson: string, limit = 50): UiHistoryStack {
  return { past: [], present: initialJson, future: [], limit };
}

export function pushUiHistory(stack: UiHistoryStack, nextJson: string): UiHistoryStack {
  if (nextJson === stack.present) return stack;
  const past = [...stack.past, stack.present];
  if (past.length > stack.limit) past.splice(0, past.length - stack.limit);
  return { past, present: nextJson, future: [], limit: stack.limit };
}

export function undoUiHistory(stack: UiHistoryStack): UiHistoryStack {
  if (stack.past.length === 0) return stack;
  const prev = stack.past[stack.past.length - 1];
  return {
    past: stack.past.slice(0, -1),
    present: prev,
    future: [stack.present, ...stack.future].slice(0, stack.limit),
    limit: stack.limit,
  };
}

export function redoUiHistory(stack: UiHistoryStack): UiHistoryStack {
  if (stack.future.length === 0) return stack;
  const next = stack.future[0];
  return {
    past: [...stack.past, stack.present].slice(-stack.limit),
    present: next,
    future: stack.future.slice(1),
    limit: stack.limit,
  };
}

// ---------- Color & Formatting Utilities ----------

export function parseHexColor(raw: string | undefined, fallback = "#1A1E28FF"): { hex6: string; alpha: number } {
  const cleaned = (raw || fallback).trim().replace(/^#/, "");
  if (/^[0-9a-fA-F]{6}$/.test(cleaned)) {
    return { hex6: `#${cleaned.toUpperCase()}`, alpha: 1 };
  }
  if (/^[0-9a-fA-F]{8}$/.test(cleaned)) {
    const a = parseInt(cleaned.slice(6, 8), 16) / 255;
    return { hex6: `#${cleaned.slice(0, 6).toUpperCase()}`, alpha: Math.round(a * 100) / 100 };
  }
  if (/^[0-9a-fA-F]{3}$/.test(cleaned)) {
    const r = cleaned[0] + cleaned[0];
    const g = cleaned[1] + cleaned[1];
    const b = cleaned[2] + cleaned[2];
    return { hex6: `#${(r + g + b).toUpperCase()}`, alpha: 1 };
  }
  return { hex6: "#1A1E28", alpha: 1 };
}

export function composeHexAlpha(hex6: string, alpha: number): string {
  const c = hex6.trim().replace(/^#/, "").slice(0, 6).padEnd(6, "0").toUpperCase();
  const aByte = Math.max(0, Math.min(255, Math.round(alpha * 255)))
    .toString(16)
    .padStart(2, "0")
    .toUpperCase();
  return `#${c}${aByte}`;
}

export function hexToCssRgba(raw: string | undefined, fallback = "transparent"): string {
  if (!raw || !raw.trim()) return fallback;
  const trimmed = raw.trim();
  if (trimmed.startsWith("rgb") || trimmed.startsWith("hsl") || trimmed === "transparent") return trimmed;
  const { hex6, alpha } = parseHexColor(trimmed);
  const r = parseInt(hex6.slice(1, 3), 16);
  const g = parseInt(hex6.slice(3, 5), 16);
  const b = parseInt(hex6.slice(5, 7), 16);
  return `rgba(${r}, ${g}, ${b}, ${alpha})`;
}

export function formatNumericValue(value: number, fmt?: string): string {
  if (!Number.isFinite(value)) return "0";
  if (!fmt || !fmt.trim()) return Number.isInteger(value) ? String(value) : value.toFixed(2);
  const isPct = fmt.includes("%%");
  const displayVal = isPct && value >= 0 && value <= 1 ? value * 100 : value;
  return fmt.replace(/%(\.(\d+))?([fd])/i, (_m, _dot, prec) => {
    const p = prec !== undefined ? Number(prec) : 0;
    return displayVal.toFixed(p);
  }).replace(/%%/g, "%");
}

// ---------- Asset & Live Mod Widget Binding Helpers ----------

/** Resolves a relative texture path against the companion asset data-URL cache. */
export function resolveAssetUrl(
  relPath: string | undefined | null,
  assetUrls?: Record<string, string>,
): string | undefined {
  if (!relPath || !assetUrls) return undefined;
  const cleaned = relPath.trim().replace(/\\/g, "/").replace(/^\.\//, "");
  if (!cleaned) return undefined;
  if (assetUrls[cleaned]) return assetUrls[cleaned];
  if (assetUrls[relPath]) return assetUrls[relPath];
  const noAssets = cleaned.replace(/^assets\//i, "");
  if (assetUrls[noAssets]) return assetUrls[noAssets];
  const withAssets = cleaned.startsWith("assets/") ? cleaned : `assets/${cleaned}`;
  if (assetUrls[withAssets]) return assetUrls[withAssets];
  const base = cleaned.split("/").pop();
  if (base && assetUrls[base]) return assetUrls[base];
  const low = cleaned.toLowerCase();
  const lowBase = (base || "").toLowerCase();
  for (const [k, v] of Object.entries(assetUrls)) {
    const nk = k.replace(/\\/g, "/").toLowerCase();
    if (nk === low || nk === `assets/${low}` || nk.replace(/^assets\//, "") === low || (lowBase && nk.split("/").pop() === lowBase)) {
      return v;
    }
  }
  return undefined;
}

/** Parses a `bind_widget` / `action_widget` reference ("owner::key" or bare "key"). */
export function parseWidgetRef(ref: string | undefined | null): { owner: string | null; key: string } | null {
  if (!ref || !ref.trim()) return null;
  const trimmed = ref.trim();
  const sep = trimmed.indexOf("::");
  if (sep > 0) {
    const owner = trimmed.slice(0, sep).trim();
    const key = trimmed.slice(sep + 2).trim();
    return key ? { owner: owner || null, key } : null;
  }
  return { owner: null, key: trimmed };
}

/** Finds the live BSX.Lua.UI/6 widget snapshot matching a `bind_widget` / `action_widget` reference. */
export function resolveBoundModWidget(
  ref: string | undefined | null,
  modPanels?: UiPanelSnapshot[],
  defaultOwner?: string,
): UiWidgetSnapshot | null {
  if (!modPanels || modPanels.length === 0) return null;
  const parsed = parseWidgetRef(ref);
  if (!parsed) return null;
  const targetOwner = (parsed.owner || defaultOwner || "").toLowerCase();
  if (targetOwner) {
    for (const p of modPanels) {
      if ((p.owner || "").toLowerCase() !== targetOwner) continue;
      const hit = p.widgets.find((w) => w.key === parsed.key);
      if (hit) return hit;
    }
  }
  for (const p of modPanels) {
    const hit = p.widgets.find((w) => w.key === parsed.key);
    if (hit) return hit;
  }
  return null;
}

/** Collects all `bind_widget`, `bind_widget_x`, `bind_widget_y`, and `action_widget` refs in a document. */
export function collectBoundWidgetRefs(doc: UiDocument): string[] {
  const out = new Set<string>();
  function walk(nodes: UiNode[] | undefined) {
    if (!nodes) return;
    for (const n of nodes) {
      if (n.bind_widget?.trim()) out.add(n.bind_widget.trim());
      if (n.bind_widget_x?.trim()) out.add(n.bind_widget_x.trim());
      if (n.bind_widget_y?.trim()) out.add(n.bind_widget_y.trim());
      if (n.action_widget?.trim()) out.add(n.action_widget.trim());
      if (n.items) {
        for (const it of n.items) {
          if (it.action_widget?.trim()) out.add(it.action_widget.trim());
        }
      }
      if (n.children) walk(n.children);
    }
  }
  for (const s of doc.surfaces) walk(s.children);
  return [...out];
}
