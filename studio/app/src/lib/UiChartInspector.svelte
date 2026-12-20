<script lang="ts">
  import type { UiNode } from "./ui_schema";
  import Icon from "./Icon.svelte";

  let { node, edit }: { node:UiNode; edit:(fn:(n:UiNode)=>void)=>void } = $props();
  const plot=$derived(node.plot??"area");
  const round=$derived(plot==="donut"||plot==="spokes");
  const line=$derived(plot==="line"||plot==="area");
  const rows=$derived(node.samples??[]);
  let pasted=$state("");
  let error=$state("");
  const palette=["#72DAB1","#88ACFF","#FFAB76","#B99DF8","#FFC969","#EC7087"];
  function colorAt(i:number) {
    const colors=node.colors;
    return (colors?.length ? colors[i%colors.length] : palette[i%palette.length]).slice(0,7);
  }
  function applyColor(i:number, value:string) {
    const colors=rows.map((_,j)=>j===i?value+"FF":colorAt(j)+"FF");
    edit(n=>n.colors=colors);
  }
  function append() {
    edit(n=>{
      const values=n.samples??=[];
      if(values.length>=128)return;
      values.push(values.at(-1)??10);
      if(n.compare?.length)n.compare.push(n.compare.at(-1)??0);
      if(n.options?.length)n.options.push("");
      if(n.colors?.length)n.colors.push(palette[(values.length-1)%palette.length]+"FF");
    });
  }
  function remove(i:number) {
    edit(n=>{
      for(const row of [n.samples,n.compare,n.colors,n.options])row?.splice(i,1);
      if(n.value!==undefined && n.value>0 && n.value>=i)n.value--;
    });
  }
  function paste(key:"samples"|"compare") {
    const values=pasted.trim().split(/[,;\s]+/).filter(Boolean).map(Number);
    if(!values.length||values.length>128||values.some(n=>!Number.isFinite(n)||Math.abs(n)>1e12)){
      error="Enter 1 to 128 numbers, separated by spaces or commas.";
      return;
    }
    edit(n=>{
      n[key]=values;
      if(key==="samples")n.value=Math.min(n.value??0,values.length-1);
    });
    pasted="";error="";
  }
  function setField(i:number, key:"samples"|"compare",value:number) {
    if(!Number.isFinite(value)||Math.abs(value)>1e12)return;
    edit(n=>{
      const values=n[key]??=[];
      while(values.length<=i)values.push(0);
      values[i]=value;
    });
  }
  function setLabel(i:number,label:string) {
    edit(n=>{
      const names=n.options??=[];
      while(names.length<=i) names.push("");
      names[i]=label;
      if(names.every(s=>!s))delete n.options;
    });
  }
</script>

