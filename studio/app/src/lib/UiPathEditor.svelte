<script lang="ts">
  import type { UiNode } from "./ui_schema";
  type Point = [number, number];
  let { node, edit }: { node: UiNode; edit: (fn:(n:UiNode)=>void)=>void } = $props();
  let active = $state(0);
  let drag = $state(-1);
  const w = $derived(Math.max(1,node.w ?? 96));
  const h = $derived(Math.max(1,node.h ?? 96));
  const curve = $derived(node.shape_kind === "bezier");
  const closed = $derived(node.shape_kind === "polygon");
  const points = $derived.by((): Point[] => {
    if (node.points?.length) return node.points.map(p=>Array.isArray(p) ? [p[0],p[1]] : [p.x,p.y]);
    const count=Math.max(3,Math.min(32,node.sides ?? 6));
    return Array.from({length:count},(_,i)=>{
      const a=i*2*Math.PI/count-Math.PI/2;
      return [+(w*(1+Math.cos(a))/2).toFixed(2),+(h*(1+Math.sin(a))/2).toFixed(2)];
    });
  });
  const selected=$derived(Math.min(active, points.length-1));
  const path=$derived(points.map((p,i)=>(i===0?"M":curve?(i===1?"C":" "):"L")+p.join(",")).join(" ")+(closed?"Z":""));
  function write(ps:Point[]) {edit(n=>{n.points=ps;delete n.sides;});}
  function move(i:number,x:number,y:number) {
    const next=points.slice();
    next[i]=[x,y].map(n=>Math.max(-16384,Math.min(16384,Math.round(n*10)/10))) as Point;
    write(next);
  }
  function pointer(e: PointerEvent & {currentTarget:SVGSVGElement}) {
    if (drag<0 || drag>=points.length) return;
    const ctm=e.currentTarget.getScreenCTM();
    if (!ctm) return;
    const p=new DOMPoint(e.clientX,e.clientY).matrixTransform(ctm.inverse());
    move(drag,Math.max(0,Math.min(w,p.x)),Math.max(0,Math.min(h,p.y)));
  }
  function insert() {
    const next=points.slice(), a=points[selected], b=points[selected+1] ?? (closed?points[0]:[w,h/2]);
    next.splice(selected+1,0,[(a[0]+b[0])/2,(a[1]+b[1])/2]);
    active=selected+1;
    write(next);
  }
</script>

<div class="points">
  <svg role="group" aria-label="Path editor" viewBox={`${-w*.08} ${-h*.15} ${w*1.16} ${h*1.30}`}
    onpointerdown={(e)=>{
      const i=(e.target as SVGElement).getAttribute("data-point");
      if(i===null)return;
      active=drag=+i;
      e.currentTarget.setPointerCapture(e.pointerId);
    }} onpointermove={pointer} onlostpointercapture={()=>drag=-1} onpointerup={()=>drag=-1}>
    <rect x="0" y="0" width={w} height={h} fill="#ffffff04" stroke="#525961" vector-effect="non-scaling-stroke" />
    {#if curve && points.length===4}
      <path d={`M${points[0]} L${points[1]} M${points[2]} L${points[3]}`} stroke="#8C949E" stroke-dasharray="3,3" vector-effect="non-scaling-stroke"/>
    {/if}
    <path d={path} fill={closed && node.filled!==false ? "#ff58642b":"none"} stroke="#ff6175" stroke-width="2" vector-effect="non-scaling-stroke"/>
    {#each points as p,i}
      <circle data-point={i} cx={p[0]} cy={p[1]} r={Math.max(w/220,h/106)*4}
        stroke="#101218" stroke-width="1.5" vector-effect="non-scaling-stroke" fill={i===selected?"#ff5066":"#edf0f7"}/>
    {/each}
  </svg>
  {#if points[selected]}
    <div class="coords">
      <label>Point<select value={selected} onchange={e=>active=+e.currentTarget.value}>
        {#each points as _,i}<option value={i}>{curve?["Start","Handle 1","Handle 2","End"][i]:i+1}</option>{/each}
      </select></label>
      <label>X<input type="number" step=".1" value={points[selected][0]} onchange={e=>move(selected,+e.currentTarget.value,points[selected][1])}/></label>
      <label>Y<input type="number" step=".1" value={points[selected][1]} onchange={e=>move(selected,points[selected][0],+e.currentTarget.value)}/></label>
    </div>
    {#if !curve}
      <div class="actions">
        <button type="button" disabled={points.length>=64} onclick={insert}>+ Point</button>
        <button type="button" disabled={points.length<=(closed?3:2)} onclick={()=>{const i=selected;active=Math.max(i-1,0);write(points.filter((_,idx)=>idx!==i));}}>Remove point</button>
      </div>
    {/if}
  {/if}
</div>

<style>
  .points{display:grid;gap:6px;min-width:0}
  svg{display:block;width:100%;height:138px;background:#0b0e13;touch-action:none;border:1px solid #2a3039;border-radius:4px}
  circle{cursor:grab}circle:hover{stroke:#fff}
  .coords,.actions{display:grid;grid-template-columns:1.2fr 1fr 1fr;gap:5px}
  .actions{grid-template-columns:1fr 1fr}
  label{display:grid;gap:3px;font-size:11px;color:#a6adb7}
  label,input,select{min-width:0;width:100%}
</style>
