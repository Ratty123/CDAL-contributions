// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Geometry is measured in the shared renderer. Document fields stay in logical units.
import type { PreviewHit } from "./api";
import {
  cloneDoc, collectAllIds, findNodeInSurface, findSurface, uniqueUiId,
  type NodeLocation, type UiDocument, type UiNode, type UiSurface,
} from "./ui_schema";

export type Rect = PreviewHit["rect"];
export type Measurements = { items: PreviewHit[]; scale: number; width: number; height: number };
export type Axis = "left" | "hcenter" | "right" | "top" | "vcenter" | "bottom" | "spaceX" | "spaceY";
export type Place = { surface: string; x: number; y: number };

export function layerTitle(n: UiNode): string {
  return n.layer_name || n.title || n.label || n.text || n.id.replaceAll("_", " ");
}

export function isLocked(s: UiSurface, id: string): boolean {
  let loc = findNodeInSurface(s, id);
  while (loc) {
    if (loc.node.locked) return true;
    loc = loc.parent && findNodeInSurface(s, loc.parent.id);
  }
  return false;
}

export function topLayers(s: UiSurface, ids: string[]): NodeLocation[] {
  const keys = new Set(ids);
  const out: NodeLocation[] = [];
  function walk(nodes: UiNode[], parent: UiNode | null) {
    nodes.forEach((node, index) => {
      if (node.locked) return;
      if (keys.has(node.id)) out.push({surface:s, node, parent, index, list:nodes});
      else if (node.children) walk(node.children, node);
    });
  }
  walk(s.children, null);
  return out;
}

export function layerRect(m: Measurements, surface: string, id: string): Rect | undefined {
  const hit = m.items.find(h => h.id === id && h.parent === surface);
  return hit?.full ?? hit?.rect;
}

export const hasFreePosition = ({node, parent}: NodeLocation) =>
  parent?.kind === "stack" || (!parent && !!node.floating);

export function position(loc: NodeLocation): [number, number] {
  const n = loc.node;
  return hasFreePosition(loc)
    ? [(loc.parent ? n.style?.pos_x : undefined) ?? n.x ?? 0, (loc.parent ? n.style?.pos_y : undefined) ?? n.y ?? 0]
    : [n.offset_x ?? 0, n.offset_y ?? 0];
}

export function placeLayer(n: UiNode, x: number, y: number, root: boolean) {
  n.x = x;
  n.y = y;
  if (root) n.floating = true;
  else delete n.floating;
  delete n.offset_x;
  delete n.offset_y;
  if (n.style) {
    delete n.style.pos_x;
    delete n.style.pos_y;
  }
}

export function translate(loc: NodeLocation, dx: number, dy: number) {
  const [x,y] = position(loc);
  const clamp = (v:number) => Math.min(8192, Math.max(-8192, v));
  if (hasFreePosition(loc)) {
    const n = loc.node;
    n.x = clamp(x+dx);
    n.y = clamp(y+dy);
    if (n.style) {
      delete n.style.pos_x;
      delete n.style.pos_y;
    }
  } else {
    loc.node.offset_x = clamp(x+dx);
    loc.node.offset_y = clamp(y+dy);
  }
}