<div class="chart-fields">
  <label>Chart type
    <select value={plot} onchange={e=>{
      const kind=e.currentTarget.value as UiNode["plot"];
      edit(n=>{
        const circular=kind==="donut"||kind==="spokes";
        if(round!==circular)n.thickness=circular?14:2;
        if(!circular&&kind!=="bars"&&kind!=="dots"&&(n.thickness??0)>6)n.thickness=2;
        if(kind==="bars"||kind==="dots")n.track_color??="#545967FF";
        n.plot=kind;
      })
    }}>
      <option value="area">Area</option><option value="line">Line</option>
      <option value="bars">Columns</option><option value="dots">Dot plot</option>
      <option value="donut">Donut</option><option value="spokes">Radial bars</option>
    </select>
  </label>
  <div class="twocol">
    {#if round||line}
      <label>Weight<input type="number" step=".5" min=".5" max="256" value={node.thickness??8}
        onchange={e=>edit(n=>n.thickness=Math.min(256,Math.max(.5,e.currentTarget.valueAsNumber||0)))}/></label>
    {/if}
    {#if !line}
      <label>Gap<input type="number" step=".5" min="0" max="32" value={node.segment_gap??2}
        onchange={e=>edit(n=>n.segment_gap=Math.min(32,Math.max(0,+e.currentTarget.value)))}/></label>
    {/if}
    {#if !round}
      <label>Grid lines<input type="number" step="1" min="0" max="12" value={node.grid_lines??0}
        onchange={e=>edit(n=>n.grid_lines=Math.min(12,Math.max(0,Math.round(+e.currentTarget.value))))}/></label>
    {:else}
      <label>Start angle<input type="number" value={node.start_angle??-90} onchange={e=>edit(n=>n.start_angle=+e.currentTarget.value)}/></label>
      <label>End angle<input type="number" value={node.end_angle??270} onchange={e=>edit(n=>n.end_angle=+e.currentTarget.value)}/></label>
    {/if}
  </div>
  {#if plot==="area"}
    <label>Fill opacity · {Math.round(100*(node.area_opacity??.38))}%
      <input type="range" min="0" max="1" step=".01" value={node.area_opacity??.38}
        oninput={e=>edit(n=>n.area_opacity=+e.currentTarget.value)}/>
    </label>
  {/if}
  <div class="twocol">
    {#if line}<label class="inline"><input type="checkbox" checked={node.smooth!==false} onchange={e=>edit(n=>n.smooth=e.currentTarget.checked)}/>Smooth</label>{/if}
    {#if plot==="donut"}<label class="inline"><input type="checkbox" checked={!!node.round_caps} onchange={e=>edit(n=>n.round_caps=e.currentTarget.checked)}/>Round ends</label>{/if}
    {#if plot==="bars"}<label class="inline"><input type="checkbox" checked={!!node.hatched} onchange={e=>edit(n=>n.hatched=e.currentTarget.checked)}/>Hatching</label>{/if}
    <label class="inline"><input type="checkbox" checked={node.markers!==false} onchange={e=>edit(n=>n.markers=e.currentTarget.checked)}/>Selection</label>
    <label class="inline"><input type="checkbox" checked={node.show_value!==false} onchange={e=>edit(n=>n.show_value=e.currentTarget.checked)}/>Readout</label>
    <label class="inline"><input type="checkbox" checked={!node.hide_label} onchange={e=>edit(n=>n.hide_label=!e.currentTarget.checked)}/>Labels</label>
  </div>
  <label>Caption<input value={node.label??""} oninput={e=>edit(n=>n.label=e.currentTarget.value)}/></label>
  <div class="twocol">
    <label>Number format<input value={node.format??""} placeholder="%.1f ms" oninput={e=>edit(n=>n.format=e.currentTarget.value)}/></label>
    <label>Selected index<input type="number" min="0" max={Math.max(0,rows.length-1)} value={node.value??0}
      onchange={e=>edit(n=>n.value=Math.max(0,Math.min(rows.length-1,Math.round(+e.currentTarget.value))))}/></label>
  </div>
  <div class="row"><strong>Data · {rows.length}</strong><button onclick={append} disabled={rows.length>=128}><Icon name="plus" size={13}/> Add sample</button></div>
  {#if rows.length}
    <div class="cells" class:comparison={line}>
      <span>{line?"":"Fill"}</span><span>Label</span><span>Value</span>{#if line}<span>Compare</span>{/if}<span></span>
      {#each rows as v,i}
        {#if !line}
          <input type="color" aria-label={`Color ${i+1}`} value={colorAt(i)} onchange={e=>applyColor(i,e.currentTarget.value)}/>
        {:else}
          <span>{i+1}</span>
        {/if}
        <input aria-label={`Label ${i+1}`} value={node.options?.[i]??""} onchange={e=>setLabel(i,e.currentTarget.value)}/>
        <input type="number" aria-label={`Sample ${i+1}`} step="any" value={v} onchange={e=>setField(i,"samples",e.currentTarget.valueAsNumber)}/>
        {#if line}<input type="number" aria-label={`Compare ${i+1}`} step="any" value={node.compare?.[i]??""} onchange={e=>setField(i,"compare",e.currentTarget.valueAsNumber)}/>{/if}
        <button title="Remove sample" aria-label={`Remove sample ${i+1}`} onclick={()=>remove(i)}><Icon name="x" size={12}/></button>
      {/each}
    </div>
  {/if}
  {#if line && node.compare?.length}<button onclick={()=>edit(n=>delete n.compare)}>Clear comparison</button>{/if}
  {#if !line && node.colors?.length}<button onclick={()=>edit(n=>delete n.colors)}>Use chart colors</button>{/if}
  <details>
    <summary>Paste values</summary>
    <textarea aria-label="Paste data" placeholder="28, 35, 18, 54, 46" rows="3" bind:value={pasted}></textarea>
    <div class="row"><button onclick={()=>paste("samples")}>Set values</button>{#if line}<button onclick={()=>paste("compare")}>Set comparison</button>{/if}</div>
    {#if error}<span role="alert">{error}</span>{/if}
  </details>
  <label>Series from script state<input placeholder="stats.samples" value={node.data_bind??""} onchange={e=>edit(n=>n.data_bind=e.currentTarget.value.trim())}/></label>
  {#if line}<label>Comparison from state<input placeholder="stats.previous" value={node.compare_bind??""} onchange={e=>edit(n=>n.compare_bind=e.currentTarget.value.trim())}/></label>{/if}
  <label>Selection writes to<input placeholder="Blank for read only" value={node.bind??""} onchange={e=>edit(n=>n.bind=e.currentTarget.value.trim())}/></label>
  <div>Click or drag in Preview to change the zero-based index. Script arrays override the samples above.</div>
</div>

<style>
  .chart-fields,.chart-fields label{display:flex;flex-direction:column;gap:6px;min-width:0}
  .chart-fields{gap:10px;font-size:12px;color:var(--muted)}
  .chart-fields input:not([type=checkbox]),.chart-fields select,.chart-fields textarea{width:100%;min-width:0;font:inherit;box-sizing:border-box}
  .chart-fields input[type=number]{appearance:textfield}
  .chart-fields input::-webkit-inner-spin-button{appearance:none}
  .chart-fields input[type=color]{height:26px;padding:1px;cursor:pointer}
  .chart-fields .inline,.row,.chart-fields button{display:flex;flex-direction:row;align-items:center;gap:4px}
  .row{justify-content:space-between}
  strong{color:var(--text);font-weight:550}
  .chart-fields button{justify-content:center;min-height:26px;padding:3px 6px;font-size:11.5px}
  .twocol,.cells{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:7px;align-items:center}
  .cells{grid-template-columns:25px minmax(0,1.3fr) minmax(0,1fr) 22px;gap:4px;max-height:204px;overflow:auto}
  .cells.comparison{grid-template-columns:18px repeat(3,minmax(0,1fr)) 22px}
  .cells span{font-size:10px}
  .cells input,.cells button{height:26px;padding:2px 4px;min-width:0}
  .cells button{border:0;background:transparent}
  .cells button:hover{background:#ff61721a}
  summary{cursor:pointer}
  textarea{margin:8px 0}
</style>
