// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
import palettes from "../../../../bsx/overlay/layouts/palettes.json";
import legacyPaints from "../../../../bsx/overlay/layouts/legacy_paints.json";
import type { UiDocument, UiNode, UiSurface, UiTheme } from "./ui_schema";

const colors = ["bg","surface","text","text_muted","accent","accent_secondary","border"] as const;
// An older ui.json can omit its palette and any subset of the geometry.
// Use exactly the native file defaults, including names used by older mods.
export function filePalette(value?:unknown) {
  const id=typeof value==="string"?value.trim().toLowerCase().replace(/[ -]/g,"_"):"";
  return palettes.find(p=>p.id===id || (p.aliases as string[]).includes(id))
    ?? palettes.find(p=>p.id==="crimson_dark")!;
}

export const UI_THEME_PRESETS = palettes.filter(p=>!("legacy" in p && p.legacy)).map(p => ({
  ...p, swatches:[p.theme.surface,p.theme.border,p.theme.text_muted,p.theme.accent],
}));
export type UiThemePreset = typeof UI_THEME_PRESETS[number];

export function getThemePreset(id: string) {
  return UI_THEME_PRESETS.find(p=>p.id===id) ?? UI_THEME_PRESETS[0];
}

// Show "Custom colors" for one-off palettes. The author can then choose
// the base preset again, even if its name was already stored in the file.
export function activePalette(t:UiTheme) {
  if (!t) return filePalette().id;
  const base=filePalette(t.preset);
  const match=UI_THEME_PRESETS.find(p=>p.id===base.id);
  return match && !t.bg_gradient_end && colors.every(k=>match.theme[k]===(t[k]??base.theme[k])) ? match.id : "";
}

export function paletteChanged(a:UiTheme,b:UiTheme) {
  return a.preset!==b.preset || a.bg_gradient_end!==b.bg_gradient_end || colors.some(k=>a[k]!==b[k]);
}

export const paintRoles = {
  $accent:"Accent", $accent_secondary:"Secondary accent", $on_accent:"On accent",
  $bg:"Background", $surface:"Surface", $border:"Border",
  $control:"Control", $hover:"Hover", $pressed:"Pressed", $track:"Track",
  $text:"Text", $text_muted:"Muted text", $on_text:"On text",
};
export type PaintRole = keyof typeof paintRoles;
export function isPaintRole(v:string|undefined):v is PaintRole {
  return !!v && Object.hasOwn(paintRoles,v);
}

function rgb(hex:string) {
  return [1,3,5].map(i=>parseInt(hex.slice(i,i+2),16)||0);
}

// Swatches only. All painted pixels, including Preview, come from BSX.
export function paintHex(v:string|undefined, t:UiTheme):string|undefined {
  if (!isPaintRole(v)) return v;
  if (v==="$on_accent" || v==="$on_text") {
    const [r,g,b] = rgb(v==="$on_accent" ? t.accent : t.text)
      .map(x=>x/255).map(x=>x<=.04045 ? x/12.92 : ((x+.055)/1.055)**2.4);
    return .2126*r + .7152*g + .0722*b > .18 ? "#040506FF" : "#FFFFFFFF";
  }
  if (v==="$control" || v==="$hover" || v==="$pressed" || v==="$track") {
    // Shared with BSX custom_ui_schema.hpp. Move towards the theme's text
    // so the same roles darken light controls and lift dark ones.
    const k = {$control:.16,$hover:.23,$pressed:.29,$track:.24}[v];
    const text=rgb(t.text);
    return "#"+rgb(t.surface).map((x,i)=>Math.round(x+(text[i]-x)*k)
      .toString(16).padStart(2,"0")).join("").toUpperCase()+"FF";
  }
  return t[v.slice(1) as typeof colors[number]] ?? t.accent;
}

interface LegacyPaint {
  ids:string[];
  field:string;
  old:string;
  link:string|null;
}

// Only the first color change on an older starter opts it into links.
// Check all three of surface id, layer id and the shipped color at that
// exact property. Artwork and hand edits do not participate.
export function linkLegacyPaints(doc:UiDocument) {
  for (const surface of doc.surfaces) {
    if (!Object.hasOwn(legacyPaints,surface.id)) continue;
    const rules:LegacyPaint[] = legacyPaints[surface.id as keyof typeof legacyPaints];
    const nodes=new Map<string,UiNode|UiSurface>();
    function visit(n:UiNode|UiSurface) {
      nodes.set(n.id,n);
      n.children?.forEach(visit);
    }
    visit(surface);
    const changes:{fields:Record<string,unknown>,key:string,link:string|null}[]=[];
    let linked=false;
    for (const {ids,field,old,link} of rules) for (const id of ids) {
      const n=nodes.get(id);
      const fields=(field.startsWith("style.") ? n?.style : n) as Record<string,unknown>|undefined;
      const key=field.replace(/^style\./,"");
      const value=fields?.[key];
      if (!fields || typeof value!=="string") continue;
      if (isPaintRole(value)) linked=true;
      if (value.toUpperCase()===old) changes.push({fields,key,link});
    }
    if (!linked) for (const {fields,key,link} of changes) {
      if (link) fields[key]=link;
      else delete fields[key];
    }
  }
}

export function applyThemePreset(doc:UiDocument, id:string):UiDocument {
  const next=JSON.parse(JSON.stringify(doc)) as UiDocument;
  linkLegacyPaints(next);
  const preset=getThemePreset(id);
  // A palette switch must never reflow a design or replace typography,
  // offsets, edge treatment, nine-slice artwork or control bindings.
  next.theme={...filePalette(next.theme?.preset).theme,...next.theme,preset:preset.id};
  delete next.theme.bg_gradient_end;
  for (const key of colors) next.theme[key]=preset.theme[key];
  return next;
}