export function resizeLayer(n: UiNode, rect: Rect, scale: number, dx:number, dy:number) {
  const oldW = n.w ?? n.style?.width ?? rect[2]/scale;
  const oldH = n.h ?? n.style?.height ?? rect[3]/scale;
  const w = Math.max(1, Math.min(8192, Math.round(oldW + dx)));
  const h = Math.max(1, Math.min(8192, Math.round(oldH + dy)));
  if (n.kind === "ring" || n.kind === "radial_menu") {
    const d = Math.abs(dx) > Math.abs(dy) ? dx : dy;
    const field = n.kind === "ring" ? "radius" : "outer_radius";
    const radius = Math.max(12, Math.min(1024, Math.round((n[field] ?? (n.kind === "ring" ? 48 : 100)) + d/2)));
    n[field] = radius;
    const side = Math.round(rect[2]/scale + d);
    if (n.w) n.w = Math.max(1,side);
    if (n.h) n.h = Math.max(1,side);
    return;
  }
  if (n.kind === "shape") {
    const sx = w / Math.max(1,oldW), sy = h / Math.max(1,oldH);
    if (n.points) n.points = n.points.map(p => Array.isArray(p)
      ? [p[0]*sx,p[1]*sy] : {x:p.x*sx,y:p.y*sy});
    if (n.radius && (n.shape_kind === "circle" || n.shape_kind === "arc"))
      n.radius = Math.max(1, n.radius * Math.min(sx,sy));
  }
  if (dx) n.w = w;
  if (dy) n.h = h;
  if (n.style) {
    if (dx && n.style.width !== undefined) n.style.width = w;
    if (dy && n.style.height !== undefined) n.style.height = h;
  }
}

export function transform(doc:UiDocument, hit:PreviewHit, ids:string[], resize:boolean, mx:number, my:number, scale:number, edge="se"):UiDocument {
  const next = cloneDoc(doc);
  const surface = findSurface(next,hit.kind === "surface" ? hit.id : hit.parent);
  if (!surface) return doc;
  const x = Math.round(mx/scale), y = Math.round(my/scale);
  if (hit.kind === "surface") {
    const s = surface;
    if (!resize) {
      s.x += x;
      s.y += y;
    } else {
      const w = s.w_pct ? hit.rect[2]/scale : s.w;
      const h = s.h_pct || !s.h ? hit.rect[3]/scale : s.h;
      if (x) {
        s.w = Math.max(1,Math.min(8192,Math.round(w+x)));
        delete s.w_pct;
        s.x += Math.round((s.w-w)*((s.anchor.endsWith("right") ? 1 : s.anchor.endsWith("left") ? 0 : .5) - (edge.includes("w")?1:0)));
      }
      if (y) {
        s.h = Math.max(1,Math.min(8192,Math.round(h+y)));
        delete s.h_pct;
        s.y += Math.round((s.h-h)*((s.anchor.startsWith("bottom") ? 1 : s.anchor.startsWith("top") ? 0 : .5) - (edge.includes("n")?1:0)));
      }
    }
  } else if (resize) {
    const loc = findNodeInSurface(surface,hit.id);
    if (!loc || isLocked(surface, hit.id)) return doc;
    const box=hit.full ?? hit.rect;
    const w=loc.node.w??loc.node.style?.width??box[2]/scale;
    const h=loc.node.h??loc.node.style?.height??box[3]/scale;
    resizeLayer(loc.node, box, scale, x, y);
    const left=edge.includes("w"), top=edge.includes("n");
    if (left || top) translate(loc,left?w-(loc.node.w??(w+x)):0,top?h-(loc.node.h??(h+y)):0);
  } else {
    const moving = topLayers(surface, ids.includes(hit.id) ? ids : [hit.id]);
    if (!moving.length || (!x && !y)) return doc;
    for (const loc of moving) translate(loc,x,y);
  }
  return next;
}

export function alignLayers(s:UiSurface, ids:string[], op:Axis, m:Measurements) {
  const rows = topLayers(s, ids).map(loc => ({loc, rect:layerRect(m,s.id,loc.node.id)}));
  if (rows.length === 0 || !rows.every(r=>!!r.rect)) return;
  const a = op === "left" || op === "right" || op === "hcenter" || op === "spaceX" ? 0 : 1;
  const spacing = op === "spaceX" || op === "spaceY";
  const rects = rows.map(r=>r.rect!);
  const roots = rows.length > 1 ? rects : [layerRect(m,s.id,"")];
  if (!roots[0]) return;
  const min = Math.min(...roots.map(r=>r![a]));
  const max = Math.max(...roots.map(r=>r![a]+r![a+2]));
  if (spacing && rows.length < 3) return;
  if (spacing) rows.sort((u,v)=>u.rect![a]-v.rect![a]);
  const gap = (max-min-rects.reduce((sum,r)=>sum+r[a+2],0))/Math.max(1,rects.length-1);
  let edge = min;
  for (const {loc,rect} of rows) {
    const size = rect![a+2];
    const dest = spacing ? edge : op === "right" || op === "bottom" ? max-size :
      op === "left" || op === "top" ? min : (min+max-size)/2;
    const d = Math.round((dest-rect![a])/m.scale);
    translate(loc, a===0?d:0, a===1?d:0);
    edge += size + gap;
  }
}

