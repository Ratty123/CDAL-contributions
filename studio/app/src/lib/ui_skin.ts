// Types, sharp CDAL presets, serialization, and flat-to-tree layout parser for BSX Mod Menu Skins ("bsx.skin/1").
// Matches bsx/overlay/ui_skin.cpp, bsx/lua/ui_dump.hpp, and studio/app/src/lib/api.ts.

import type { UiPanelSnapshot, UiPanelsResponse, UiWidgetSnapshot } from "./api";
import { UI_ANCHORS, uniqueUiId, type UiAnchor, type UiDocument, type UiNode } from "./ui_schema";

export type { UiPanelSnapshot, UiPanelsResponse, UiWidgetSnapshot };

export const BSX_SKIN_SCHEMA = "bsx.skin/1" as const;

export type BsxSkinWindowMode = "inherit" | "hub" | "solo";

export type BsxSkinFit = "cover" | "contain" | "stretch" | "tile";

export type BsxSkinAnchor = UiAnchor;

export type BsxSkinDecorationKind =
  | "image"
  | "nine_slice"
  | "rect"
  | "line"
  | "circle"
  | "arc"
  | "crosshair"
  | "text";

export type BsxSkinDecorationLayer = "menu_bg" | "menu_fg" | "hud";

export const BSX_SKIN_FITS: BsxSkinFit[] = ["cover", "contain", "stretch", "tile"];

export const BSX_SKIN_DECORATION_KINDS: BsxSkinDecorationKind[] = [
  "image",
  "nine_slice",
  "rect",
  "line",
  "circle",
  "arc",
  "crosshair",
  "text",
];

export const BSX_SKIN_DECORATION_LAYERS: BsxSkinDecorationLayer[] = [
  "hud",
  "menu_bg",
  "menu_fg",
];

export const BSX_SKIN_MAX_DECORATIONS = 32;

export interface BsxSkinNineSlice {
  image: string;
  l: number;
  t: number;
  r: number;
  b: number;
  tint?: string;
}

export interface BsxSkinDecoration {
  id: string;
  kind: BsxSkinDecorationKind;
  layer: BsxSkinDecorationLayer;
  anchor: BsxSkinAnchor;
  x: number;
  y: number;
  w: number;
  h: number;
  image?: string;
  fit?: BsxSkinFit;
  nine_slice?: BsxSkinNineSlice;
  color?: string;
  border_color?: string;
  border_width?: number;
  radius?: number;
  opacity?: number;
  text?: string;
  font_size?: number;
  visible_in_gameplay?: boolean;
  visible_in_menu?: boolean;
}

export interface BsxSkinWindow {
  show_hub_title?: boolean;
  show_brand?: boolean;
  show_banner?: boolean;
  place_hub?: boolean;
  placement_scale?: number;
  hub_title?: string;
  wordmark?: string;
  heading?: string;
  subtitle?: string;
  emblem?: "camera" | "compass" | "spark" | "sliders";
  mode: BsxSkinWindowMode;
  section_min_width?: number;
  x?: number;
  y?: number;
  w?: number;
  h?: number;
  alpha?: number;
  no_title_bar?: boolean;
  resizable?: boolean;
  bg_image?: string;
  bg_fit?: BsxSkinFit;
  bg_opacity?: number;
  bg_tint?: string;
  nine_slice?: BsxSkinNineSlice;
  header_image?: string;
  header_height?: number;
  replace_default_ui?: boolean;
}

export interface BsxSkinStyle {
  window_bg?: string;
  child_bg?: string;
  frame_bg?: string;
  header?: string;
  border?: string;
  text?: string;
  text_muted?: string;
  accent?: string;
  title_bg?: string;
  check_mark?: string;
  slider_grab?: string;
  tab?: string;
  radius?: number;
  border_width?: number;
  padding_x?: number;
  padding_y?: number;
  spacing_x?: number;
  spacing_y?: number;
  row_divider_opacity?: number;
  frame_padding_x?: number;
  frame_padding_y?: number;
  font_scale?: number;
}

export interface BsxWidgetSkinOverride {
  offset_x?: number;
  offset_y?: number;
  hidden?: boolean;
  label?: string;
  accent?: string;
  width?: number;
  height?: number;
}

export interface BsxUiSkin {
  player_page?: UiDocument | false;
  schema: "bsx.skin/1";
  owner: string;
  enabled: boolean;
  window: BsxSkinWindow;
  style: BsxSkinStyle;
  widgets: Record<string, BsxWidgetSkinOverride>;
  decorations: BsxSkinDecoration[];
}

export interface BsxSkinPreset {
  id: string;
  name: string;
  tagline: string;
  swatches: [string, string, string];
  style: Required<BsxSkinStyle>;
}

