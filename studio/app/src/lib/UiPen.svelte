<script lang="ts">
  import {onMount,untrack} from "svelte";
  import {simplifyPath,separation,type Point,type VectorPath,type PathKind} from "./ui_vectors";
  import {clientPoint} from "./ui_drag";
  import Icon from "./Icon.svelte";

  interface Props {
    base:VectorPath;
    ox:number; oy:number; factor:number;
    snap:boolean;
    save:(result:VectorPath)=>void;
    close:()=>void;
  }
  let {base,ox,oy,factor,snap,save,close}:Props=$props();
  const original=untrack(()=>base);
  let mode=$state<PathKind|"freehand">(original.kind);
  let points=$state<Point[]>(original.points);
  let active=$state(-1);
  let pointer=$state<number|null>(null);
  // Pick up a handle where it was grabbed. At small canvas zoom the hit
  // radius can span several layout units, so never jump to the center.
  let grabOffset:Point=[0,0];
  let cursor=$state<Point|null>(null);
  let pad:HTMLDivElement;
  let stroke=$state<Point[]>([]);
  let hand=$state(false);
  const cubic=$derived(mode==="bezier");
  const valid=$derived(cubic ? points.length===4 : points.length>=(mode==="polygon"?3:2));
  const xy=(p:Point)=>[ox+p[0]*factor,oy+p[1]*factor] as Point;
  const path=$derived((stroke.length?stroke:points).map(xy));
  const track=$derived(path.map(p=>p.join(",")).join(" "));
  const selected=$derived(active>=0 && active<points.length);
  const hint=$derived(cubic?"Start · Handle 1 · Handle 2 · End":mode==="freehand"?"Drag to draw":original.id?"Drag points · Delete to remove":"Click to add · Enter to finish");

  onMount(()=>pad.focus({preventScroll:true}));
  function locate(e:PointerEvent):Point {
    const {x,y}=clientPoint(pad,e);
    const round=(n:number)=>snap&&!e.altKey?Math.round(n/4)*4:Math.round(n*10)/10;
    return [round((x+grabOffset[0]-ox)/factor),round((y+grabOffset[1]-oy)/factor)];
  }
  function finish(kind:PathKind=mode==="freehand"?"polyline":mode) {
    if(!valid || pointer!==null)return;
    const final=points.map(([x,y]):Point=>[x,y]);
    save({...original,kind,points:final});
  }
  function remove() {
    if(pointer!==null || !points.length)return;
    points.splice(selected?active:points.length-1,1);
    active=points.length-1;
  }
  function down(e:PointerEvent) {
    if(e.button===1 || hand)return;
    e.stopPropagation();
    if(e.button!==0 || pointer!==null || (e.target as Element).closest("button,.palette"))return;
    e.preventDefault();
    pad.focus({preventScroll:true});
    const v=(e.target as SVGElement).dataset;
    const p=locate(e);
    if(v.i!==undefined) {
      const index=Number(v.i);
      if(!original.id && index===0 && points.length>=3 && !cubic){finish("polygon");return;}
      active=index;
      const start=clientPoint(pad,e), knot=xy(points[index]);
      grabOffset=[knot[0]-start.x,knot[1]-start.y];
    } else if(v.after!==undefined && points.length<64 && !cubic) {
      const i=Number(v.after);
      points.splice(i+1,0,p);active=i+1;
    } else if(mode==="freehand" && !points.length) {
      stroke=[p];active=-1;
    } else if(!original.id || (cubic && points.length<4)) {
      if(e.detail>1 && valid){finish();return;}
      if(points.length>=64 || (cubic && points.length===4))return;
      points.push(p);active=points.length-1;
    } else {active=-1;return;}
    pointer=e.pointerId;
    pad.setPointerCapture(pointer);
  }
  function move(e:PointerEvent) {
    if(pointer!==null && e.pointerId!==pointer)return;
    const p=locate(e);cursor=p;
    if(pointer===null)return;
    if(stroke.length) {
      if(stroke.length<4096 && separation(stroke[stroke.length-1],p)*factor>=2)stroke.push(p);
    } else if(selected) points[active]=p;
  }
  function up(e:PointerEvent) {
    if(e.pointerId!==pointer)return;
    if(pad.hasPointerCapture(pointer))pad.releasePointerCapture(pointer);
    pointer=null;
    grabOffset=[0,0];
    if(stroke.length) {
      points=simplifyPath(stroke,1.25/factor);
      stroke=[];mode="polyline";active=points.length-1;
    }
  }
  function key(e:KeyboardEvent) {
    if(e.code==="Space"){hand=true;return;}
    e.stopPropagation();
    if((e.target as Element).closest("button") && e.key==="Enter")return;
    if(e.key==="Escape") close();
    else if(e.key==="Enter") finish();
    else if(e.key==="Delete" || e.key==="Backspace" || (e.key==="z" && (e.ctrlKey||e.metaKey)))remove();
    else if(selected && e.key.startsWith("Arrow")){
      const d=e.shiftKey?10:1;
      points[active][0]+=e.key==="ArrowLeft"?-d:e.key==="ArrowRight"?d:0;
      points[active][1]+=e.key==="ArrowUp"?-d:e.key==="ArrowDown"?d:0;
    } else return;
    e.preventDefault();
  }
  function change(m:typeof mode) {
    if(mode===m)return;
    mode=m;
    if(m==="freehand")points=[];
    pad.focus({preventScroll:true});
  }
