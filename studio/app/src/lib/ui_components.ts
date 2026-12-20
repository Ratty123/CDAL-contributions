// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
import styleFields from "../../../../bsx/overlay/layouts/style_fields.json";
import builtins from "../../../../bsx/overlay/layouts/components.json";
import { api } from "./api";
import { cloneDoc, cloneNodeWithFreshIds, defaultUiTheme, type UiTheme, type UiNode } from "./ui_schema";

export interface Part {
  key:string;
  title:string;
  group:string;
  node:UiNode;
  owner?:string;
}

export const library = builtins as Part[];
const libraryKey = "cdal.ui.components.v1";
export function savedParts():Part[] {
  try {
    const rows = JSON.parse(localStorage.getItem(libraryKey) ?? "[]");
    return Array.isArray(rows) ? rows.filter(r=>r?.node?.kind && r.key && typeof r.title==="string") : [];
  } catch { return []; }
}
export function storeParts(parts:Part[]) {
  localStorage.setItem(libraryKey,JSON.stringify(parts));
}
export function instantiate(part:Part, used:Set<string>, owner:string):UiNode {
  const instance=cloneNodeWithFreshIds(part.node,used);
  function rekey(src:UiNode, n:UiNode) {
    // Preserve user bindings across copies. Built-in parts start with their
    // own values. Never carry another script's action references into a mod.
    if (!part.owner) {
      if (src.bind) n.bind=n.id;
      if (src.bind_x) n.bind_x=n.id+"_x";
      if (src.bind_y) n.bind_y=n.id+"_y";
      if (src.action) n.action=n.id;
    }
    if (part.owner && owner!==part.owner) {
      delete n.bind_widget;
      delete n.bind_widget_x;
      delete n.bind_widget_y;
      delete n.action_widget;
      n.items?.forEach(item=>delete item.action_widget);
    }
    n.children?.forEach((ch,i)=>rekey(src.children![i],ch));
  }
  rekey(part.node,instance);
  delete instance.hidden;
  delete instance.locked;
  instance.layer_name=part.title;
  return instance;
}

// Only compatible controls share a value contract. A new face must never
// substitute the example's state path, range, label or event handlers.
export function styleCompatible(target:UiNode, sample:UiNode) {
  const numeric=(n:UiNode)=>n.kind==="slider"||n.kind==="ring";
  const flag=(n:UiNode)=>n.kind==="toggle"||n.kind==="checkbox";
  return (numeric(target)&&numeric(sample)) || (flag(target)&&flag(sample)) ||
    (target.kind===sample.kind && (["chart","icon","button","shape"].includes(sample.kind)));
}

// Shared by Companion and the ui_restyle MCP operation.
const appearance=styleFields.paint as (keyof UiNode)[];
const geometry=styleFields.shape as (keyof UiNode)[];
const preserve=styleFields.preserve as ("pos_x"|"pos_y"|"width"|"height"|"min_width"|"min_height"|"margin"|"gap"|"columns")[];

export function applyAppearance(node:UiNode, source:UiNode, replace=false) {
  if(replace && !styleCompatible(node,source)) return;
  const sample=cloneDoc(source);
  const old=node.style;
  node.style={...sample.style};
  for (const k of preserve)
    if (old?.[k]!==undefined) node.style[k]=old[k];
  if (!replace && node.kind!==sample.kind) return;
  function take(k:keyof UiNode) {
    if(k in sample) Object.assign(node,{[k]:sample[k]});
    else delete node[k];
  }
  for(const k of appearance) {
    // An image's pixels are its content, not a style.
    if(k==="src" && node.kind!=="ring" && node.kind!=="slider" && node.kind!=="button") continue;
    take(k);
  }
  if(!replace) return;
  const oldKind=node.kind;
  node.kind=sample.kind;
  const rotate=!!sample.slider_vertical!==!!node.slider_vertical;
  const resized=rotate || (oldKind!==node.kind && node.kind!=="toggle");
  if(resized) {
    take("w"); take("h");
    delete node.style.width; delete node.style.height;
  }
  if(node.kind==="chart") {
    for(const k of styleFields.chart) take(k as keyof UiNode);
  } else if (node.kind==="icon") {
    take("icon");
  } else if(node.kind==="shape") {
    for(const k of geometry) take(k);
    const sx=(node.w??sample.w??1)/(sample.w||1), sy=(node.h??sample.h??1)/(sample.h||1);
    if(node.radius) node.radius*=Math.min(sx,sy);
    if(node.points) node.points=node.points.map(p=>Array.isArray(p)?[p[0]*sx,p[1]*sy]:[p.x*sx,p.y*sy]);
  } else if(node.kind==="slider"||node.kind==="ring") {
    for(const k of styleFields.meter) take(k as keyof UiNode);
    if(resized) take("radius");
    if(node.kind==="slider" || oldKind!=="ring") take("dial");
  }
}

// One native render supplies every thumbnail. No second implementation of a
// component in CSS, and no executable spawned per card or on each keystroke.
let atlas:{key:string,src:Promise<string>}|undefined;
export const columns=4, rows=Math.ceil(library.length/columns);

// Local art, fonts and effects do not belong in the catalogue. Limit the
// cache key to colors so moving a layer never requests a new atlas.
export function previewPalette(t:UiTheme) {
  const {bg,surface,text,text_muted,accent,accent_secondary,border}=t;
  return {bg,surface,text,text_muted,accent,accent_secondary,border};
}
export function partsPreview(colors:ReturnType<typeof previewPalette>) {
  const key=JSON.stringify(colors);
  if (atlas?.key===key) return atlas.src;
  const cw=240, ch=140, width=columns*cw, height=rows*ch;
  const document={
    schema:"bsx.ui/1",id:"catalog",title:"Components",
    theme:{...defaultUiTheme(),...colors,padding:0,radius:8,border_width:0,shadow_size:0},
    surfaces:[{id:"parts",kind:"card",anchor:"top_left",x:0,y:0,w:width,h:height,
      interactive:true,show_title_bar:false,style:{padding:0,radius:0,border_width:0,top_rule:false},
      children:library.map(({node},i)=>({...cloneDoc(node),floating:true,
        x:cw*(i%columns)+(cw-(node.w??cw))/2,y:ch*Math.floor(i/columns)+(ch-(node.h??ch))/2}))}],
  };
  const src=api.bsxOverlayRenderSnapshot({owner:"catalog",mode:"custom",width,height,ui_scale:100,
    custom_ui_json:JSON.stringify(document),panels_json:'{"ok":true,"panels":[]}'})
    .then(r=>{
      if(!r.ok||!r.png_data_url)throw new Error(r.error??"Component preview unavailable");
      return r.png_data_url;
    }).catch(()=>{if(atlas?.src===src)atlas=undefined;return "";});
  atlas={key,src};
  return src;
}