export const BSX_SKIN_PRESETS: BsxSkinPreset[] = [
  {
    id: "cdal_dark",
    name: "CDAL Dark",
    tagline: "Official CDAL dark tokens: flat ink greys, 1px borders, sharp 3px radius, crimson accent",
    swatches: ["#0D1015", "#171B22", "#F04B60"],
    style: {
      window_bg: "#0D1015F7",
      child_bg: "#11151BF5",
      frame_bg: "#171B22FF",
      header: "#171B22FF",
      border: "#2A2F38FF",
      text: "#F1F2F4FF",
      text_muted: "#A0A7B2FF",
      accent: "#F04B60FF",
      title_bg: "#11151BFF",
      check_mark: "#F04B60FF",
      slider_grab: "#F04B60FF",
      tab: "#11151BFF",
      radius: 3,
      border_width: 1,
      padding_x: 14,
      padding_y: 12,
      spacing_x: 8,
      spacing_y: 6,
      row_divider_opacity: 0.6,
      frame_padding_x: 8,
      frame_padding_y: 5,
      font_scale: 1.0,
    },
  },
  {
    id: "slate_flat",
    name: "Slate Flat",
    tagline: "Cool charcoal slate with crisp steel-blue highlights and flat controls",
    swatches: ["#10141B", "#18202B", "#4C9BE8"],
    style: {
      window_bg: "#10141BF5",
      child_bg: "#141922F5",
      frame_bg: "#1C2330FF",
      header: "#1F2836FF",
      border: "#2D3849FF",
      text: "#EDF2F7FF",
      text_muted: "#95A3B8FF",
      accent: "#4C9BE8FF",
      title_bg: "#0E1219FF",
      check_mark: "#4C9BE8FF",
      slider_grab: "#4C9BE8FF",
      tab: "#161C26FF",
      radius: 3,
      border_width: 1,
      padding_x: 12,
      padding_y: 10,
      spacing_x: 8,
      spacing_y: 6,
      row_divider_opacity: 0.6,
      frame_padding_x: 8,
      frame_padding_y: 5,
      font_scale: 1.0,
    },
  },
  {
    id: "high_contrast",
    name: "High Contrast",
    tagline: "Pure obsidian background, 2px sharp borders, high-visibility amber controls",
    swatches: ["#06070A", "#141720", "#FACC15"],
    style: {
      window_bg: "#06070AFC",
      child_bg: "#0B0D12FC",
      frame_bg: "#141720FF",
      header: "#1C202CFF",
      border: "#E2E8F0FF",
      text: "#FFFFFFFF",
      text_muted: "#CBD5E1FF",
      accent: "#FACC15FF",
      title_bg: "#06070AFF",
      check_mark: "#FACC15FF",
      slider_grab: "#FACC15FF",
      tab: "#141720FF",
      radius: 0,
      border_width: 2,
      padding_x: 12,
      padding_y: 10,
      spacing_x: 8,
      spacing_y: 6,
      row_divider_opacity: 0.6,
      frame_padding_x: 8,
      frame_padding_y: 5,
      font_scale: 1.05,
    },
  },
  {
    id: "crimson_sharp",
    name: "Crimson Sharp",
    tagline: "Dark garnet slate with 2px edges and deep scarlet active accents",
    swatches: ["#0F0C10", "#1E1721", "#D7263D"],
    style: {
      window_bg: "#0F0C10F7",
      child_bg: "#151017F5",
      frame_bg: "#1E1721FF",
      header: "#261A26FF",
      border: "#3E2733FF",
      text: "#F5EFF2FF",
      text_muted: "#B09CA7FF",
      accent: "#D7263DFF",
      title_bg: "#140E14FF",
      check_mark: "#F04B60FF",
      slider_grab: "#F04B60FF",
      tab: "#1B131DFF",
      radius: 2,
      border_width: 1,
      padding_x: 12,
      padding_y: 10,
      spacing_x: 8,
      spacing_y: 6,
      row_divider_opacity: 0.6,
      frame_padding_x: 8,
      frame_padding_y: 5,
      font_scale: 1.0,
    },
  },
];

export const DEFAULT_SKIN_STYLE: Required<BsxSkinStyle> = { ...BSX_SKIN_PRESETS[0].style };

export function cleanSkinOwner(raw: string): string {
  const s = raw
    .trim()
    .replace(/[^A-Za-z0-9_.-]+/g, "_")
    .replace(/\.{2,}/g, "_")
    .replace(/^\.+|\.+$/g, "")
    .slice(0, 63);
  return s || "mod";
}

export function stripImGuiId(label: string | undefined | null): string {
  if (!label) return "";
  const idx = label.indexOf("##");
  return idx >= 0 ? label.slice(0, idx) : label;
}

// Keep the default implicit in a skin so existing mods and fresh installs agree.
export const DEFAULT_SECTION_WIDTH = 340;
export function sectionWidthFor(window: BsxSkinWindow): number {
  const width = window.section_min_width ?? DEFAULT_SECTION_WIDTH;
  return width === 0 ? 0 : Math.max(300, width);
}

// Converting an original panel creates editable groups, never a set of fixed
// coordinates. Headings, footers and standalone controls keep their order.
export function groupPanelSections(nodes: UiNode[], used: Set<string>, width: number): UiNode[] {
  if (!width) return nodes;
  const result: UiNode[] = [];
  const settings = new Set(["checkbox", "slider", "dropdown", "hotkey", "color"]);
  for (let i = 0; i < nodes.length;) {
    const sections = nodes[i].kind === "section";
    let end = i;
    while (end < nodes.length && (sections ? nodes[end].kind === "section" : settings.has(nodes[end].kind))) end++;
    if (end - i < 2) {
      result.push(nodes[i++]);
      continue;
    }
    const group = nodes.slice(i, end);
    const columns = !sections && group.length === 4 ? 2 : Math.min(group.length, 3);
    result.push({ id: uniqueUiId(sections ? "sections" : "settings", used), kind: "grid", columns,
      min_column_width: width, style: { gap: 12 }, children: group });
    i = end;
  }
  return result;
}

export function createDefaultSkin(owner: string): BsxUiSkin {
  return {
    schema: BSX_SKIN_SCHEMA,
    owner: cleanSkinOwner(owner),
    enabled: true,
    // An untouched skin inherits the actual panel and overlay theme. Materializing
    // inspector fallback values here would silently change a mod on first preview.
    window: { mode: "inherit" },
    style: {},
    widgets: {},
    decorations: [],
  };
}