</script>

<!-- svelte-ignore a11y_no_noninteractive_element_interactions, a11y_no_noninteractive_tabindex (keyboard canvas with editable points) -->
<div class="pen" role="application" aria-label="Path editor" tabindex="0" bind:this={pad}
  onpointerdown={down} onpointermove={move} onpointerup={up} onpointercancel={up} onkeydown={key}
  onkeyup={e=>{if(e.code==="Space")hand=false}} onblur={()=>hand=false}>
  <svg width="100%" height="100%" aria-hidden="true">
    {#if cubic && path.length===4}
      <path d={`M ${path[0]} C ${path[1]} ${path[2]} ${path[3]}`}/>
      <polyline class="ghost" points={`${path[0]} ${path[1]}`}/>
      <polyline class="ghost" points={`${path[2]} ${path[3]}`}/>
    {:else if mode==="polygon"}
      <polygon points={track}/>
    {:else}
      <polyline points={track}/>
    {/if}
    {#if !original.id && cursor && path.length && !stroke.length && pointer===null && !(cubic && valid)}
      <polyline class="ghost" points={`${path[path.length-1]} ${xy(cursor)}`}/>
    {/if}
    {#if !stroke.length}
      {#each path as p,i}
        {@const q=path[(i+1)%path.length]}
        {#if !cubic && path.length<64 && (i<path.length-1 || mode==="polygon") && separation(p,q)>32}
          <circle class="insert" data-after={i} cx={(p[0]+q[0])/2} cy={(p[1]+q[1])/2} r="4"><title>Insert point</title></circle>
        {/if}
        <circle data-i={i} class:active={active===i} cx={p[0]} cy={p[1]} r={cubic && (i===1||i===2)?4:5}>
          <title>{i===0&&!original.id&&path.length>2&&!cubic?"Close shape":`Point ${i+1}`}</title>
        </circle>
      {/each}
    {/if}
  </svg>
  <div class="palette">
    <div class="pen-row">
      {#each [["polyline","Path"],["polygon","Polygon"],["bezier","Bézier"],["freehand","Pencil"]] as const as [k,label]}
        {#if k!=="freehand" || (!original.id && points.length===0)}
          <button type="button" class:on={mode===k} disabled={k==="bezier" && points.length>4}
            onclick={()=>change(k)}>{label}</button>
        {/if}
      {/each}
      <span class="split"></span>
      <button type="button" title="Remove point" disabled={!points.length} onclick={remove}><Icon name="trash" size={14}/></button>
      <button type="button" title="Cancel drawing (Esc)" aria-label="Cancel drawing" onclick={close}><Icon name="x" size={14}/></button>
      <button type="button" class="finish" disabled={!valid} onclick={()=>finish()}>Done</button>
    </div>
    <div class="hint">{hint} <span>{points.length} / {cubic?4:64}</span></div>
  </div>
</div>

<style>
  .pen {position:absolute;inset:0;outline:none;cursor:crosshair;touch-action:none;z-index:5}
  svg {position:absolute;inset:0;fill:none;stroke:#ff6479;stroke-width:2}
  polygon {fill:#f04b602a}
  circle {fill:#191c23;cursor:move;stroke:#fff;stroke-width:1.75}
  circle.active,circle:hover {fill:#f04b60}
  .insert {fill:#fff6;stroke:#fff8;cursor:copy}
  .ghost {stroke:#e6e9f4ad;stroke-dasharray:3 4;stroke-width:1.5}
  .palette {position:absolute;left:50%;bottom:14px;transform:translateX(-50%);width:max-content;max-width:96%;padding:6px;border-radius:10px;border:1px solid #393e49;background:#12151afc;cursor:default;box-shadow:0 6px 26px #0006}
  .pen-row {display:flex;flex-wrap:wrap;justify-content:center;align-items:center;gap:3px}
  .split {display:block;width:1px;margin:0 5px;height:18px;background:var(--line)}
  button {padding:5px 8px;display:inline-flex;font-size:12px;border:0;border-radius:6px;background:transparent;min-height:28px;align-items:center;color:#cad0d9}
  button:hover,button.on {background:#292e37;color:white}
  button.finish {background:#f04b60;color:white}
  .hint {color:#b0b7c3;font-size:11px;display:flex;align-items:center;justify-content:space-between;gap:8px;padding:4px 8px 1px}
  .hint span {font:11px var(--mono)}
</style>
