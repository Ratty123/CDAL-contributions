<script module lang="ts">
  import { getContext, setContext } from "svelte";
  import { api, type DesignerDisplay } from "./api";
  import { store } from "./store.svelte";

  // One display target across all three canvases. Reopening Designer starts
  // a fresh session, even when Companion itself has stayed open.
  const displayKey = Symbol("designer display");
  function initialDisplay() {
    return { width:1920, height:1080, customSize:false, scale:100, dpi:Math.round(window.devicePixelRatio * 96),
      theme:"crimson_dark", alpha:96, language:"ENG", source:"default" as DesignerDisplay["source"],
      themeOverride:"", customDisplay:false, game:null as string | null };
  }
  export function beginDesignerDisplay() {
    setContext(displayKey, initialDisplay());
  }
</script>
<script lang="ts">
  import type { OverlaySnapshotResult, PreviewFrame, PreviewHit, PreviewGesture } from "./api";
  import { untrack } from "svelte";
  import { followGameTheme } from "./ui_live";
  import UiPen from "./UiPen.svelte";
  import {controlPoints,type PathKind,type VectorPath} from "./ui_vectors";
  import type {UiNode} from "./ui_schema";
  import Icon from "./Icon.svelte";
  import { clientPoint, layoutScale, receiveDrop, type ItemDrop } from "./ui_drag";
  import { type Measurements, type Place } from "./ui_layers";

  interface Props {
    actions?:import("svelte").Snippet;
    revision: string;
    context: string;
    request: (frame: PreviewFrame) => Promise<OverlaySnapshotResult>;
    selected: (item: PreviewHit) => boolean;
    select: (item: PreviewHit, add?:boolean) => void;
    deferPick?: (item:PreviewHit) => boolean;
    canPick?: (item:PreviewHit) => boolean;
    onMeasure?: (m:Measurements)=>void;
    drawPath?:(path:VectorPath)=>void;
    drawingSurface?:string;
    vectorNode?:UiNode;
    onDropPart?: (key:string, place:Place)=>void;
    onRange?: (items:PreviewHit[], add:boolean)=>void;
    edit: (item: PreviewHit, resize: boolean, dx: number, dy: number, scale: number, edge?:string) => void;
    proportional?: (item:PreviewHit)=>boolean;
    movable: (item: PreviewHit) => boolean;
    resizable: (item: PreviewHit) => boolean;
    onFallback: () => void;
    onState?: (state: Record<string, unknown>) => void;
    solo?: boolean;
    embedded?: boolean;
    custom?: boolean;
    test?: boolean;
    grid?: boolean;
    snap?: boolean;
    guides?: boolean;
  }

  let { actions, drawPath, drawingSurface, vectorNode, revision, context, request, selected, select, edit, movable, resizable, onFallback,
    proportional=()=>false, deferPick=()=>false, canPick=()=>true, onMeasure, onDropPart, onRange, onState, embedded = false, solo = false, custom = false, test = false, grid = false, snap = false, guides = false }: Props = $props();

  const sizes = ["1280×720","1920×1080","1920×1200","2560×1440","2560×1600","3440×1440",
    "3840×1600","3840×2160","5120×1440","5120×2160","5120×2880","6016×3384","7680×2160","7680×4320"];
  const languages = ["ENG","ARA","FRE","GER","ITA","JPN","KOR","POL","POR-BR","RUS","SPA-ES","SPA-MX","TUR","ZHO-CN","ZHO-TW"];
  const display = getContext<ReturnType<typeof initialDisplay>>(displayKey);
  let width = $state(display.width), height = $state(display.height);
  let customSize = $state(display.customSize), scale = $state(display.scale), dpi = $state(display.dpi);
  let theme = $state(display.theme), alpha = $state(display.alpha), language = $state(display.language);
  const themeNames: Record<string,string> = {
    crimson_dark:"CDAL Dark", slate_neutral:"Slate", obsidian_gold:"Obsidian Gold", high_contrast:"High Contrast",
  };
  let themeOverride = $state(display.themeOverride);
  let customDisplay = $state(display.customDisplay), source = $state(display.source);
  let displayReady = $state(false);
  let matchRequest = $state(0);
  let displayError = $state(false);
  $effect(() => {
    Object.assign(display, {width, height, customSize, scale, dpi, theme, themeOverride, alpha, language, customDisplay, source});
  });
  $effect(() => {
    const game = store.game || null;
    void matchRequest;
    if (display.game !== game) {
      display.game = game;
      customDisplay = false;
      themeOverride = "";
    }
    if (customDisplay) {
      displayReady = true;
      return;
    }
    let cancelled = false;
    displayReady = false;
    displayError = false;
    api.bsxDesignerDisplay(game).then(target => {
      if (cancelled || customDisplay) return;
      ({width, height, scale, dpi, theme, alpha, source} = target);
      customSize = !sizes.includes(String(width)+"×"+height);
    }).catch(() => {
      if (!cancelled) displayError = true;
    }).finally(() => {
      if (!cancelled) displayReady = true;
    });
    return () => { cancelled = true; };
  });
  $effect(() => {
    const game = store.game;
    if (!game || !displayReady || themeOverride || (custom && !embedded)) return;
    return followGameTheme(() => api.bsxDesignerTheme(game), next => { theme = next; });
  });
  const displayStatus = $derived(customDisplay || themeOverride ? "Custom preview" : !displayReady ? "Reading display…" :
    displayError ? "Could not read game settings" : source === "game" ? "Last game viewport" :
    source === "monitor" ? "Primary monitor" : "Default display");
  const scaleChoices = $derived(Array.from(new Set([85,90,95,100,105,110,115,120,125,130,135,140,145,150,155,160,165,170,175,scale]))
    .filter(n => n !== 0).sort((a,b) => a-b));
  let useSavedLayout = $state(true), playing = $state(false);
  let advanced = $state(false), options = $state(false), expanded = $state(false);
  let stage: HTMLDivElement;
  let stageWidth = $state(0), stageHeight = $state(0);
  let view = $state<"fit" | "focus" | "manual">("focus");
  let manual = $state(1), ox = $state(0), oy = $state(0);
  let frame = $state.raw<OverlaySnapshotResult | null>(null);
  let busy = $state(false), error = $state(""), refresh = $state(0);
  let sequence = 0, inFlight = Promise.resolve();
  let gestures = $state<PreviewGesture[]>([]);
  let tracking = $state.raw<PreviewGesture | null>(null);
  let hover = $state.raw<PreviewHit | null>(null);
  let inspect = $state(true);
  let space = $state(false);
  const testing = $derived(custom ? test : !inspect);
  let hoverPoint = $state.raw<[number,number] | undefined>();
  let hoverTimer: ReturnType<typeof setTimeout> | undefined;
  function clearHint() {
    clearTimeout(hoverTimer);
    hoverPoint = undefined;
  }
  // Request one settled frame after a pause. A hover is transient and
  // never consumes a gesture, clicks a control or enters the undo stack.
  function previewHint(x:number, y:number) {
    clearTimeout(hoverTimer);
    if (!testing || space || !frame || x < 0 || y < 0 || x >= width || y >= height) {
      hoverPoint = undefined;
      return;
    }
    hoverTimer = setTimeout(() => {
      if (!drag && testing && !space) hoverPoint = [x,y];
    }, 350);
  }
  const input = $derived<PreviewFrame>({
    width, height, ui_scale:scale, theme:themeOverride || theme,
    design: { dpi, alpha, language, advanced, useSavedLayout, playing: solo && playing, hover: hoverPoint, gestures: tracking ? [...gestures,tracking] : gestures },
  });

  // One helper at a time. Discard old results immediately on any edit or owner switch.
  $effect(() => {
    void context;
    void width; void height; void scale; void dpi; void advanced; void language; void useSavedLayout;
    cancel();
    frame = null;
    hover = null;
    view = "focus";
  });
  $effect(() => {
    void context; void width; void height; void scale; void dpi; void advanced; void language;
    void useSavedLayout; void testing; void playing; void solo;
    tracking=null; gestures=[]; pending=null; pen=null;
    clearHint();
    return () => clearTimeout(hoverTimer);
  });
  $effect(() => {
    const key = revision;
    void refresh;
    const params = $state.snapshot(input);
    const ticket = ++sequence;
    if (!displayReady) return;
    const run = request;
    busy = true;
    error = "";
    hover = null;
    const timer = setTimeout(() => {
      inFlight = inFlight.then(async () => {
        if (sequence !== ticket) return;
        try {
          const result = await run(params);
          if (sequence !== ticket) return;
          if (!result.ok || !result.png_data_url) throw new Error(result.error || "No image from BSX.");
          if (!result.layout || result.width !== params.width || result.height !== params.height)
            throw new Error("Install the matching BSX preview renderer.");
          frame = result;
          pending=null;
          onMeasure?.({items:result.layout.items,scale:result.layout.scale,width:result.width,height:result.height});
          onState?.(result.layout.state);
        } catch (e) {
          if (sequence === ticket) {
            frame = null;
            error = String(e);
          }
        } finally {
          if (sequence === ticket) busy = false;
        }
      });
    }, untrack(() => frame && !pending && !tracking && !testing) && key ? 55 : 0);
    return () => { ++sequence; clearTimeout(timer); };
  });

  interface Drag {
    type: "pan" | "move" | "size" | "play" | "range";
    id:number; more:boolean; scale:number; edge:string;
    x:number; y:number; fromX:number; fromY:number; dx:number; dy:number; item?:PreviewHit;
  }
  let drag = $state<Drag | null>(null);
  let pending = $state.raw<Drag|null>(null);
  let guidesX=$state<number|null>(null), guidesY=$state<number|null>(null);
  let tool=$state<"select"|"panel"|"pan">("select");
  let pen=$state.raw<{path:VectorPath;origin:number[];revision:string}|null>(null);
  const editablePath=$derived(vectorNode?.kind==="shape" && !!vectorNode.points?.length &&
    ["polyline","polygon","bezier"].includes(vectorNode.shape_kind??""));
  const drawing=$derived(!testing && pen && pen.revision===revision ? pen : null);
  const surfaceHit=$derived(frame?.layout?.items.find(i=>i.kind==="content" && i.parent===drawingSurface));
  function stopPen(){ pen=null;tool="select";stage.focus({preventScroll:true}); }
  function startPen(editing=false) {
    if(!drawPath || !drawingSurface || !surfaceHit || testing)return;
    const node=editing && editablePath ? vectorNode : undefined;
    const origin=node ? hits.find(h=>h.id===node.id && h.parent===drawingSurface) : surfaceHit;
    if(!origin)return;
    freezeView();hover=null;tool="select";
    pen={path:{id:node?.id,surface:drawingSurface,kind:(node?.shape_kind??"polyline") as PathKind,
      points:node ? controlPoints(node) : []},origin:origin.full??origin.rect,revision};
  }
  function commitPen(result:VectorPath) {
    stopPen();drawPath?.(result);
  }

  const content = $derived(frame?.window_rect?.[2] ? frame.window_rect : [0,0,width,height]);
  const fit = $derived(Math.min((stageWidth-28)/width, (stageHeight-28)/height));
  const zoom = $derived(Math.max(0.01, view === "manual" ? manual : view === "fit" ? fit :
    Math.min(1, (stageWidth-40)/content[2], (stageHeight-40)/content[3])));
  const left = $derived(drag?.type === "play" ? drag.fromX : Math.round(view === "manual" ? ox : view === "fit" ?
    (stageWidth-width*zoom)/2 : stageWidth/2 - (content[0]+content[2]/2)*zoom));
  const top = $derived(drag?.type === "play" ? drag.fromY : Math.round(view === "manual" ? oy : view === "fit" ?
    (stageHeight-height*zoom)/2 : stageHeight/2 - (content[1]+content[3]/2)*zoom));
  const hits = $derived.by(() => {
    const result = (frame?.layout?.items ?? []).filter(h=>h.kind!=="content");
    if ((solo || ((!custom || embedded) && !advanced)) && frame?.window_rect?.[2]) {
      result.unshift({kind:"window", id:"window", parent:"", rect:frame.window_rect});
    }
    return result;
  });
  const selectedItems = $derived.by(()=>{
    const held = (drag ?? pending)?.item;
    if (held && deferPick(held)) return [held];
    if (tool==="panel" && !testing && (!custom || embedded)) return hits.filter(h=>h.kind==="window");
    return hits.filter(selected);
  });
  const active = $derived(selectedItems.at(-1));
  const lastEvent = $derived(frame?.layout?.events?.at(-1));
  function inside(hit:PreviewHit,x:number,y:number) {
    const [a,b,w,h]=hit.rect;
    return x>=a && x<=a+w && y>=b && y<=b+h;
  }
  function panelAt(x:number,y:number) {
    return [...hits].reverse().find(h=>(h.kind==="surface"||h.kind==="window") && inside(h,x,y));
  }
  function pick(x:number, y:number, cycle=false):PreviewHit|null {
    const panel=panelAt(x,y);
    if (tool==="panel" && !testing) return panel??null;
    const candidates=hits.filter(hit=>inside(hit,x,y) && canPick(hit) &&
      (!panel || panel.kind==="window" || hit===panel || hit.parent===panel.id));
    // Last submitted child wins. Composite group records follow their children.
    const rank = {art:4,widget:3,node:3,group:2,surface:1,window:1,content:0};
    candidates.reverse().sort((a,b)=>rank[b.kind]-rank[a.kind] ||
      (a.kind==="group" ? a.rect[2]*a.rect[3]-b.rect[2]*b.rect[3] : 0));
    if (cycle && candidates.length) return candidates[(candidates.findIndex(selected)+1)%candidates.length];
    return candidates[0]??null;
  }
  function changeZoom(next:number, x=stageWidth/2, y=stageHeight/2) {
    const mult = Math.max(0.025, Math.min(5,next));
    ox = x - (x-left)*mult/zoom;
    oy = y - (y-top)*mult/zoom;
    manual = mult;
    view = "manual";
  }
  function coords(event: PointerEvent | WheelEvent | ItemDrop) {
    return clientPoint(stage,event);
  }
  function pushGesture(x:number,y:number,x2:number,y2:number,wheel=0) {
    clearHint();
    if (gestures.length < 24) gestures = [...gestures,{x,y,x2,y2,wheel}];
  }
  function freezeView() {
    // Following the content bounds while moving the only panel makes it look stationary.
    if (view === "manual") return;
    const px=left, py=top, z=zoom;
    ox=px; oy=py; manual=z; view="manual";
  }
  function cancel() {
    drag=null;
    tracking=null;
    guidesX=guidesY=null;
  }
  function wheel(e:WheelEvent) {
    e.preventDefault();
    if (drag) return;
    clearHint();
    const {x,y} = coords(e);
    if (e.ctrlKey || e.metaKey) changeZoom(zoom*(e.deltaY < 0 ? 1.15 : 1/1.15),x,y);
    else if (frame && e.deltaY && (testing || !custom || e.altKey)) {
      pushGesture((x-left)/zoom,(y-top)/zoom,(x-left)/zoom,(y-top)/zoom,-Math.sign(e.deltaY)*3);
    } else if (!testing) {
      freezeView();
      const factor=layoutScale(stage);
      ox -= (e.shiftKey && !e.deltaX ? e.deltaY : e.deltaX)/factor;
      oy -= (e.shiftKey ? 0 : e.deltaY)/factor;
    }
  }
  function down(e:PointerEvent) {
    if (e.button>1 || drag) return;
    // A native button would steal focus on mousedown after this pointerdown,
    // blurring the stage and cancelling every resize before the first move.
    e.preventDefault();
    stage.focus({preventScroll:true});
    const {x,y} = coords(e);
    const px = (x-left)/zoom, py = (y-top)/zoom;
    const handle = (e.target as HTMLElement).dataset.handle;
    const pan = space || e.button === 1 || (!testing && tool==="pan");
    if (!pan && (!frame || (testing && ((busy && !hoverPoint) || gestures.length >= 24)))) return;
    clearHint();
    const item = handle ? active : pick(px,py,e.altKey);
    const more = e.shiftKey || e.ctrlKey || e.metaKey;
    if (!pan && !testing && item && !handle && !deferPick(item)) {
      if (more || !selected(item)) select(item,more);
      if (more) return;
    }
    const type = pan ? "pan" : testing ? "play" : handle === "size" ? "size" :
      item && movable(item) ? "move" : !item && onRange && tool==="select" ? "range" : !item ? "pan" : null;
    if (!type) return;
    stage.setPointerCapture(e.pointerId);
    drag = { type, x,y, fromX:left, fromY:top, dx:0,dy:0, item: item ?? undefined,
      id:e.pointerId, more, edge:(e.target as HTMLElement).dataset.edge ?? "se", scale:frame?.layout?.scale??1 };
  }
  function snapAxis(d:Drag, k:0|1, delta:number) {
    if (!d.item || !delta) return delta;
    const r = d.item.rect, edge=r[k], size=r[k+2];
    const trailing=d.type==="size";
    const candidates=[0,k ? height/2 : width/2,k ? height : width];
    const surf=d.item.kind==="surface";
    for (const hit of hits) {
      if ((hit.id===d.item.id && hit.parent===d.item.parent) || selected(hit) || hit.kind==="group" ||
          (surf && hit.kind!=="surface") ||
          (!surf && hit.parent!==d.item.parent && hit.id!==d.item.parent)) continue;
      const pos=hit.rect[k], span=hit.rect[k+2];
      candidates.push(pos, pos+span/2, pos+span);
    }
    let distance = 4/zoom, guide:number|null=null, best=delta;
    const points = trailing ? [edge+(d.edge.includes(k===0?"w":"n")?0:size)] : [edge,edge+size*.5,edge+size];
    for (const v of candidates) for (const pt of points) {
      const diff = Math.abs(v-pt-delta);
      if (diff<distance) {guide=v;distance=diff;best=v-pt;}
    }
    if (k===0) guidesX=guide; else guidesY=guide;
    return guide===null ? Math.round(delta/(4*d.scale))*4*d.scale : Math.round(best/d.scale)*d.scale;
  }
  function move(e:PointerEvent) {
    const {x,y} = coords(e);
    if (!drag) {
      if (testing) previewHint((x-left)/zoom,(y-top)/zoom);
      hover = drawing || testing || space || tool==="pan" ? null : pick((x-left)/zoom,(y-top)/zoom);
      return;
    }
    if (e.pointerId!==drag.id) return;
    if (drag.type === "pan") {
      manual=zoom; ox=drag.fromX+x-drag.x; oy=drag.fromY+y-drag.y; view="manual";
    } else {
      const dx=(x-drag.x)/zoom, dy=(y-drag.y)/zoom;
      const arranging=drag.type==="move" || drag.type==="size";
      if (arranging && Math.hypot(x-drag.x,y-drag.y)<2 && !drag.dx && !drag.dy) return;
      if (arranging && (dx || dy)) freezeView();
      guidesX=guidesY=null;
      drag.dx = arranging && snap && !e.altKey ? snapAxis(drag,0,dx) : Math.round(dx);
      drag.dy = arranging && snap && !e.altKey ? snapAxis(drag,1,dy) : Math.round(dy);
      if (drag.type==="size" && drag.item) {
        const {edge,item} = drag;
        if (edge.includes("w")) drag.dx = -drag.dx;
        if (edge.includes("n")) drag.dy = -drag.dy;
        if (!/[ew]/.test(edge)) drag.dx=0;
        if (!/[ns]/.test(edge)) drag.dy=0;
        const [,,w,h] = item.full??item.rect;
        if (proportional(item) || (e.shiftKey && edge.length===2)) {
          const ratio = proportional(item) ? 1 : w/Math.max(1,h);
          if(Math.abs(drag.dx) >= Math.abs(drag.dy*ratio)) drag.dy = drag.dx/ratio;
          else drag.dx = drag.dy*ratio;
        }
        drag.dx=Math.max(drag.dx,drag.scale-w);
        drag.dy=Math.max(drag.dy,drag.scale-h);
      } else if (arranging && e.shiftKey) {
        if (Math.abs(dx)>Math.abs(dy)) drag.dy=0; else drag.dx=0;
      }
      if (drag.type === "play" && !busy && (drag.dx || drag.dy)) {
        const px=(drag.x-drag.fromX)/zoom, py=(drag.y-drag.fromY)/zoom;
        tracking = {x:px,y:py,x2:px+drag.dx,y2:py+drag.dy,wheel:0};
      }
    }
  }
  function up(e:PointerEvent) {
    if (!drag || drag.id!==e.pointerId) return;
    move(e);
    const d = drag;
    drag = null;
    guidesX=guidesY=null;
    if (stage.hasPointerCapture(e.pointerId)) stage.releasePointerCapture(e.pointerId);
    const x=(d.x-d.fromX)/zoom, y=(d.y-d.fromY)/zoom;
    if (d.type === "play") {
      tracking = null;
      pushGesture(x,y,x+d.dx,y+d.dy);
    } else if (d.type==="range") {
      const chosen=hits.filter(h => h.kind==="node" && canPick(h) &&
        h.rect[0]>=Math.min(x,x+d.dx) && h.rect[0]+h.rect[2]<=Math.max(x,x+d.dx) &&
        h.rect[1]>=Math.min(y,y+d.dy) && h.rect[1]+h.rect[3]<=Math.max(y,y+d.dy));
      onRange?.(chosen,d.more);
    } else if (d.item && (d.type === "move" || d.type === "size") && (d.dx || d.dy)) {
      pending=d;
      edit(d.item,d.type==="size",d.dx,d.dy,d.scale,d.edge);
      // A clamped move can leave the revision unchanged.
      setTimeout(()=>{if (pending?.id===d.id && !busy) pending=null;},300);
    } else if (d.item && d.type==="move" && (deferPick(d.item) || (!d.more && selectedItems.length>1))) {
      select(d.item,false);
    }
  }
  function keydown(e:KeyboardEvent) {
    if (e.key==="Escape") {
      if (drag) cancel();
      else if (expanded) expanded=false;
      else {tool="select";onRange?.([],false);}
    }
    if (e.code==="Space") { space=true; e.preventDefault(); }
    if (testing) return;
    if (!(e.ctrlKey||e.metaKey||e.altKey)) {
      if (e.code==="KeyP" && drawPath){e.preventDefault();startPen(false);return;}
      if (e.code==="KeyV") tool="select";
      if (e.code==="KeyM" && !advanced) tool="panel";
      if (e.code==="KeyH") tool="pan";
      if (e.code==="KeyF") view="focus";
    }
    if (!active || !e.key.startsWith("Arrow")) return;
    if (!(e.altKey ? resizable(active) : movable(active))) return;
    e.preventDefault();
    freezeView();
    const s = frame?.layout?.scale ?? 1;
    const delta = (e.shiftKey ? 10 : 1) * (active.kind === "window" || active.kind === "widget" ? 1 : s);
    edit(active,e.altKey,(e.key==="ArrowLeft"?-1:e.key==="ArrowRight"?1:0)*delta,
      (e.key==="ArrowUp"?-1:e.key==="ArrowDown"?1:0)*delta,s);
  }
  function drop(e:ItemDrop) {
    const id=e.key;
    if (!id || !onDropPart || !frame || testing || drawing) return;
    const c=coords(e), x=(c.x-left)/zoom, y=(c.y-top)/zoom;
    const parent=panelAt(x,y);
    const content=frame.layout?.items.find(i=>i.kind==="content" && (embedded || i.parent===parent?.id));
    const s=frame.layout?.scale??1;
    freezeView();
    if (content) {
      const [cx,cy]=content.full??content.rect;
      onDropPart(id,{surface:content.parent,x:(x-cx)/s,y:(y-cy)/s});
    }
    else if (!embedded) onDropPart(id,{surface:"",x:x/s,y:y/s});
    stage.focus({preventScroll:true});
  }
  const motion=$derived(drag??pending);
  function box(hit:PreviewHit) {
    const [x,y,w,h] = hit.rect;
    const moving = motion?.type === "move" && (motion.item?.id === hit.id || selected(hit));
    const sizing = motion?.type === "size" && motion.item?.id === hit.id;
    const ax=moving?motion!.dx:sizing&&motion!.edge.includes("w")?-motion!.dx:0;
    const ay=moving?motion!.dy:sizing&&motion!.edge.includes("n")?-motion!.dy:0;
    return `left:${left+(x+ax)*zoom}px;top:${top+(y+ay)*zoom}px;width:${Math.max(3,(w+(sizing?motion!.dx:0))*zoom)}px;height:${Math.max(3,(h+(sizing?motion!.dy:0))*zoom)}px`;
  }
  function original(hit:PreviewHit) {
    const [x,y,w,h]=hit.rect;
    return `left:${left+x*zoom}px;top:${top+y*zoom}px;width:${w*zoom}px;height:${h*zoom}px`;
  }