export function createDefaultDecoration(
  kind: BsxSkinDecorationKind,
  existingIds?: Set<string>,
): BsxSkinDecoration {
  const used = existingIds ?? new Set<string>();
  const prefix =
    kind === "nine_slice"
      ? "frame"
      : kind === "image"
        ? "art"
        : kind === "crosshair"
          ? "reticle"
          : kind;
  let n = 1;
  let id = `${prefix}_${n}`;
  while (used.has(id)) {
    n += 1;
    id = `${prefix}_${n}`;
  }
  used.add(id);

  if (kind === "image") {
    return {
      id,
      kind,
      layer: "menu_bg",
      anchor: "top_left",
      x: 16,
      y: 16,
      w: 180,
      h: 96,
      image: "",
      fit: "contain",
      color: "#FFFFFFFF",
      opacity: 1,
      visible_in_gameplay: true,
      visible_in_menu: true,
    };
  }
  if (kind === "nine_slice") {
    return {
      id,
      kind,
      layer: "menu_bg",
      anchor: "top_left",
      x: 12,
      y: 12,
      w: 260,
      h: 160,
      nine_slice: { image: "", l: 12, t: 12, r: 12, b: 12, tint: "#FFFFFFFF" },
      opacity: 1,
      visible_in_gameplay: true,
      visible_in_menu: true,
    };
  }
  if (kind === "crosshair") {
    return {
      id,
      kind,
      layer: "hud",
      anchor: "center",
      x: 0,
      y: 0,
      w: 28,
      h: 28,
      color: "#F04B60FF",
      border_width: 1.5,
      opacity: 0.9,
      visible_in_gameplay: true,
      visible_in_menu: false,
    };
  }
  if (kind === "text") {
    return {
      id,
      kind,
      layer: "hud",
      anchor: "top_left",
      x: 24,
      y: 24,
      w: 180,
      h: 28,
      text: "HUD Label",
      font_size: 16,
      color: "#F1F2F4FF",
      opacity: 1,
      visible_in_gameplay: true,
      visible_in_menu: true,
    };
  }
  if (kind === "line") {
    return {
      id,
      kind,
      layer: "menu_fg",
      anchor: "top_left",
      x: 16,
      y: 48,
      w: 220,
      h: 4,
      color: "#F04B60FF",
      border_width: 2,
      opacity: 1,
      visible_in_gameplay: true,
      visible_in_menu: true,
    };
  }
  if (kind === "circle" || kind === "arc") {
    return {
      id,
      kind,
      layer: "hud",
      anchor: "center",
      x: 0,
      y: 0,
      w: 64,
      h: 64,
      color: "#F04B6030",
      border_color: "#F04B60FF",
      border_width: 2,
      opacity: 1,
      visible_in_gameplay: true,
      visible_in_menu: true,
    };
  }
  return {
    id,
    kind: "rect",
    layer: "menu_bg",
    anchor: "top_left",
    x: 16,
    y: 16,
    w: 180,
    h: 84,
    color: "#171B22CC",
    border_color: "#2A2F38FF",
    border_width: 1,
    radius: 3,
    opacity: 1,
    visible_in_gameplay: true,
    visible_in_menu: true,
  };
}

export function applySkinPreset(skin: BsxUiSkin, presetId: string): BsxUiSkin {
  const preset = BSX_SKIN_PRESETS.find((p) => p.id === presetId) ?? BSX_SKIN_PRESETS[0];
  return {
    ...skin,
    enabled: true,
    style: { ...preset.style },
  };
}

function optStr(v: unknown): string | undefined {
  return typeof v === "string" && v.trim().length > 0 ? v.trim() : undefined;
}

function optNum(v: unknown): number | undefined {
  if (v === null || v === undefined || v === "") return undefined;
  const n = Number(v);
  return Number.isFinite(n) ? n : undefined;
}

function optFit(v: unknown): BsxSkinFit | undefined {
  return v === "cover" || v === "contain" || v === "stretch" || v === "tile" ? v : undefined;
}

function parseSkinNineSlice(raw: unknown): BsxSkinNineSlice | undefined {
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) return undefined;
  const o = raw as Record<string, unknown>;
  const image = optStr(o.image);
  if (!image) return undefined;
  const ns: BsxSkinNineSlice = {
    image,
    l: Math.max(0, optNum(o.l) ?? optNum(o.left) ?? 8),
    t: Math.max(0, optNum(o.t) ?? optNum(o.top) ?? 8),
    r: Math.max(0, optNum(o.r) ?? optNum(o.right) ?? 8),
    b: Math.max(0, optNum(o.b) ?? optNum(o.bottom) ?? 8),
  };
  const tint = optStr(o.tint);
  if (tint) ns.tint = tint;
  return ns;
}

function parseSkinDecoration(raw: unknown, idx: number, usedIds: Set<string>): BsxSkinDecoration | null {
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) return null;
  const o = raw as Record<string, unknown>;
  const rawKind = typeof o.kind === "string" ? o.kind.trim().toLowerCase() : "";
  if (!BSX_SKIN_DECORATION_KINDS.includes(rawKind as BsxSkinDecorationKind)) return null;
  const kind = rawKind as BsxSkinDecorationKind;
  const rawLayer = typeof o.layer === "string" ? o.layer.trim().toLowerCase() : "hud";
  const layer: BsxSkinDecorationLayer = BSX_SKIN_DECORATION_LAYERS.includes(rawLayer as BsxSkinDecorationLayer)
    ? (rawLayer as BsxSkinDecorationLayer)
    : "hud";
  const rawAnchor = typeof o.anchor === "string" ? o.anchor.trim().toLowerCase() : "top_left";
  const anchor: BsxSkinAnchor = UI_ANCHORS.includes(rawAnchor as UiAnchor)
    ? (rawAnchor as UiAnchor)
    : "top_left";

  let id = optStr(o.id) || `deco_${idx + 1}`;
  if (usedIds.has(id)) {
    let n = 2;
    while (usedIds.has(`${id}_${n}`)) n += 1;
    id = `${id}_${n}`;
  }
  usedIds.add(id);

  const deco: BsxSkinDecoration = {
    id,
    kind,
    layer,
    anchor,
    x: optNum(o.x) ?? 0,
    y: optNum(o.y) ?? 0,
    w: Math.max(4, optNum(o.w) ?? 120),
    h: Math.max(2, optNum(o.h) ?? 64),
    visible_in_gameplay: typeof o.visible_in_gameplay === "boolean" ? o.visible_in_gameplay : true,
    visible_in_menu: typeof o.visible_in_menu === "boolean" ? o.visible_in_menu : true,
  };
  const img = optStr(o.image);
  if (img) deco.image = img;
  const fit = optFit(o.fit);
  if (fit) deco.fit = fit;
  const ns = parseSkinNineSlice(o.nine_slice);
  if (ns) deco.nine_slice = ns;
  const color = optStr(o.color);
  if (color) deco.color = color;
  const borderCol = optStr(o.border_color);
  if (borderCol) deco.border_color = borderCol;
  const bw = optNum(o.border_width);
  if (bw !== undefined) deco.border_width = Math.max(0, Math.min(24, bw));
  const rad = optNum(o.radius);
  if (rad !== undefined) deco.radius = Math.max(0, Math.min(256, rad));
  const op = optNum(o.opacity);
  if (op !== undefined) deco.opacity = Math.max(0, Math.min(1, op));
  if (typeof o.text === "string" && o.text.length > 0) deco.text = o.text;
  const fs = optNum(o.font_size);
  if (fs !== undefined) deco.font_size = Math.max(8, Math.min(96, fs));
  return deco;
}

