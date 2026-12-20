<script lang="ts">
  import {onMount} from "svelte";
  import { api, type UiPanelSnapshot } from "./api";
  import { generateUiJson } from "./ui_codegen";
  import { createModDesign,createDesignSample,createStarterUiDocument } from "./ui_theme_presets";
  import Icon from "./Icon.svelte";

  let { owner, name, panels, original, choose, inline=false }: {
    inline?:boolean; owner: string; name:string; panels:UiPanelSnapshot[]; original:string; choose:(raw:string)=>void;
  } = $props();

  let dialog=$state<HTMLDialogElement>();
  let active = $state("");
  let thumbs = $state<Record<string,string>>({});
  const choices = [
    {key:"photo",title:"Photo mode",detail:"Camera and framing controls"},
    {key:"world",title:"Time & weather",detail:"Daylight, weather and world speed"},
    {key:"wardrobe",title:"Wardrobe",detail:"Outfit shortcuts and auto-switching"},
    {key:"waypoint",title:"Waypoint",detail:"Marker settings and pin actions"},
    {key:"lens",title:"Lens",detail:"Aperture and focus presets"},
    {key:"mixer",title:"Mixer",detail:"Volume faders and profiles"},
    {key:"camera",title:"Camera Studio",detail:"Adaptive camera and time settings"},
    {key:"focus",title:"Focus",detail:"Subject tracking and smoothing"},
    {key:"performance",title:"Performance",detail:"Charts with editable sample data"},
  ] as const;
  type Design = typeof choices[number]["key"] | "blank";

  function draft(id:Design) {
    switch (id) {
      case "world": case "wardrobe": case "photo": case "lens": case "camera":
        return createModDesign(id,owner,panels);
      case "blank": return createStarterUiDocument(owner,name);
      default: return createDesignSample(id);
    }
  }
  let more=$state(false);
  async function load() {
    // Native thumbnails use the same document templates as the canvas.
    // Wait for each one to avoid contending with the full-resolution canvas.
    for(const {key} of choices.slice(0,more?choices.length:6)) {
      if((!inline&&!dialog?.open) || active!==owner || thumbs[key]) continue;
      const doc=draft(key);
      const surface=doc.surfaces[0];
      const width=Math.max(360,Math.round(surface.w*1.16));
      const height=Math.max(240,Math.round((surface.h||360)*1.12));
      try {
        const snap=await api.bsxOverlayRenderSnapshot({owner:"catalog",mode:"custom",width,height,ui_scale:100,
          custom_ui_json:generateUiJson(doc),panels_json:'{"ok":true,"panels":[]}'});
        if(snap.ok && snap.png_data_url) thumbs[key]=snap.png_data_url;
      } catch { /* The design is still available without the native preview helper. */ }
    }
  }

  function start(id:Design|"original") {
    choose(id==="original"?original:generateUiJson(draft(id)));
    if(!inline)dialog?.close();
  }
  onMount(()=>{if(inline){active=owner;void load()}});
  function show() {
    if(active!==owner) {active=owner;thumbs={};}
    more=false;
    dialog?.showModal();
    void load();
  }
</script>

{#snippet cards()}
  <div class="grid">
    {#each choices.slice(0,more?choices.length:6) as c}
      <button type="button" class="card" data-design={c.key} onclick={()=>start(c.key)}>
        <span class="sample">
          {#if thumbs[c.key]}
            <img src={thumbs[c.key]} alt=""/>
          {:else}
            <Icon name="layout" size={26}/>
          {/if}
        </span>
        <span class="meta"><strong>{c.title}</strong><span>{c.detail}</span></span>
      </button>
    {/each}
  </div>
  <button class="extra" aria-expanded={more} onclick={()=>{more=!more;if(more)void load()}}>
    {more?"Fewer templates":"More templates"}
  </button>
{/snippet}
{#snippet blank()}
  <button type="button" aria-label="Blank canvas" data-design="blank" class="blank" onclick={()=>start("blank")}>
    <Icon name="plus" size={15}/>Blank canvas
  </button>
{/snippet}
{#if inline}
  {@render blank()}
  {@render cards()}
{:else}
<button type="button" class="new" title="Start a new design or reopen the saved layout" onclick={show}><Icon name="plus" size={15}/>New design</button>
<dialog bind:this={dialog} aria-labelledby="create-title">
  <header>
    <div class="intro"><h2 id="create-title">New design</h2><p>Choose a starting point. Use Undo to return to your work.</p></div>
    {@render blank()}
    <button class="close" type="button" aria-label="Close design picker" onclick={()=>dialog?.close()}><Icon name="x" size={18}/></button>
  </header>
  {@render cards()}
  <footer>
    {#if original}<button type="button" onclick={()=>start("original")}>Open saved design</button>{/if}
  </footer>
</dialog>
{/if}
<style>
  .new, footer button {display:inline-flex;align-items:center;gap:6px;white-space:nowrap}
  dialog {width:min(904px,92vw); max-height:92vh;overflow:auto;box-sizing:border-box;padding:21px 22px 18px;
    color:#f1f3f6;border:1px solid #343943;background:#15181e;box-shadow:0 12px 62px #0008;border-radius:16px}
  dialog::backdrop {background:#080b10b0}
  header,footer {display:flex;align-items:center;justify-content:space-between;gap:12px}
  h2 {margin:0;font:600 19px/1.35 "Segoe UI",sans-serif;letter-spacing:-.3px}
  p {color:#b4bdcb;font-size:12px;margin:5px 0 0}
  .grid {display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:14px;margin:19px 0}
  .grid .card {display:flex;flex-direction:column;align-items:stretch;overflow:hidden;padding:0;gap:0;min-width:0;
    border-radius:11px;border:1px solid #323844;background:#1a1e26;color:#f1f3f6;text-align:left}
  .card:hover,.card:focus-visible {border-color:#f35c70;background:#242833}
  .sample {height:clamp(124px,24vh,222px);background:#0b0e13;color:#5a6373;display:grid;place-items:center;overflow:hidden;grid-template-rows:100%}
  .intro{flex:1}
  .blank{display:inline-flex;align-items:center;gap:7px;padding:8px 12px;border-radius:8px;font-size:12px;
         color:var(--text);background:var(--bg);border:1px solid var(--line);white-space:nowrap}
  .blank:hover{background:#ffffff09}
  .extra {color:#b4bdcb;background:transparent;border:0;padding:6px 2px}
  .extra:hover{color:white}
  footer{float:right}
  @media(max-width:780px){.grid{grid-template-columns:repeat(2,minmax(0,1fr))}}
  .sample img {width:100%;height:100%;object-fit:contain}
  .meta {padding:10px 14px;display:flex;flex-direction:column;gap:3px;white-space:normal}
  .meta strong {font-size:14px;font-weight:600}
  .meta span {color:#b3bcca;font-size:11.5px}
  footer button {border-radius:7px;min-height:32px;padding:4px 11px}
  .close {border:0;background:transparent;color:#c2c8d1}
</style>
