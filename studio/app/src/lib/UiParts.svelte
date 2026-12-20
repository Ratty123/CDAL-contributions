<script lang="ts">
  import {library,previewPalette,partsPreview,columns,rows,type Part} from "./ui_components";
  import type {UiNode,UiTheme} from "./ui_schema";
  import {styleCompatible} from "./ui_components";
  import Icon from "./Icon.svelte";

  interface Props {
    parts:Part[];
    theme:UiTheme;
    query:string;
    add:(key:string)=>void;
    remove?:(key:string)=>void;
    target?:UiNode;
    category:string;
  }
  let {parts,query,add,remove,category,target,theme}:Props=$props();
  let src=$state("");
  const colors=$derived(JSON.stringify(previewPalette(theme)));
  $effect(()=>{
    const next=JSON.parse(colors) as ReturnType<typeof previewPalette>;
    let current=true;
    const token=setTimeout(()=>{
      void partsPreview(next).then(v=>{if(current)src=v});
    },80);
    return ()=>{current=false;clearTimeout(token)};
  });
  const groups=["Saved","Inputs","Sliders","Icons","Shapes","Dials","Charts"];
  const q=$derived(query.toLowerCase().trim());
  const matches=$derived([...parts,...library].filter(part=>{
    if(target && !styleCompatible(target,part.node)) return false;
    const categoryOk = category==="All" || part.group===category;
    return categoryOk && (!q || [part.key,part.title,part.group,part.node.kind,part.node.shape_kind,part.node.thumb,part.node.face,part.node.plot,part.node.icon].join(" ").toLowerCase().includes(q));
  }));
</script>

{#if !target && !matches.length && !["All","Basics"].includes(category)}
  <div class="empty">No {category.toLowerCase()} found</div>
{/if}
{#each groups as group}
  {@const items=matches.filter(p=>p.group===group)}
  {#if items.length}
    <div class="section">{group}<span>{items.length}</span></div>
    <div class="gallery" class:symbols={group==="Icons"} style:--swatch={theme.bg}>
      {#each items as item (item.key)}
        {@const i=library.findIndex(p=>p.key===item.key)}
        <div class="tile">
          <button type="button" class="part" aria-label={item.title} data-transfer={target ? undefined:item.key} data-component={item.key}
            title={target?`Apply ${item.title}`:`Drag ${item.title} onto the canvas or click to insert`} onclick={()=>add(item.key)}>
            {#if src && i>=0 && group==="Icons"}
              <span class="symbol" style:background-image={`url("${src}")`}
                style:background-size={`${columns*120}px ${rows*70}px`}
                style:background-position={`${14-60-120*(i%columns)}px ${14-35-70*Math.floor(i/columns)}px`}></span>
            {:else if src && i>=0}
              <span class="swatch" style:background-image={`url("${src}")`}
                style:background-size={`${columns*100}% ${rows*100}%`}
                style:background-position={`${100*(i%columns)/(columns-1)}% ${100*Math.floor(i/columns)/(rows-1)}%`}></span>
            {:else}
              <span class="swatch"><Icon name={i<0?"group":item.node.kind==="ring"?"dial":item.node.kind==="slider"?"slider":"layout"} size={22} stroke={1.6}/></span>
            {/if}
            {#if group!=="Icons"}<span class="caption">{item.title}</span>{/if}
          </button>
          {#if i<0 && remove}
            <button type="button" class="remove" title="Remove from library" onclick={()=>remove?.(item.key)}><Icon name="x" size={13}/></button>
          {/if}
        </div>
      {/each}
    </div>
  {/if}
{/each}
<style>
  .empty{color:var(--muted);font-size:12px;padding:20px;text-align:center}
  .section {display:flex;justify-content:space-between;align-items:center;font-size:12px;padding:12px 12px 6px;font-weight:600;color:#dce1ea}
  .section span {color:var(--muted);font-size:10px;font-weight:500}
  .gallery {display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:7px;padding:0 10px 4px}
  .symbols {grid-template-columns:repeat(auto-fit,minmax(34px,1fr));gap:5px}
  .symbols .part{display:grid;place-items:center;min-height:37px;background-color:var(--swatch)}
  .symbol{width:28px;height:28px;background-repeat:no-repeat;pointer-events:none}
  .tile {min-width:0;position:relative}
  .part {display:block;width:100%;padding:0;overflow:hidden;text-align:left;background:#191c23;border:1px solid #2b3039;border-radius:8px;cursor:grab;color:#cdd3dc}
  .part:not([data-transfer]) {cursor:pointer}
  .part:hover {border-color:#dc596b;background:#242630;color:#fff}
  .swatch {width:100%;aspect-ratio:12/7;display:grid;place-items:center;pointer-events:none;background-color:var(--swatch);background-repeat:no-repeat}
  .caption {display:block;padding:4px 8px 6px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:11.5px;font-weight:500}
  .remove {position:absolute;top:3px;right:3px;padding:3px;min-height:0;border:none;background:#0004}
</style>