export function parseSkinJson(raw: string | null | undefined, fallbackOwner: string): BsxUiSkin {
  const base = createDefaultSkin(fallbackOwner);
  if (!raw || !raw.trim()) return base;
  try {
    const obj = JSON.parse(raw);
    if (!obj || typeof obj !== "object" || Array.isArray(obj)) return base;
    const o = obj as Record<string, unknown>;
    const owner = typeof o.owner === "string" && o.owner.trim() ? cleanSkinOwner(o.owner) : base.owner;
    const enabled = typeof o.enabled === "boolean" ? o.enabled : true;

    const win: BsxSkinWindow = { ...base.window };
    if (o.window && typeof o.window === "object" && !Array.isArray(o.window)) {
      const w = o.window as Record<string, unknown>;
      if (w.mode === "inherit" || w.mode === "hub" || w.mode === "solo") win.mode = w.mode;
      if (typeof w.show_hub_title === "boolean") win.show_hub_title = w.show_hub_title;
      if (typeof w.show_brand === "boolean") win.show_brand = w.show_brand;
      if (typeof w.show_banner === "boolean") win.show_banner = w.show_banner;
      if (typeof w.place_hub === "boolean") win.place_hub = w.place_hub;
      const section = optNum(w.section_min_width);
      if (section !== undefined && section >= 0 && section <= 4096) win.section_min_width = section;
      const basis = optNum(w.placement_scale);
      if (basis === 0 || (basis !== undefined && basis >= 0.85 && basis <= 2)) win.placement_scale = basis;
      if (typeof w.hub_title === "string") win.hub_title = w.hub_title;
      if (typeof w.wordmark === "string") win.wordmark = w.wordmark;
      if (typeof w.heading === "string") win.heading = w.heading;
      if (typeof w.subtitle === "string") win.subtitle = w.subtitle;
      if (w.emblem === "camera" || w.emblem === "compass" || w.emblem === "spark" || w.emblem === "sliders") win.emblem = w.emblem;
      const x = optNum(w.x);
      const y = optNum(w.y);
      const ww = optNum(w.w);
      const wh = optNum(w.h);
      const alpha = optNum(w.alpha);
      if (x !== undefined) win.x = x;
      if (y !== undefined) win.y = y;
      if (ww !== undefined && ww > 0) win.w = ww;
      if (wh !== undefined && wh > 0) win.h = wh;
      if (alpha !== undefined) win.alpha = Math.max(0.2, Math.min(1.0, alpha));
      if (typeof w.no_title_bar === "boolean") win.no_title_bar = w.no_title_bar;
      if (typeof w.resizable === "boolean") win.resizable = w.resizable;
      const bgImg = optStr(w.bg_image);
      if (bgImg) win.bg_image = bgImg;
      const bgFit = optFit(w.bg_fit);
      if (bgFit) win.bg_fit = bgFit;
      const bgOp = optNum(w.bg_opacity);
      if (bgOp !== undefined) win.bg_opacity = Math.max(0, Math.min(1, bgOp));
      const bgTint = optStr(w.bg_tint);
      if (bgTint) win.bg_tint = bgTint;
      const winNs = parseSkinNineSlice(w.nine_slice);
      if (winNs) win.nine_slice = winNs;
      const hdrImg = optStr(w.header_image);
      if (hdrImg) win.header_image = hdrImg;
      const hdrH = optNum(w.header_height);
      if (hdrH !== undefined) win.header_height = Math.max(16, Math.min(160, hdrH));
      if (typeof w.replace_default_ui === "boolean") win.replace_default_ui = w.replace_default_ui;
    }

    const style: BsxSkinStyle = { ...base.style };
    if (o.style && typeof o.style === "object" && !Array.isArray(o.style)) {
      const st = o.style as Record<string, unknown>;
      const colorKeys = [
        "window_bg",
        "child_bg",
        "frame_bg",
        "header",
        "border",
        "text",
        "text_muted",
        "accent",
        "title_bg",
        "check_mark",
        "slider_grab",
        "tab",
      ] as const;
      for (const k of colorKeys) {
        const val = optStr(st[k]);
        if (val) style[k] = val;
      }
      const numKeys = [
        "radius",
        "border_width",
        "padding_x",
        "padding_y",
        "spacing_x",
        "spacing_y",
        "row_divider_opacity",
        "frame_padding_x",
        "frame_padding_y",
        "font_scale",
      ] as const;
      for (const k of numKeys) {
        const val = optNum(st[k]);
        if (val !== undefined) style[k] = val;
      }
    }

    const widgets: Record<string, BsxWidgetSkinOverride> = {};
    if (o.widgets && typeof o.widgets === "object" && !Array.isArray(o.widgets)) {
      for (const [k, rawOv] of Object.entries(o.widgets as Record<string, unknown>)) {
        if (!k || !rawOv || typeof rawOv !== "object" || Array.isArray(rawOv)) continue;
        const ov = rawOv as Record<string, unknown>;
        const clean: BsxWidgetSkinOverride = {};
        if (ov.hidden === true) clean.hidden = true;
        if (typeof ov.label === "string" && ov.label.length > 0) clean.label = ov.label;
        const acc = optStr(ov.accent);
        if (acc) clean.accent = acc;
        for(const k of ["offset_x","offset_y"] as const) {
          const delta=optNum(ov[k]);
          if(delta && Math.abs(delta)<=16384) clean[k]=delta;
        }
        const wd = optNum(ov.width);
        if (wd !== undefined && wd > 0) clean.width = wd;
        const ht = optNum(ov.height);
        if (ht !== undefined && ht >= 16) clean.height = Math.min(600, ht);
        if (Object.keys(clean).length > 0) widgets[k] = clean;
      }
    }

    const decorations: BsxSkinDecoration[] = [];
    if (Array.isArray(o.decorations)) {
      const usedIds = new Set<string>();
      for (let i = 0; i < o.decorations.length && decorations.length < BSX_SKIN_MAX_DECORATIONS; i++) {
        const parsed = parseSkinDecoration(o.decorations[i], i, usedIds);
        if (parsed) decorations.push(parsed);
      }
    }

    return {
      schema: BSX_SKIN_SCHEMA,
      owner,
      enabled,
      ...(o.player_page === false || (o.player_page && typeof o.player_page === "object")
        ? { player_page: o.player_page as UiDocument | false } : {}),
      window: win,
      style,
      widgets,
      decorations,
    };
  } catch {
    return base;
  }
}

