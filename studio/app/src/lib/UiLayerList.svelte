<script module lang="ts">
  export type LayerAction = "up" | "down" | "top" | "bottom" | "rename" | "show" | "lock" | "copy" | "delete" | "save";
</script>
<script lang="ts">
  import Icon from "./Icon.svelte";
  import { layerTitle } from "./ui_layers";
  import { isContainerNode, type UiNode } from "./ui_schema";

  interface Props {
    nodes: UiNode[];
    selected: string[];
    select: (id:string, add:boolean)=>void;
    action: (id:string, type:LayerAction, text?:string)=>void;
  }
  let {nodes,selected,select,action}: Props=$props();
  let folded=$state<Record<string,boolean>>({});
  let editing=$state("");
  let filter=$state("");
  const q=$derived(filter.trim().toLowerCase());

  function matches(n:UiNode):boolean {
    return !q || [n.id,n.kind,layerTitle(n)].join(" ").toLowerCase().includes(q) || !!n.children?.some(matches);
  }
  function icon(n:UiNode) {
    if (isContainerNode(n)) return n.kind==="stack"?"layers":n.kind==="grid"?"grid":"group";
    if (n.kind==="shape") return n.shape_kind==="circle"?"circle":n.shape_kind==="rect"?"square":"activity";
    if (n.kind==="chart") return n.plot==="bars"||n.plot==="dots" ? "chart" : n.plot==="donut"||n.plot==="spokes" ? "circle" : "activity";
    const names:Record<string,string>={icon:"star",segmented:"horizontal",heading:"text",label:"text",button:"action",image:"image",
      ring:"dial",slider:"slider",checkbox:"check",toggle:"switch",divider:"horizontal",bar:"slider",radial_menu:"dial"};
    return names[n.kind]??"layout";
  }
  function collapsed(n:UiNode) {
    return folded[n.id] ?? (n.kind==="stack" && !!n.children?.length &&
      n.children.every(c=>c.kind==="shape") && !n.children.some(c=>selected.includes(c.id)));
  }
  function commit(id:string, name:string) {
    if (id!==editing) return;
    editing="";
    action(id,"rename",name.trim());
  }
  function focusName(node:HTMLInputElement) { node.focus(); node.select(); }
</script>

{#snippet rows(list:UiNode[],depth:number,ancestorLocked:boolean)}
  {#each list.filter(matches) as n (n.id)}
    {@const locked=ancestorLocked||!!n.locked}
    {@const group=isContainerNode(n)}
    {@const name=layerTitle(n)}
    {@const on=selected.includes(n.id)}
    <div class="layer" class:on class:dim={n.hidden} class:locked
      data-layer={n.id} data-container={group?"yes":undefined}
      style:padding-left={`${Math.min(depth,6)*12+3}px`}
      role="group" aria-label={name}>
      {#if group}
        <button class="tiny expand" class:opened={!collapsed(n)} title={collapsed(n)?"Expand":"Collapse"}
          aria-expanded={!collapsed(n)} onclick={()=>folded[n.id]=!collapsed(n)}><Icon size={12} name="chevron"/></button>
      {:else}<span class="space"></span>{/if}
      {#if editing===n.id}
        <input aria-label="Layer name" value={name} maxlength="64" use:focusName
          onblur={e=>commit(n.id,e.currentTarget.value)}
          onkeydown={e=>{
            if(e.key==="Enter") commit(n.id,e.currentTarget.value);
            if(e.key==="Escape") editing="";
          }}/>
      {:else}
        <button class="name" title={name+" · "+n.kind+(locked?" · Locked":"")} aria-pressed={on}
          data-transfer={locked?undefined:"layer:"+n.id}
          onclick={e=>select(n.id,e.shiftKey||e.ctrlKey||e.metaKey)}
          ondblclick={()=>{if(!locked)editing=n.id}}
          onkeydown={e=>{if(e.key==="F2"&&!locked) editing=n.id}}>
          <Icon name={icon(n)} size={14} stroke={1.7}/>
          <span>{name}</span>
          {#if n.bind_widget||n.action_widget}<b title="Bound to a mod control"></b>{/if}
        </button>
        <button class="tiny control" class:show={locked} title={locked?"Unlock layer":"Lock layer"}
          disabled={ancestorLocked} onclick={()=>action(n.id,"lock")}><Icon name={locked?"lock":"unlock"} size={13}/></button>
        <button class="tiny control" class:show={n.hidden} disabled={locked||n.kind==="tab"}
          title={n.hidden?"Show layer":"Hide layer"} onclick={()=>action(n.id,"show")}><Icon name={n.hidden?"eyeOff":"eye"} size={14}/></button>
      {/if}
    </div>
    {#if n.children && (!collapsed(n)||q)}
      {@render rows(n.children,depth+1,locked)}
    {/if}
  {/each}
{/snippet}

<label class="filter"><Icon name="search" size={14}/><input aria-label="Filter layers" placeholder="Find a layer" bind:value={filter}/></label>
<div class="list">
  {@render rows(nodes,0,false)}
  {#if !nodes.some(matches)}<div class="empty">No matching layers</div>{/if}
</div>
<style>
  .filter {display:flex;align-items:center;margin:4px 8px 8px;padding:0 9px;border-radius:6px;gap:6px;color:var(--muted);background:#ffffff06;border:1px solid var(--line)}
  .filter:focus-within {border-color:#b9465d}
  .filter input {font-size:12px;padding:6px 0;min-width:0;flex:1;background:none;outline:none;border:none;box-shadow:none}
  .list {padding:0 6px 10px}
  .layer {display:flex;align-items:center;border-radius:5px;height:30px;padding-right:3px;color:#c6cbd3}
  .layer.dim {color:#707988}
  .layer.locked .name {cursor:default}
  .layer:hover {background:#ffffff08}
  .layer.on {background:#f04b6021;color:#ff8795}
  .layer:global([data-drop=above]) {box-shadow:0 -1.5px #f04b60}
  .layer:global([data-drop=below]) {box-shadow:0 1.5px #f04b60}
  .layer:global([data-drop=inside]) {outline:1px solid #f04b60}
  .layer button {border:none;background:none;display:inline-flex;align-items:center;color:inherit;padding:0;box-shadow:none;height:26px;min-height:0}
  .layer button:focus-visible {outline:1px solid #ff7187}
  .layer input {width:50px;flex:1;height:24px;padding:2px 6px;font-size:12px}
  .name {flex:1;min-width:0;gap:7px;cursor:grab;justify-content:flex-start;font-weight:450;font-size:12px}
  .name span {white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
  .name b {width:5px;height:5px;background:#62c7b1;border-radius:50%;margin-left:auto;margin-right:4px;flex-shrink:0}
  .name :global(svg) {flex-shrink:0;opacity:.8}
  .tiny,.space {min-width:18px;width:18px;justify-content:center;flex:none}
  .tiny:hover:not(:disabled) {color:white;background:#ffffff0b}
  .opened :global(svg) {transform:rotate(90deg)}
  .control {opacity:0}
  .control.show,.layer:hover .control,.layer:focus-within .control,.layer.on .control {opacity:.85}
  .empty {font-size:12px;color:var(--muted);text-align:center;padding:12px}
</style>