</script>

<section class="native" class:expanded aria-label="BSX render preview">
  <div class="bar">
    {#if drawing}
      <button onclick={stopPen} title="Cancel drawing (Esc)"><Icon name="select" size={14}/>Select</button>
      <span class="tool-divider"></span><Icon name="pen" size={15}/>{drawing.path.id?"Edit points":"Draw path"}
    {:else}
    {#if !custom}
      <div class="seg">
        <button class:on={inspect} aria-pressed={inspect} onclick={()=>inspect=true}>Design</button>
        <button class:on={!inspect} aria-pressed={!inspect} onclick={()=>inspect=false}>Test</button>
      </div>
    {/if}
    {#if !testing}
      <div class="seg toolset">
        <button aria-pressed={tool==="select"} class:on={tool==="select"} title="Select layers (V) · Shift-click to add · Alt-click to cycle" aria-label="Select" onclick={()=>tool="select"}><Icon name="select" size={15}/></button>
        {#if !advanced}
          <button aria-pressed={tool==="panel"} class:on={tool==="panel"} title="Drag the entire panel from any control (M)" onclick={()=>tool="panel"}><Icon name="move" size={15}/>Move UI</button>
        {/if}
        {#if drawPath}
          <button type="button" disabled={!surfaceHit} title="Draw a path on the active surface (P)" aria-label="Pen" onclick={()=>startPen()}>
            <Icon name="pen" size={15}/>
          </button>
          {#if editablePath}
            <button type="button" disabled={!active} onclick={()=>startPen(true)}>Edit points</button>
          {/if}
        {/if}
        <button aria-pressed={tool==="pan"} class:on={tool==="pan"} title="Pan (H) or hold Space" aria-label="Pan" onclick={()=>tool="pan"}><Icon name="pan" size={15}/></button>
      </div>
    {/if}
    {/if}
    {#if actions && !testing && !drawing}
      <span class="tool-divider"></span>
      {@render actions()}
    {:else}
      <span class="spacer"></span>
    {/if}
    <button onclick={()=>expanded=!expanded} aria-pressed={expanded}>{expanded?"Restore":"Expand"}</button>
  </div>
  {#if options}
    <div class="bar options">
      <button type="button" class:on={!customDisplay && !themeOverride && !displayError} disabled={!displayReady}
        title="Reload resolution, scale, theme and opacity from BSX. This only changes your preview."
        onclick={()=>{customDisplay=false; themeOverride=""; useSavedLayout=true; matchRequest++;}}>
        <Icon name="refresh" size={13}/> Match game
      </button>
      <span class="display-source" role="status">{displayStatus}</span>
      <span class="tool-divider"></span>
      {#if customSize}
        <label>W <input type="number" min="320" max="7680" value={width} onchange={(e)=>{customDisplay=true;width=Math.min(7680,Math.max(320,Math.round(+e.currentTarget.value)));}} /></label>
        <label>H <input type="number" min="240" max="4320" value={height} onchange={(e)=>{customDisplay=true;height=Math.min(4320,Math.max(240,Math.round(+e.currentTarget.value)));}} /></label>
      {/if}
      <label>Scale <select aria-label="Scale" bind:value={scale} onchange={()=>customDisplay=true}><option value={0}>Auto</option>
        {#each scaleChoices as n}<option value={n}>{n}%</option>{/each}
      </select></label>
      <label>DPI <input disabled={scale!==0} type="number" min="48" max="480" value={dpi} onchange={(e)=>{customDisplay=true;dpi=Math.min(480,Math.max(48,+e.currentTarget.value));}}/></label>
      {#if !custom || embedded}
      <label title="Follow the in-game overlay theme or preview a fixed theme. Page colors are edited in Theme.">Overlay preview
        <select bind:value={themeOverride}>
          <option value="">Follow game{themeOverride ? "" : " · " + themeNames[theme]}</option>
          {#each Object.entries(themeNames) as [id,name]}<option value={id}>{name}</option>{/each}
        </select>
      </label>
      {/if}
      <label>Language <select bind:value={language}>{#each languages as code}<option>{code}</option>{/each}</select></label>
      {#if !custom || embedded}
        <label><input type="checkbox" bind:checked={useSavedLayout}/>Saved window layout</label>
        {#if solo}<label title="Show the standalone window as it looks while the game has input"><input type="checkbox" bind:checked={playing}/>Pin &amp; Play preview</label>{/if}
        <label>Opacity <input type="number" min="50" max="100" value={alpha} onchange={(e)=>{customDisplay=true;alpha=Math.min(100,Math.max(50,+e.currentTarget.value));}} /></label>
        {#if !embedded}<label><input type="checkbox" bind:checked={advanced} onchange={()=>tool="select"}/>Advanced</label>{/if}
      {/if}
    </div>
  {/if}
  <!-- svelte-ignore a11y_no_noninteractive_element_interactions, a11y_no_noninteractive_tabindex (The canvas provides keyboard interaction and a focus ring.) -->
  <div class="stage" class:space={space||(!testing && tool==="pan")} data-canvas-drop={onDropPart && !testing && !drawing ? "true" : undefined} use:receiveDrop={drop}
    class:movable={!testing && !!hover && movable(hover)} class:picking={!!drag}
    bind:this={stage} bind:clientWidth={stageWidth} bind:clientHeight={stageHeight}
    tabindex="0" role="application" aria-label="Native overlay canvas. Space and drag to pan. Arrow keys move, Alt and arrows resize."
    onwheel={wheel} onpointerdown={down} onpointermove={move} onpointerup={up}
    onpointercancel={cancel} onpointerleave={()=>{hover=null;clearHint();}} onkeydown={keydown}
    onkeyup={(e)=>{if(e.code==="Space")space=false;}} onblur={()=>{space=false;cancel()}}>
    <div class="screen" style={`left:${left}px;top:${top}px;width:${width*zoom}px;height:${height*zoom}px;`}>
      {#if frame}<img src={frame.png_data_url} alt="Native BSX overlay" draggable="false" />{/if}
      {#if grid && !testing}<div class="mesh" style:background-size={`${Math.max(8,32*zoom*(frame?.layout?.scale??1))}px ${Math.max(8,32*zoom*(frame?.layout?.scale??1))}px`}></div>{/if}
      {#if guides && !testing}<div class="guides"></div>{/if}
    </div>
    {#if drawing && frame}
      <UiPen base={drawing.path} ox={left+drawing.origin[0]*zoom} oy={top+drawing.origin[1]*zoom}
        factor={zoom*(frame.layout?.scale??1)} {snap} save={commitPen} close={stopPen}/>
    {:else if !testing && frame}
      {#if hover && !selected(hover) && !drag && !pending}<div class="outline hover" style={box(hover)}></div>{/if}
      {#if guidesX!==null}<div class="match-x" style:left={`${left+guidesX*zoom}px`}></div>{/if}
      {#if guidesY!==null}<div class="match-y" style:top={`${top+guidesY*zoom}px`}></div>{/if}
      {#if drag?.type==="range"}
        <div class="range" style={`left:${drag.x+Math.min(0,drag.dx*zoom)}px;top:${drag.y+Math.min(0,drag.dy*zoom)}px;width:${Math.abs(drag.dx*zoom)}px;height:${Math.abs(drag.dy*zoom)}px`}></div>
      {/if}
      {#each selectedItems as hit}
        {@const moving=motion && (motion.dx||motion.dy) && (motion.type==="move"||motion.type==="size" && hit===active)}
        {#if moving}<div class="source" style={original(hit)}></div>{/if}
      {/each}
      {#each selectedItems as hit}
        <div class="outline" style={box(hit)}>
          {#if motion && (motion.dx||motion.dy) && (motion.type==="move"||motion.type==="size" && hit===active)}
            <div class="rendered-part" style={`background-image:url("${frame.png_data_url}");background-size:${100*width/hit.rect[2]}% ${100*height/hit.rect[3]}%;background-position:${100*hit.rect[0]/(width-hit.rect[2]||1)}% ${100*hit.rect[1]/(height-hit.rect[3]||1)}%`}></div>
            {#if hit===active}
              <span class="delta mono">{motion.type==="size"?"Size":"Move"} {Math.round(((motion.type==="size"?hit.rect[2]:0)+motion.dx)/motion.scale)} × {Math.round(((motion.type==="size"?hit.rect[3]:0)+motion.dy)/motion.scale)}</span>
            {/if}
          {:else if hit===active}
            {#if movable(hit)}<button type="button" class="grip" data-handle="move" title="Drag to move" aria-label="Move selection with arrow keys"></button>{/if}
            {#if resizable(hit) && selectedItems.length===1}
              {#each (custom || hit.kind==="window" ? ["nw","ne","se","sw","w","e","s","n"] : ["se"]) as edge}
                {#if edge==="se" || (hit.rect[2]*zoom>30 && hit.rect[3]*zoom>20 && (edge.length===2 || (hit.rect[2]*zoom>66 && hit.rect[3]*zoom>46)))}
                  <button type="button" class="handle" data-handle="size" data-edge={edge}
                    title="Drag to resize · Shift keeps proportions" aria-label={`Resize ${edge.toUpperCase()}`}></button>
                {/if}
              {/each}
            {/if}
          {/if}
        </div>
      {/each}
    {/if}
    {#if error}
      <div class="error" role="alert">
        <strong>Native preview unavailable</strong>
        <span>{error}</span>
        <div><button onclick={()=>refresh++}>Retry</button> <button onclick={onFallback}>Open approximate sketch</button></div>
      </div>
    {/if}
  </div>
  <div class="foot">
    <select aria-label="Render resolution" value={customSize ? "other" : `${width}×${height}`} onchange={(e)=>{
      const v=e.currentTarget.value;
      customDisplay=true;
      customSize=v==="other";
      if (!customSize) [width,height]=v.split("×").map(Number);
      options=customSize;
    }}>
      {#each sizes as size}<option value={size}>{size}</option>{/each}
      <option value="other">{customSize ? [width,height].join("×") : "Custom size"}</option>
    </select>
    <button aria-expanded={options} title={displayStatus} class:on={options} onclick={()=>options=!options}>Display</button>
    <span class="tool-divider"></span>
    <span class="indicator" class:busy class:errorColor={!!error}></span>
    <span class="mono">{error ? "Unavailable" : busy ? "Rendering…" : `BSX · ${Math.round((frame?.layout?.scale??1)*100)}%`}</span>
    <span class="hint" title="Ctrl + wheel to zoom. Middle drag to pan. Wheel scrolls the mod. Shift + arrows nudges 10 units.">
      {#if gestures.length>=24}Reset to continue
      {:else if testing && lastEvent}Local test · {lastEvent.node} · {lastEvent.payload?.action ?? lastEvent.kind}
      {:else if testing}Local test · Click or drag
      {:else if tool==="panel"}Drag anywhere on a panel to move it · V to select controls
      {:else if selectedItems.length>1}{selectedItems.length} layers · Shift-click to change selection
      {:else if active || hover}
        {@const hit = (hover ?? active)!}
        {hit.id} · {hit.rect.map(Math.round).join("  ")}
      {:else}Ctrl + wheel to zoom · Middle drag to pan{/if}
    </span>
    {#if gestures.length}<button onclick={()=>{clearHint();gestures=[];}}>Reset test</button>{/if}
    <div class="seg zoom">
      <button class:on={view==="fit"} onclick={()=>view="fit"}>Fit</button>
      <button class:on={view==="focus"} onclick={()=>view="focus"}>Focus</button>
      <button title="Actual pixels" onclick={()=>changeZoom(1/window.devicePixelRatio)}>1:1</button>
    </div>
    <button aria-label="Refresh" title="Refresh native render" onclick={()=>refresh++}><Icon name="refresh" size={14}/></button>
    <button aria-label="Zoom out" onclick={()=>changeZoom(zoom/1.25)}>−</button>
    <span class="mono">{Math.round(zoom*window.devicePixelRatio*100)}%</span>
    <button aria-label="Zoom in" onclick={()=>changeZoom(zoom*1.25)}>+</button>
  </div>
</section>
<style>
  .native { flex:1; display:flex; flex-direction:column; min-height:0; min-width:0; overflow:hidden; background:var(--side); }
  .expanded {position:fixed;inset:0;z-index:150;background:var(--side,#11151b)}
  .bar,.foot {display:flex;align-items:center;gap:6px;flex-wrap:wrap;padding:7px 9px;border-bottom:1px solid var(--line);font-size:11px}
  .foot {border:0;border-top:1px solid var(--line);gap:7px;padding:5px 9px}
  .bar button,.foot button,.bar select,.options input {font-size:11px;padding:4px 7px;min-height:26px;width:auto;max-width:100%}
  .bar button.on {background:#38202b;color:#ff93a1;border-color:#833545}
  .foot .zoom {margin-left:auto}
  .spacer {flex:1}
  .tool-divider {display:inline-block;width:1px;height:18px;background:var(--line);margin:0 3px}
  .display-source {color:var(--text);font-size:11px}
  .options label {display:flex;align-items:center;gap:4px;color:var(--muted)}
  .options input[type=number]{width:64px}
  .stage {flex:1;position:relative;min-height:0;overflow:hidden;isolation:isolate;touch-action:none;user-select:none;background:radial-gradient(#30353e 0.65px,transparent 1px) 0 0 / 16px 16px,#0b0d12}
  .stage.movable {cursor:move}
  .stage.space {cursor:grab}
  .stage.picking {cursor:grabbing}
  .stage:global([data-drop=canvas]) {box-shadow:inset 0 0 0 2px var(--accent)}
  .match-x,.match-y,.range,.source {position:absolute;pointer-events:none}
  .match-x {top:0;bottom:0;border-left:1px dashed #6fddedbd}
  .match-y {left:0;right:0;border-top:1px dashed #6fddedbd}
  .range {outline:1px solid #ff627a;background:#ff627a20}
  .source {background:#12151bc9;outline:1px dashed #68718499}
  .rendered-part {inset:0;position:absolute;pointer-events:none;background-repeat:no-repeat;opacity:.95}
  .delta {white-space:nowrap;position:absolute;top:calc(100% + 7px);left:50%;transform:translateX(-50%);background:#ce354b;color:white;padding:2px 6px;font-size:10px;border-radius:4px;}
  .toolset button {display:flex;align-items:center;gap:6px;min-height:28px}
  .stage button.grip,.stage button.handle {min-height:0;min-width:0;padding:0;border:1px solid #f04b60;outline:none;border-radius:3px;box-shadow:none;background:#fff}
  .stage button.handle {cursor:nwse-resize;width:9px;height:9px;bottom:auto;right:auto;left:100%;top:100%;transform:translate(-50%,-50%);border-radius:2px}
  .stage button.handle[data-edge*="n"] {top:0}
  .stage button.handle[data-edge*="w"] {left:0}
  .stage button.handle[data-edge="ne"],.stage button.handle[data-edge="sw"] {cursor:nesw-resize}
  .stage button.handle[data-edge="e"],.stage button.handle[data-edge="w"] {cursor:ew-resize;top:50%}
  .stage button.handle[data-edge="n"],.stage button.handle[data-edge="s"] {cursor:ns-resize;left:50%}
  .stage button.grip {top:-16px;min-height:8px;height:8px;width:28px;left:calc(50% - 14px);border:1px solid #fc8392;border-radius:4px;background:#d74155}
  .stage .grip:focus-visible,.stage .handle:focus-visible {outline:2px solid #fff;outline-offset:3px}
  .stage:focus-visible {outline:1px solid #ff7789;outline-offset:-2px}
  .screen {position:absolute;background:radial-gradient(ellipse at 38% 30%, #303945,#181d25);box-shadow:0 0 0 1px #38404c,0 10px 32px #0005;pointer-events:none}
  .screen img,.mesh,.guides {position:absolute;inset:0;width:100%;height:100%;max-width:none;object-fit:fill}
  .mesh {background-image:linear-gradient(to right,#eeeeff10 1px,transparent 1px),linear-gradient(to bottom,#eeeeff10 1px,transparent 1px)}
  .guides {background:linear-gradient(90deg,transparent calc(50% - .5px),#f04b6040 50%,transparent calc(50% + .5px)),linear-gradient(transparent calc(50% - .5px),#f04b6040 50%,transparent calc(50% + .5px))}
  .outline {position:absolute;outline:1.5px solid #ff6078;pointer-events:none}
  .hover {outline:1px dashed #ffe3e8;background:#ff728012}
  .handle,.grip {position:absolute;pointer-events:auto;background:#ff6078;box-shadow:0 0 0 1px #240e19;cursor:nwse-resize;right:-5px;bottom:-5px;width:11px;height:11px}
  .grip {cursor:move}
  .hint {min-width:24px;flex:1;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;color:var(--muted)}
  .indicator {width:6px;height:6px;border-radius:100%;background:#76d19c}
  .indicator.busy {background:#eeb851}
  .indicator.errorColor {background:#ff6078}
  .error {position:absolute;inset:0;display:flex;align-items:center;justify-content:center;flex-direction:column;gap:12px;padding:20px;text-align:center;background:#101319f2;overflow:auto;overflow-wrap:anywhere}
  .error {color:#f1f2f4}
  .error span {font-size:12px;color:#b9c3cf}

  .bar,.foot {gap:5px;background:var(--side);color:var(--tool-ink,var(--text))}
  .foot {font-size:12px;min-height:40px;padding:5px 9px}
  .foot .mono {font:500 11.5px/1.35 "Segoe UI",sans-serif;font-variant-numeric:tabular-nums;white-space:nowrap}
  .bar button,.foot button,.foot select,.options select {
    display:inline-flex;align-items:center;gap:6px;min-height:28px;padding:4px 8px;
    box-shadow:none;font-size:12px;font-weight:500;color:var(--tool-ink,var(--text));background:transparent;
    border:1px solid transparent;border-radius:6px;
  }
  .foot select,.bar .seg,.foot .seg,.options select {border:1px solid var(--line);border-radius:7px;background:var(--field-bg,var(--bg))}
  .bar .seg,.foot .seg {display:inline-flex;padding:1px}
  .bar .seg button,.foot .seg button {min-height:26px}
  .bar button:hover,.foot button:hover {color:var(--text);background:#fff1}
  .bar button.on,.foot .seg button.on,.foot button.on {background:#e754631a;color:var(--studio-active,var(--accent))}
  .foot select {width:auto;max-width:116px;color:var(--text)}
  .foot select option {color:var(--text);background:var(--side)}
  .foot .hint {min-width:0;flex:1;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
  .stage {background:radial-gradient(#30343c .75px,transparent 1px) 0 0 / 16px 16px,#101115}
  .native {container-type:inline-size}
  @container (max-width:655px) {
    .foot .hint,.foot .tool-divider {display:none}
    .bar,.foot {gap:3px;padding:5px}
    .foot button,.foot select {padding:4px 5px}
  }
</style>