function serializeNineSlice(ns: BsxSkinNineSlice | undefined): BsxSkinNineSlice | undefined {
  if (!ns || !ns.image || !ns.image.trim()) return undefined;
  return {
    image: ns.image.trim(),
    l: Math.max(0, Math.round(ns.l)),
    t: Math.max(0, Math.round(ns.t)),
    r: Math.max(0, Math.round(ns.r)),
    b: Math.max(0, Math.round(ns.b)),
    ...(ns.tint && ns.tint.trim() ? { tint: ns.tint.trim() } : {}),
  };
}

export function serializeSkinJson(skin: BsxUiSkin): string {
  const cleanWidgets: Record<string, BsxWidgetSkinOverride> = {};
  for (const [k, ov] of Object.entries(skin.widgets)) {
    if (!k || !ov) continue;
    const entry: BsxWidgetSkinOverride = {};
    if (ov.hidden) entry.hidden = true;
    if (ov.label && ov.label.length > 0) entry.label = ov.label;
    if (ov.accent && ov.accent.trim().length > 0) entry.accent = ov.accent.trim();
    if (typeof ov.width === "number" && Number.isFinite(ov.width) && ov.width > 0) {
      entry.width = Math.round(ov.width);
    }
    if (typeof ov.height === "number" && Number.isFinite(ov.height) && ov.height >= 16) {
      entry.height = Math.round(Math.min(600, ov.height));
    }
    for(const axis of ["offset_x","offset_y"] as const) {
      const delta=ov[axis];
      if(delta && Number.isFinite(delta)) entry[axis]=Math.round(Math.max(-16384,Math.min(16384,delta)));
    }
    if (Object.keys(entry).length > 0) cleanWidgets[k] = entry;
  }

  const winNs = serializeNineSlice(skin.window.nine_slice);
  const cleanDecos: BsxSkinDecoration[] = [];
  for (const d of (skin.decorations ?? []).slice(0, BSX_SKIN_MAX_DECORATIONS)) {
    if (!d || !d.id || !d.kind) continue;
    const ns = serializeNineSlice(d.nine_slice);
    const outDeco: BsxSkinDecoration = {
      id: d.id,
      kind: d.kind,
      layer: d.layer,
      anchor: d.anchor,
      x: Math.round(d.x),
      y: Math.round(d.y),
      w: Math.max(4, Math.round(d.w)),
      h: Math.max(2, Math.round(d.h)),
      ...(d.image && d.image.trim() ? { image: d.image.trim() } : {}),
      ...(d.fit ? { fit: d.fit } : {}),
      ...(ns ? { nine_slice: ns } : {}),
      ...(d.color && d.color.trim() ? { color: d.color.trim() } : {}),
      ...(d.border_color && d.border_color.trim() ? { border_color: d.border_color.trim() } : {}),
      ...(typeof d.border_width === "number" && Number.isFinite(d.border_width) ? { border_width: Number(d.border_width.toFixed(1)) } : {}),
      ...(typeof d.radius === "number" && Number.isFinite(d.radius) ? { radius: Math.round(d.radius) } : {}),
      ...(typeof d.opacity === "number" && Number.isFinite(d.opacity) ? { opacity: Number(Math.max(0, Math.min(1, d.opacity)).toFixed(2)) } : {}),
      ...(d.text && d.text.length > 0 ? { text: d.text } : {}),
      ...(typeof d.font_size === "number" && Number.isFinite(d.font_size) ? { font_size: Math.round(d.font_size) } : {}),
      ...(d.visible_in_gameplay === false ? { visible_in_gameplay: false } : {}),
      ...(d.visible_in_menu === false ? { visible_in_menu: false } : {}),
    };
    cleanDecos.push(outDeco);
  }

  const out: Record<string, unknown> = {
    schema: BSX_SKIN_SCHEMA,
    owner: cleanSkinOwner(skin.owner),
    enabled: skin.enabled,
    player_page: skin.player_page,
    window: {
      mode: skin.window.mode,
      ...(skin.window.section_min_width !== undefined ? { section_min_width: skin.window.section_min_width } : {}),
      ...(skin.window.show_hub_title !== undefined ? { show_hub_title: skin.window.show_hub_title } : {}),
      ...(skin.window.show_brand !== undefined ? { show_brand: skin.window.show_brand } : {}),
      ...(skin.window.show_banner !== undefined ? { show_banner: skin.window.show_banner } : {}),
      ...(skin.window.place_hub !== undefined ? { place_hub: skin.window.place_hub } : {}),
      ...(skin.window.placement_scale !== undefined ? { placement_scale: skin.window.placement_scale } : {}),
      ...(skin.window.hub_title !== undefined ? { hub_title: skin.window.hub_title } : {}),
      ...(skin.window.wordmark !== undefined ? { wordmark: skin.window.wordmark } : {}),
      ...(skin.window.heading ? { heading: skin.window.heading } : {}),
      ...(skin.window.subtitle ? { subtitle: skin.window.subtitle } : {}),
      ...(skin.window.emblem ? { emblem: skin.window.emblem } : {}),
      ...(skin.window.x !== undefined ? { x: Math.round(skin.window.x) } : {}),
      ...(skin.window.y !== undefined ? { y: Math.round(skin.window.y) } : {}),
      ...(skin.window.w !== undefined && skin.window.w > 0 ? { w: Math.round(skin.window.w) } : {}),
      ...(skin.window.h !== undefined && skin.window.h > 0 ? { h: Math.round(skin.window.h) } : {}),
      ...(skin.window.alpha !== undefined ? { alpha: Number(skin.window.alpha.toFixed(2)) } : {}),
      ...(skin.window.no_title_bar ? { no_title_bar: true } : {}),
      ...(skin.window.resizable !== undefined ? { resizable: skin.window.resizable } : {}),
      ...(skin.window.bg_image && skin.window.bg_image.trim() ? { bg_image: skin.window.bg_image.trim() } : {}),
      ...(skin.window.bg_fit ? { bg_fit: skin.window.bg_fit } : {}),
      ...(skin.window.bg_opacity !== undefined ? { bg_opacity: Number(Math.max(0, Math.min(1, skin.window.bg_opacity)).toFixed(2)) } : {}),
      ...(skin.window.bg_tint && skin.window.bg_tint.trim() ? { bg_tint: skin.window.bg_tint.trim() } : {}),
      ...(winNs ? { nine_slice: winNs } : {}),
      ...(skin.window.header_image && skin.window.header_image.trim() ? { header_image: skin.window.header_image.trim() } : {}),
      ...(skin.window.header_height !== undefined ? { header_height: Math.max(16, Math.min(160, Math.round(skin.window.header_height))) } : {}),
      ...(skin.window.replace_default_ui ? { replace_default_ui: true } : {}),
    },
    style: { ...skin.style },
    widgets: cleanWidgets,
  };
  if (cleanDecos.length > 0) {
    out.decorations = cleanDecos;
  }
  return JSON.stringify(out, null, 2) + "\n";
}