// Convert a measured flow into free layers without changing bindings, styles or
// document order. Refuse when conditional/clipped siblings cannot be measured.
export function freeLayout(s:UiSurface, m:Measurements): boolean {
  const box = layerRect(m,s.id,"");
  if (!box || s.children.some(n=>n.locked || (!n.floating && !layerRect(m,s.id,n.id)))) return false;
  for (const n of s.children) {
    if (n.floating) continue;
    const r = layerRect(m,s.id,n.id)!;
    placeLayer(n,Math.round((r[0]-box[0])/m.scale),Math.round((r[1]-box[1])/m.scale),true);
    if (!n.w) n.w = Math.round(r[2]/m.scale);
  }
  return true;
}

export function groupLayers(doc:UiDocument, surfaceId:string, ids:string[], m:Measurements):string | null {
  const s = findSurface(doc,surfaceId);
  if (!s) return null;
  const items = topLayers(s,ids);
  if (items.length < 2 || !items.every(r=>r.list===items[0].list && !!layerRect(m,s.id,r.node.id))) return null;
  const {parent,list,index} = items[0];
  const base = layerRect(m,s.id,parent?.id ?? "");
  if (!base || (parent && parent.kind!=="stack")) return null;
  if (!parent && items.some(r=>!r.node.floating) && !freeLayout(s,m)) return null;
  const boxes = items.map(r=>layerRect(m,s.id,r.node.id)!);
  const x = Math.min(...boxes.map(r=>r[0])), y = Math.min(...boxes.map(r=>r[1]));
  const w = Math.max(...boxes.map(r=>r[0]+r[2])) - x, h = Math.max(...boxes.map(r=>r[1]+r[3])) - y;
  const id = uniqueUiId("group",collectAllIds(doc));
  const group:UiNode = {id,kind:"stack",layer_name:"Group",w:Math.round(w/m.scale),h:Math.round(h/m.scale),children:[]};
  placeLayer(group,Math.round((x-base[0])/m.scale),Math.round((y-base[1])/m.scale),!parent);
  for (const [i,r] of items.entries()) {
    const b = boxes[i];
    placeLayer(r.node, Math.round((b[0]-x)/m.scale),Math.round((b[1]-y)/m.scale),false);
    if (!r.node.w) r.node.w = Math.round(b[2]/m.scale);
    group.children!.push(r.node);
  }
  for (const r of items.reverse()) list.splice(r.index,1);
  list.splice(index,0,group);
  return id;
}

export function ungroup(s:UiSurface, id:string):string[] {
  const loc = findNodeInSurface(s,id);
  if (!loc || loc.node.kind!=="stack" || !loc.node.children?.length || isLocked(s,id) || !hasFreePosition(loc)) return [];
  const [x,y] = position(loc);
  for (const ch of loc.node.children) {
    placeLayer(ch,x+(ch.style?.pos_x ?? ch.x ?? 0)+(ch.offset_x ?? 0),
      y+(ch.style?.pos_y ?? ch.y ?? 0)+(ch.offset_y ?? 0),!loc.parent);
    if (!ch.w) ch.w = loc.node.w;
  }
  loc.list.splice(loc.index,1,...loc.node.children);
  return loc.node.children.map(n=>n.id);
}