export function resolveSkinStyle(skin: BsxUiSkin, panelTheme?: Record<string, unknown>): Required<BsxSkinStyle> {
  const base: Required<BsxSkinStyle> = { ...DEFAULT_SKIN_STYLE };
  if (panelTheme && !skin.enabled) {
    const colorSlots = [
      "window_bg",
      "child_bg",
      "frame_bg",
      "header",
      "border",
      "text",
      "text_muted",
      "accent",
      "title_bg",
      "check_mark",
      "slider_grab",
      "tab",
    ] as const;
    for (const k of colorSlots) {
      const v = panelTheme[k];
      if (typeof v === "string" && v.trim()) base[k] = v.trim();
    }
    return base;
  }
  if (!skin.enabled) return base;
  return {
    window_bg: skin.style.window_bg || base.window_bg,
    child_bg: skin.style.child_bg || base.child_bg,
    frame_bg: skin.style.frame_bg || base.frame_bg,
    header: skin.style.header || base.header,
    border: skin.style.border || base.border,
    text: skin.style.text || base.text,
    text_muted: skin.style.text_muted || base.text_muted,
    accent: skin.style.accent || base.accent,
    title_bg: skin.style.title_bg || base.title_bg,
    check_mark: skin.style.check_mark || skin.style.accent || base.check_mark,
    slider_grab: skin.style.slider_grab || skin.style.accent || base.slider_grab,
    tab: skin.style.tab || base.tab,
    radius: skin.style.radius ?? base.radius,
    border_width: skin.style.border_width ?? base.border_width,
    padding_x: skin.style.padding_x ?? base.padding_x,
    padding_y: skin.style.padding_y ?? base.padding_y,
    spacing_x: skin.style.spacing_x ?? base.spacing_x,
    spacing_y: skin.style.spacing_y ?? base.spacing_y,
    row_divider_opacity: skin.style.row_divider_opacity ?? base.row_divider_opacity,
    frame_padding_x: skin.style.frame_padding_x ?? base.frame_padding_x,
    frame_padding_y: skin.style.frame_padding_y ?? base.frame_padding_y,
    font_scale: skin.style.font_scale ?? base.font_scale,
  };
}

// ---------- Flat ImGui Widget Stream -> Structured Preview & Control Tree ----------

export type ParsedNode =
  | {
      type: "leaf";
      widget: UiWidgetSnapshot;
      nextWidth?: number;
      tooltip?: string;
      indentPx: number;
    }
  | {
      type: "inline_row";
      id: string;
      items: Array<{ widget: UiWidgetSnapshot; nextWidth?: number; tooltip?: string }>;
      indentPx: number;
    }
  | {
      type: "section";
      widget: UiWidgetSnapshot;
      defaultOpen: boolean;
      children: ParsedNode[];
      indentPx: number;
    }
  | {
      type: "tree";
      widget: UiWidgetSnapshot;
      defaultOpen: boolean;
      children: ParsedNode[];
      indentPx: number;
    }
  | {
      type: "tab_bar";
      widget: UiWidgetSnapshot;
      tabs: Array<{ widget: UiWidgetSnapshot; children: ParsedNode[] }>;
      indentPx: number;
    }
  | {
      type: "child";
      widget: UiWidgetSnapshot;
      height: number;
      bordered: boolean;
      children: ParsedNode[];
      indentPx: number;
    }
  | {
      type: "disabled";
      widget: UiWidgetSnapshot;
      disabled: boolean;
      children: ParsedNode[];
      indentPx: number;
    }
  | {
      type: "form";
      widget: UiWidgetSnapshot;
      labelWidth: number;
      rows: Array<{ widget: UiWidgetSnapshot; label: string; children: ParsedNode[] }>;
      indentPx: number;
    }
  | {
      type: "table";
      widget: UiWidgetSnapshot;
      columns: number;
      headers: string[];
      rows: Array<Array<{ text?: string; children: ParsedNode[] }>>;
      indentPx: number;
    };

export interface ControlTreeRow {
  panelId: number;
  panelTitle: string;
  widget: UiWidgetSnapshot;
  depth: number;
  isContainer: boolean;
  displayLabel: string;
}

const SKIP_CONTROL_KINDS = new Set([
  "end_section",
  "end_tab",
  "end_tab_bar",
  "end_tree",
  "end_child",
  "end_table",
  "end_disabled",
  "end_form",
  "same_line",
  "set_next_width",
  "push_style_color",
  "pop_style_color",
  "indent",
  "unindent",
  "hud_config",
]);

const CONTAINER_START_KINDS = new Set([
  "section",
  "begin_tab_bar",
  "tab",
  "tree",
  "begin_child",
  "begin_table",
  "begin_form",
  "begin_disabled",
]);

/** Builds the flat indented tree shown in the Left Pane ("Mod Controls"). */
export function buildControlTreeRows(panels: UiPanelSnapshot[]): ControlTreeRow[] {
  const rows: ControlTreeRow[] = [];
  for (const panel of panels) {
    let depth = 0;
    for (const w of panel.widgets) {
      const k = w.kind_name;
      if (
        k === "end_section" ||
        k === "end_tab" ||
        k === "end_tab_bar" ||
        k === "end_tree" ||
        k === "end_child" ||
        k === "end_table" ||
        k === "end_disabled" ||
        k === "end_form"
      ) {
        depth = Math.max(0, depth - 1);
        continue;
      }
      if (SKIP_CONTROL_KINDS.has(k) || k === "tooltip" || k === "spacing" || k === "table_row") {
        continue;
      }
      const clean = stripImGuiId(w.label).trim();
      const displayLabel =
        clean ||
        (w.text_value && w.text_value.trim()) ||
        (k === "separator" ? "Separator" : k.replace(/_/g, " "));
      const isContainer = CONTAINER_START_KINDS.has(k);
      rows.push({
        panelId: panel.panel_id,
        panelTitle: panel.title,
        widget: w,
        depth,
        isContainer,
        displayLabel,
      });
      if (isContainer) depth += 1;
    }
  }
  return rows;
}

/** Parses a panel's flat ImGui retained widget stream into structured nested layout nodes for 1:1 preview. */
export function parsePanelLayout(widgets: UiWidgetSnapshot[]): ParsedNode[] {
  type Frame =
    | { kind: "root"; children: ParsedNode[] }
    | { kind: "section"; node: Extract<ParsedNode, { type: "section" }> }
    | { kind: "tree"; node: Extract<ParsedNode, { type: "tree" }> }
    | { kind: "tab_bar"; node: Extract<ParsedNode, { type: "tab_bar" }> }
    | { kind: "tab"; tab: { widget: UiWidgetSnapshot; children: ParsedNode[] } }
    | { kind: "child"; node: Extract<ParsedNode, { type: "child" }> }
    | { kind: "disabled"; node: Extract<ParsedNode, { type: "disabled" }> }
    | { kind: "form"; node: Extract<ParsedNode, { type: "form" }> }
    | { kind: "table"; node: Extract<ParsedNode, { type: "table" }> };

  const root: ParsedNode[] = [];
  const stack: Frame[] = [{ kind: "root", children: root }];
  let indentPx = 0;
  let pendingSameLine = false;
  let pendingNextWidth: number | undefined = undefined;

  function activeChildren(): ParsedNode[] {
    for (let i = stack.length - 1; i >= 0; i--) {
      const f = stack[i];
      if (f.kind === "root") return f.children;
      if (f.kind === "section" || f.kind === "tree" || f.kind === "child" || f.kind === "disabled") {
        return f.node.children;
      }
      if (f.kind === "tab") return f.tab.children;
      if (f.kind === "form") {
        const rows = f.node.rows;
        if (rows.length > 0) return rows[rows.length - 1].children;
      }
      if (f.kind === "table") {
        const rows = f.node.rows;
        if (rows.length > 0) {
          const row = rows[rows.length - 1];
          if (row.length > 0) return row[row.length - 1].children;
        }
      }
    }
    return root;
  }

  function pushNode(node: ParsedNode) {
    activeChildren().push(node);
  }

  function unwindKind(target: Frame["kind"]) {
    for (let i = stack.length - 1; i >= 1; i--) {
      if (stack[i].kind === target) {
        stack.length = i;
        return;
      }
    }
  }

  for (let i = 0; i < widgets.length; i++) {
    const w = widgets[i];
    const k = w.kind_name;

    if (k === "hud_config" || k === "push_style_color" || k === "pop_style_color") {
      continue;
    }
    if (k === "indent") {
      indentPx += w.float_value && w.float_value > 0 ? Math.min(48, w.float_value) : 14;
      continue;
    }
    if (k === "unindent") {
      indentPx = Math.max(0, indentPx - (w.float_value && w.float_value > 0 ? w.float_value : 14));
      continue;
    }
    if (k === "set_next_width") {
      pendingNextWidth = w.float_value;
      continue;
    }
    if (k === "same_line") {
      pendingSameLine = true;
      continue;
    }
    if (k === "tooltip") {
      const list = activeChildren();
      const prev = list[list.length - 1];
      const tip = stripImGuiId(w.label);
      if (prev && tip) {
        if (prev.type === "leaf") prev.tooltip = tip;
        else if (prev.type === "inline_row" && prev.items.length > 0) {
          prev.items[prev.items.length - 1].tooltip = tip;
        }
      }
      continue;
    }

    // Container starts & ends
    if (k === "section") {
      pendingSameLine = false;
      pendingNextWidth = undefined;
      if (stack[stack.length - 1]?.kind === "section") stack.pop();
      const node: Extract<ParsedNode, { type: "section" }> = {
        type: "section",
        widget: w,
        defaultOpen: w.bool_value !== false,
        children: [],
        indentPx,
      };
      pushNode(node);
      stack.push({ kind: "section", node });
      continue;
    }
    if (k === "end_section") {
      pendingSameLine = false;
      unwindKind("section");
      continue;
    }
    if (k === "tree") {
      pendingSameLine = false;
      pendingNextWidth = undefined;
      const node: Extract<ParsedNode, { type: "tree" }> = {
        type: "tree",
        widget: w,
        defaultOpen: w.bool_value === true,
        children: [],
        indentPx,
      };
      pushNode(node);
      stack.push({ kind: "tree", node });
      continue;
    }
    if (k === "end_tree") {
      pendingSameLine = false;
      unwindKind("tree");
      continue;
    }
    if (k === "begin_tab_bar") {
      pendingSameLine = false;
      pendingNextWidth = undefined;
      const node: Extract<ParsedNode, { type: "tab_bar" }> = {
        type: "tab_bar",
        widget: w,
        tabs: [],
        indentPx,
      };
      pushNode(node);
      stack.push({ kind: "tab_bar", node });
      continue;
    }
    if (k === "tab") {
      pendingSameLine = false;
      pendingNextWidth = undefined;
      // Close any open tab inside the active tab_bar
      for (let s = stack.length - 1; s >= 1; s--) {
        if (stack[s].kind === "tab_bar") break;
        if (stack[s].kind === "tab") {
          stack.length = s;
          break;
        }
      }
      const top = stack[stack.length - 1];
      if (top && top.kind === "tab_bar") {
        const tab = { widget: w, children: [] as ParsedNode[] };
        top.node.tabs.push(tab);
        stack.push({ kind: "tab", tab });
      }
      continue;
    }
    if (k === "end_tab") {
      pendingSameLine = false;
      unwindKind("tab");
      continue;
    }
    if (k === "end_tab_bar") {
      pendingSameLine = false;
      unwindKind("tab_bar");
      continue;
    }
    if (k === "begin_child") {
      pendingSameLine = false;
      pendingNextWidth = undefined;
      const node: Extract<ParsedNode, { type: "child" }> = {
        type: "child",
        widget: w,
        height: w.float_value && w.float_value > 0 ? w.float_value : 140,
        bordered: w.bool_value !== false,
        children: [],
        indentPx,
      };
      pushNode(node);
      stack.push({ kind: "child", node });
      continue;
    }
    if (k === "end_child") {
      pendingSameLine = false;
      unwindKind("child");
      continue;
    }
    if (k === "begin_disabled") {
      pendingSameLine = false;
      const node: Extract<ParsedNode, { type: "disabled" }> = {
        type: "disabled",
        widget: w,
        disabled: w.bool_value !== false,
        children: [],
        indentPx,
      };
      pushNode(node);
      stack.push({ kind: "disabled", node });
      continue;
    }
    if (k === "end_disabled") {
      pendingSameLine = false;
      unwindKind("disabled");
      continue;
    }
    if (k === "begin_form") {
      pendingSameLine = false;
      pendingNextWidth = undefined;
      const node: Extract<ParsedNode, { type: "form" }> = {
        type: "form",
        widget: w,
        labelWidth: w.float_value && w.float_value > 0 ? w.float_value : 132,
        rows: [],
        indentPx,
      };
      pushNode(node);
      stack.push({ kind: "form", node });
      continue;
    }
    if (k === "form_row") {
      pendingSameLine = false;
      pendingNextWidth = undefined;
      for (let s = stack.length - 1; s >= 1; s--) {
        const f = stack[s];
        if (f.kind === "form") {
          f.node.rows.push({ widget: w, label: stripImGuiId(w.label), children: [] });
          break;
        }
      }
      continue;
    }
    if (k === "end_form") {
      pendingSameLine = false;
      unwindKind("form");
      continue;
    }
    if (k === "begin_table") {
      pendingSameLine = false;
      pendingNextWidth = undefined;
      const cols = Math.max(1, Math.min(8, w.int_value ?? (w.items?.length || 2)));
      const node: Extract<ParsedNode, { type: "table" }> = {
        type: "table",
        widget: w,
        columns: cols,
        headers: w.items ?? [],
        rows: [],
        indentPx,
      };
      pushNode(node);
      stack.push({ kind: "table", node });
      continue;
    }
    if (k === "table_row") {
      pendingSameLine = false;
      for (let s = stack.length - 1; s >= 1; s--) {
        const f = stack[s];
        if (f.kind === "table") {
          f.node.rows.push([]);
          break;
        }
      }
      continue;
    }
    if (k === "table_cell") {
      pendingSameLine = false;
      for (let s = stack.length - 1; s >= 1; s--) {
        const f = stack[s];
        if (f.kind === "table") {
          if (f.node.rows.length === 0) f.node.rows.push([]);
          const row = f.node.rows[f.node.rows.length - 1];
          row.push({ text: stripImGuiId(w.label) || undefined, children: [] });
          break;
        }
      }
      continue;
    }
    if (k === "end_table") {
      pendingSameLine = false;
      unwindKind("table");
      continue;
    }

    // Leaf widget (possibly grouped onto the previous item via same_line)
    const widthVal = pendingNextWidth;
    pendingNextWidth = undefined;

    if (pendingSameLine) {
      pendingSameLine = false;
      const list = activeChildren();
      const prev = list[list.length - 1];
      if (prev && prev.type === "leaf") {
        list[list.length - 1] = {
          type: "inline_row",
          id: `row_${prev.widget.widget_id}`,
          items: [
            { widget: prev.widget, nextWidth: prev.nextWidth, tooltip: prev.tooltip },
            { widget: w, nextWidth: widthVal },
          ],
          indentPx: prev.indentPx,
        };
        continue;
      }
      if (prev && prev.type === "inline_row") {
        prev.items.push({ widget: w, nextWidth: widthVal });
        continue;
      }
    }

    pushNode({
      type: "leaf",
      widget: w,
      nextWidth: widthVal,
      indentPx,
    });
  }

  return root;
}
