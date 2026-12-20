<script lang="ts">
  import UiChartInspector from "./UiChartInspector.svelte";
  import glyphs from "../../../../bsx/overlay/layouts/icons.json";
  import UiPathEditor from "./UiPathEditor.svelte";
  import UiParts from "./UiParts.svelte";
  import {applyAppearance, library, styleCompatible} from "./ui_components";
  import Icon from "./Icon.svelte";
  import type { UiAssetEntry, UiPanelSnapshot } from "./api";
  import { buildControlTreeRows, stripImGuiId } from "./ui_skin";
  import {
    UI_ANCHORS,
    UI_ANIMATION_ENTERS,
    UI_BUTTON_VARIANTS,
    UI_SHAPE_KINDS,
    UI_SURFACE_KINDS,
    composeHexAlpha,
    findNodeInSurface,
    findSurface,
    parseHexColor,
    sanitizeUiId,
    type UiAnchor,
    type UiAnimationEnter,
    type UiBadgeVariant,
    type UiButtonVariant,
    type UiDocument,
    type UiImageFit,
    type UiNode,
    type UiNineSlice,
    type UiSelection,
    type UiShapeKind,
    type UiStyleOverride,
    type UiSurface,
    type UiSurfaceKind,
  } from "./ui_schema";
  import {UI_THEME_PRESETS, activePalette, paintRoles, isPaintRole, paintHex} from "./ui_palette";

  interface Props {
    embedded?: boolean;
    locked?: boolean;
    doc: UiDocument;
    selection: UiSelection;
    modOwner?: string;
    modPanels?: UiPanelSnapshot[];
    assets?: UiAssetEntry[];
    assetUrls?: Record<string, string>;
    assetsBusy?: boolean;
    onImportAsset?: () => Promise<UiAssetEntry | null>;
    onApplyPreset: (presetId: string) => void;
    onUpdateDoc: (mutator: (doc: UiDocument) => void) => void;
    onDuplicateNode: (surfaceId: string, nodeId: string) => void;
    onDeleteNode: (surfaceId: string, nodeId: string) => void;
    onMoveNode: (surfaceId: string, nodeId: string, dir: -1 | 1) => void;
  }

  let {
    embedded = false,
    locked=false,
    doc,
    selection,
    modOwner = "",
    modPanels = [],
    assets = [],
    assetUrls = {},
    assetsBusy = false,
    onImportAsset,
    onApplyPreset,
    onUpdateDoc,
    onDuplicateNode,
    onDeleteNode,
    onMoveNode,
  }: Props = $props();

  type InspectorTab = "layout" | "widget" | "style" | "fonts" | "bind";
  let activeTab = $state<InspectorTab>("layout");

  const selectedSurface = $derived.by<UiSurface | null>(() => {
    if (selection.kind === "surface") return findSurface(doc, selection.surfaceId);
    if (selection.kind === "node") return findSurface(doc, selection.surfaceId);
    return null;
  });

  const selectedNodeLoc = $derived.by(() => {
    if (selection.kind !== "node" || !selectedSurface) return null;
    return findNodeInSurface(selectedSurface, selection.nodeId);
  });

  let showStyles = $state(false);
  const selectedNode = $derived<UiNode | null>(selectedNodeLoc?.node ?? null);
  const inStackContainer = $derived(selectedNodeLoc?.parent?.kind === "stack" || (!selectedNodeLoc?.parent && !!selectedNode?.floating));

  interface BindableControlGroup {
    panelTitle: string;
    items: Array<{
      ref: string;
      label: string;
      kind: string;
    }>;
  }

  const bindableControlGroups = $derived.by<BindableControlGroup[]>(() => {
    if (!modPanels.length) return [];
    const rows = buildControlTreeRows(modPanels);
    const byPanel = new Map<number, BindableControlGroup>();
    const groups: BindableControlGroup[] = [];
    for (const p of modPanels) {
      const g: BindableControlGroup = {
        panelTitle: stripImGuiId(p.title) || `Panel ${p.panel_id}`,
        items: [],
      };
      byPanel.set(p.panel_id, g);
      groups.push(g);
    }
    for (const r of rows) {
      if (r.isContainer || r.widget.kind_name === "separator" || r.widget.kind_name === "separator_text") {
        continue;
      }
      const panel = modPanels.find((p) => p.panel_id === r.panelId);
      const ownerPrefix = panel?.owner || modOwner;
      const ref = ownerPrefix ? `${ownerPrefix}::${r.widget.key}` : r.widget.key;
      const g = byPanel.get(r.panelId);
      if (g) {
        g.items.push({
          ref,
          label: `${r.displayLabel} (${r.widget.kind_name})`,
          kind: r.widget.kind_name,
        });
      }
    }
    return groups.filter((g) => g.items.length > 0);
  });

  let previousKind: UiSelection["kind"] | undefined;
  let inspectorBody = $state<HTMLDivElement>();
  $effect(() => {
    const kind = selection.kind;
    if (kind !== previousKind) {
      activeTab = kind === "theme" ? "style" : kind === "node" ? "widget" : "layout";
      previousKind = kind;
    }
  });
  $effect(() => {
    void activeTab;
    if (selection.kind === "node") void selection.nodeId;
    if (inspectorBody) inspectorBody.scrollTop = 0;
  });

  function numInput(val: string, fallback: number): number {
    if (val.trim() === "") return fallback;
    const n = Number(val);
    return Number.isFinite(n) ? n : fallback;
  }

  function optNumInput(val: string): number | undefined {
    if (val.trim() === "") return undefined;
    const n = Number(val);
    return Number.isFinite(n) ? n : undefined;
  }

  function editSelectedSurface(fn: (s: UiSurface) => void) {
    if (!selectedSurface) return;
    const sid = selectedSurface.id;
    onUpdateDoc((d) => {
      const s = findSurface(d, sid);
      if (s) fn(s);
    });
  }

  function editSelectedNode(fn: (n: UiNode) => void) {
    if (selection.kind !== "node") return;
    const sid = selection.surfaceId;
    const nid = selection.nodeId;
    onUpdateDoc((d) => {
      const s = findSurface(d, sid);
      const loc = s ? findNodeInSurface(s, nid) : null;
      if (loc) fn(loc.node);
    });
  }

  function editActiveStyle(fn: (st: UiStyleOverride) => void) {
    if (selection.kind === "node") {
      editSelectedNode((n) => {
        if (!n.style) n.style = {};
        fn(n.style);
      });
    } else if (selection.kind === "surface") {
      editSelectedSurface((s) => {
        if (!s.style) s.style = {};
        fn(s.style);
      });
    }
  }

  function clearActiveStyle() {
    if (selection.kind === "node") {
      editSelectedNode((n) => {
        delete n.style;
      });
    } else if (selection.kind === "surface") {
      editSelectedSurface((s) => {
        delete s.style;
      });
    }
  }

  function getActiveStyle(): UiStyleOverride {
    if (selection.kind === "node") return selectedNode?.style ?? {};
    if (selection.kind === "surface") return selectedSurface?.style ?? {};
    return {};
  }

  function anchorLabel(a: UiAnchor): string {
    return a[0].toUpperCase()+a.slice(1).replaceAll("_"," ");
  }

  function addFont() {
    onUpdateDoc((d) => {
      const idx = d.fonts.length + 1;
      d.fonts.push({ id: `font_${idx}`, file: "fonts/CustomFont.ttf", size: 15 });
    });
  }

  function removeFont(idx: number) {
    onUpdateDoc((d) => {
      d.fonts.splice(idx, 1);
    });
  }

  function setNineSlice(target: "theme" | "style" | "node", next: UiNineSlice | undefined) {
    if (target === "theme") {
      onUpdateDoc((d) => {
        if (next) d.theme.nine_slice = next;
        else delete d.theme.nine_slice;
      });
    } else if (target === "node") {
      editSelectedNode((n) => {
        if (next) n.nine_slice = next;
        else delete n.nine_slice;
      });
    } else {
      editActiveStyle((st) => {
        if (next) st.nine_slice = next;
        else delete st.nine_slice;
      });
    }
  }

  function resolveAssetThumb(path: string | undefined): string | null {
    if (!path) return null;
    if (assetUrls[path]) return assetUrls[path];
    const base = path.split(/[\\/]/).pop() ?? "";
    if (base && assetUrls[base]) return assetUrls[base];
    const hit = assets.find((a) => a.rel_path === path || a.name === path || a.name === base);
    return hit?.data_url ?? null;
  }

  async function importAndAssignAsset(onPick: (relPath: string) => void) {
    if (!onImportAsset) return;
    const entry = await onImportAsset();
    if (entry) onPick(entry.rel_path);
  }

  const activeStyle = $derived(getActiveStyle());
</script>

{#snippet colorAlphaRow(label: string, value: string | undefined, fallback: string, onSet: (hex8: string) => void, onClear?: () => void)}
  {@const canLink = selection.kind!=="theme" && label!=="9-Slice Tint" && label!=="Default Color"}
  {@const parsed = parseHexColor(paintHex(value,doc.theme), paintHex(fallback,doc.theme))}
  {@const hex = composeHexAlpha(parsed.hex6,parsed.alpha)}
  <div class="ins-col-row">
    <div class="ins-row-head">
      <span class="ins-lbl">{label}</span>
      {#if canLink}
        <select class="paint-link" aria-label={label+" color source"}
          title="Follow a theme color or keep a fixed value"
          value={isPaintRole(value) ? value : value ? "fixed" : ""}
          onchange={e=>{
            const v=e.currentTarget.value;
            if(v==="") onClear?.();
            else onSet(isPaintRole(v)?v:hex);
          }}>
          {#if onClear || !value}<option disabled={!onClear} value="">Inherit</option>{/if}
          <option value="fixed">Fixed</option>
          {#each Object.entries(paintRoles) as [key,title]}
            <option value={key}>{title}</option>
          {/each}
        </select>
      {/if}
      {#if value && onClear}
        <button type="button" class="link-mini" onclick={onClear}>reset</button>
      {/if}
    </div>
    <div class="ins-color-controls">
      <input
        type="color"
        class="ins-color-pick"
        value={parsed.hex6}
        oninput={(e) => onSet(composeHexAlpha((e.currentTarget as HTMLInputElement).value, parsed.alpha))}
      />
      <input
        type="text"
        class="mono ins-hex-inp" aria-label={label+" hex"}
        value={isPaintRole(value) ? hex : value ?? ""}
        placeholder={paintHex(fallback,doc.theme)}
        onchange={(e) => {
          const raw = (e.currentTarget as HTMLInputElement).value.trim();
          if (!raw && onClear) onClear();
          else if ((canLink && isPaintRole(raw)) || /^#?(?:[a-f0-9]{6}|[a-f0-9]{8})$/i.test(raw)) {
            const normalized=isPaintRole(raw) ? raw : "#"+raw.replace(/^#/,"").toUpperCase();
            if(normalized!==hex) onSet(normalized);
          } else e.currentTarget.value=hex;
        }}
      />
      <input
        type="range"
        class="ins-alpha-rng"
        min="0"
        max="1"
        step="0.02"
        title={`Alpha: ${Math.round(parsed.alpha * 100)}%`}
        value={parsed.alpha}
        oninput={(e) => onSet(composeHexAlpha(parsed.hex6, Number((e.currentTarget as HTMLInputElement).value)))}
      />
      <span class="mono ins-alpha-pct">{Math.round(parsed.alpha * 100)}%</span>
    </div>
  </div>
{/snippet}

{#snippet assetPickerField(label: string, value: string, placeholder: string, onSet: (relPath: string) => void, onClear?: () => void)}
  {@const thumb = resolveAssetThumb(value)}
  <div class="ins-asset-pick">
    <div class="ins-row-head">
      <span class="ins-lbl">{label}</span>
      <div class="ins-inline-acts">
        {#if onImportAsset}
          <button
            type="button"
            class="small"
            disabled={assetsBusy}
            onclick={() => void importAndAssignAsset(onSet)}
          >
            {assetsBusy ? "..." : "Pick / Import"}
          </button>
        {/if}
        {#if value && onClear}
          <button type="button" class="link-mini" onclick={onClear}>clear</button>
        {/if}
      </div>
    </div>
    <div class="ins-asset-row">
      {#if thumb}
        <img class="ins-asset-thumb" src={thumb} alt={value} />
      {:else}
        <div class="ins-asset-thumb empty mono">IMG</div>
      {/if}
      {#if assets.length > 0}
        <select
          class="ins-asset-sel mono"
          value={value}
          onchange={(e) => onSet((e.currentTarget as HTMLSelectElement).value)}
        >
          <option value="">(none)</option>
          {#if value && !assets.some((a) => a.rel_path === value)}
            <option value={value}>{value}</option>
          {/if}
          {#each assets as a (a.rel_path)}
            <option value={a.rel_path}>{a.name}</option>
          {/each}
        </select>
      {:else}
        <input
          class="mono"
          {value}
          {placeholder}
          oninput={(e) => onSet((e.currentTarget as HTMLInputElement).value)}
        />
      {/if}
    </div>
  </div>
{/snippet}

{#snippet reflow(node: UiNode)}
  {@const grid = node.kind === "grid"}
  {@const width = node.min_column_width ?? 0}
  {@const gap = node.style?.gap ?? node.spacing ?? doc.theme.spacing}
  <label class="ins-inline-chk">
    <input type="checkbox" checked={width > 0}
      onchange={(e) => editSelectedNode(n => n.min_column_width = e.currentTarget.checked ? (grid ? 240 : 160) : 0)} />
    <span>Stack on resize</span>
  </label>
  {#if width > 0}
    <label class="ins-field">
      <span>Min column width (px)</span>
      <input type="number" min="16" max="4096" step="1" value={width}
        onchange={(e) => editSelectedNode(n => n.min_column_width = Math.round(Math.max(16, Math.min(4096, numInput(e.currentTarget.value, width)))))} />
    </label>
    <div class="ins-muted-note">
      {#if grid}
        {@const count = node.style?.columns ?? node.columns ?? 2}
        {count} {count === 1 ? "column needs" : "columns need"} {Math.ceil(width * count + gap * (count - 1))} px inside the grid. Fewer fit as the window narrows.
      {:else}
        Controls wrap in order. Fixed widths take priority. Flex weights share the remaining space.
      {/if}
    </div>
  {/if}
{/snippet}

{#snippet meterStyle(node: UiNode)}
  <div class="ins-grid-2">
    <label class="ins-field" title="1 is linear. Increase for more precision near the minimum, decrease for precision near the maximum.">
      Response curve
      <input type="number" step="0.125" min="0.125" max="8" value={node.response??1}
        onchange={e=>editSelectedNode(n=>n.response=Math.max(.125,Math.min(8,+e.currentTarget.value||1)))}/>
    </label>
    <label class="ins-chk"><input type="checkbox" checked={node.reverse??false}
      onchange={e=>editSelectedNode(n=>n.reverse=e.currentTarget.checked)}/>Reverse</label>
  </div>
  {#if node.kind==="ring"}
    <div class="ins-grid-2">
      <label class="ins-field">Dial material
        <select value={node.face??"plain"} onchange={(e)=>editSelectedNode(n=>{
          n.face=e.currentTarget.value as UiNode["face"];delete n.src;
          if(n.face!=="plain"&&n.pointer==="dot")n.pointer="line";
        })}>
          <option value="plain">Flat</option>
          <option value="iris">Moving iris</option>
        </select>
      </label>
      <label class="ins-field">Pointer
        <select value={node.pointer??"dot"} onchange={(e)=>editSelectedNode(n=>n.pointer=e.currentTarget.value as UiNode["pointer"])}>
          <option value="dot">Dot</option><option value="line">Index</option><option value="needle">Needle</option><option value="none">None</option>
        </select>
      </label>
    </div>
    <label class="ins-inline-chk"><input type="checkbox" checked={!!node.round_caps}
      onchange={(e)=>editSelectedNode(n=>n.round_caps=e.currentTarget.checked)}/>Round arc ends</label>
    {#if node.face==="iris"}
      <label class="ins-field">Blades<input type="number" min="4" max="16" value={node.blades??8}
        onchange={e=>editSelectedNode(n=>n.blades=Math.min(16,Math.max(4,Math.round(+e.currentTarget.value))))}/></label>
    {/if}
  {:else}
    <label class="ins-field">Track design
      <select value={node.track_style??"solid"} onchange={e=>editSelectedNode(n=>n.track_style=e.currentTarget.value as UiNode["track_style"])}>
        <option value="solid">Continuous</option><option value="bipolar">Bipolar</option><option value="wave">Waveform</option>
        <option value="ruler">Ruler</option><option value="segments">Segments</option><option value="dots">Dots</option>
      </select>
    </label>
  {/if}
  <label class="ins-inline-chk"><input type="checkbox" checked={!node.hide_label}
    onchange={e=>editSelectedNode(n=>n.hide_label=!e.currentTarget.checked)}/>Show label</label>
  {#if node.kind==="ring"||["dots","wave","segments","ruler"].includes(node.track_style??"")}
    <div class="ins-grid-2">
      <label class="ins-field">Segments<input type="number" min="0" max="128" value={node.segments??(node.kind==="ring"?0:28)}
        onchange={e=>editSelectedNode(n=>n.segments=Math.max(0,Math.min(128,Math.round(+e.currentTarget.value))))}/></label>
      <label class="ins-field">Gap<input type="number" min="0" max="20" step=".5" value={node.segment_gap??2}
        onchange={e=>editSelectedNode(n=>n.segment_gap=Math.max(0,Math.min(20,+e.currentTarget.value)))}/></label>
    </div>
  {/if}
  <label class="ins-field">{node.kind==="ring"?"Pointer size":"Thumb size"}<input type="number" min="0" max="64" step=".5" placeholder="Auto"
    value={node.thumb_size??""} onchange={(e)=>editSelectedNode(n=>n.thumb_size=optNumInput(e.currentTarget.value))}/></label>
  {@render colorAlphaRow(node.kind==="ring"?"Pointer":"Thumb",node.thumb_color,doc.theme.text,h=>editSelectedNode(n=>n.thumb_color=h),()=>editSelectedNode(n=>delete n.thumb_color))}

  <div class="ins-grid-2">
    <label class="ins-field">Divisions<input type="number" min="0" max="128" value={node.ticks??0} onchange={(e)=>editSelectedNode(n=>n.ticks=Math.min(128,Math.max(0,Math.round(+e.currentTarget.value))))}/></label>
    <label class="ins-field">Border width<input type="number" min="0" max="16" step="0.5" placeholder="Auto" value={node.style?.border_width??""} onchange={(e)=>editActiveStyle(st=>st.border_width=optNumInput(e.currentTarget.value))}/></label>
  </div>
  {@render colorAlphaRow("Border", node.style?.border, doc.theme.border, h=>editActiveStyle(st=>st.border=h), ()=>editActiveStyle(st=>delete st.border))}
  {@render assetPickerField(node.kind==="ring" ? "Dial face" : "Fill texture",node.src??"","Choose texture",
    path=>editSelectedNode(n=>{n.src=path; n.image_fit="stretch";}),()=>editSelectedNode(n=>delete n.src))}
  {@render assetPickerField(node.kind==="ring" ? "Pointer texture" : "Thumb texture",node.thumb_src??"","Choose texture",
    path=>editSelectedNode(n=>{n.thumb_src=path;if(n.thumb==="meter")n.thumb="round";if(n.pointer==="none")n.pointer="dot";n.thumb_size=Math.max(16,n.thumb_size??0);}),
    ()=>editSelectedNode(n=>delete n.thumb_src))}
  {#if node.src && node.kind==="slider"}
    <label class="ins-field">Texture fit<select value={node.image_fit??"stretch"} onchange={(e)=>editSelectedNode(n=>n.image_fit=e.currentTarget.value as typeof n.image_fit)}>
      <option value="stretch">Stretch</option><option value="cover">Cover</option><option value="contain">Contain</option><option value="tile">Tile</option>
    </select></label>
  {/if}
{/snippet}

{#snippet modControlSelect(label: string, value: string | undefined, onSet: (ref: string | undefined) => void, filterKinds?: string[])}
  <div class="ins-bind-field">
    <div class="ins-row-head">
      <span class="ins-lbl">{label}</span>
      {#if value}
        <button type="button" class="link-mini" onclick={() => onSet(undefined)}>unlink</button>
      {/if}
    </div>
    {#if bindableControlGroups.length > 0}
      <select
        class="ins-bind-sel"
        value={value ?? ""}
        onchange={(e) => {
          const v = (e.currentTarget as HTMLSelectElement).value.trim();
          onSet(v ? v : undefined);
        }}
      >
        <option value="">None (unlinked)</option>
        {#if value && !bindableControlGroups.some((g) => g.items.some((it) => it.ref === value))}
          <option value={value}>{value}</option>
        {/if}
        {#each bindableControlGroups as grp}
          {@const matching = filterKinds ? grp.items.filter((it) => filterKinds.includes(it.kind)) : grp.items}
          {#if matching.length > 0}
            <optgroup label={grp.panelTitle}>
              {#each matching as it (it.ref)}
                <option value={it.ref}>{it.label}</option>
              {/each}
            </optgroup>
          {/if}
        {/each}
      </select>
    {/if}
    <input
      class="mono"
      value={value ?? ""}
      placeholder={modOwner ? `${modOwner}::slider:Label` : "owner::kind:Label"}
      oninput={(e) => {
        const v = (e.currentTarget as HTMLInputElement).value.trim();
        onSet(v ? v : undefined);
      }}
    />
  </div>
{/snippet}

{#snippet nineSliceEditor(ns: UiNineSlice | undefined, onSet: (v: UiNineSlice | undefined) => void)}
  <div class="ins-box">
    <div class="ins-row-head">
      <span class="ins-sec-title">9-Slice Frame Border</span>
      <label class="ins-inline-chk">
        <input
          type="checkbox"
          checked={!!ns}
          onchange={(e) => {
            if ((e.currentTarget as HTMLInputElement).checked) {
              const firstImg = assets[0]?.rel_path ?? "assets/frame_9slice.png";
              onSet({ image: firstImg, l: 12, t: 12, r: 12, b: 12, tint: "#FFFFFFFF" });
            } else {
              onSet(undefined);
            }
          }}
        />
        <span>Enable</span>
      </label>
    </div>
    {#if ns}
      {@render assetPickerField(
        "Frame Texture",
        ns.image,
        "assets/frame_9slice.png",
        (rel) => onSet({ ...ns, image: rel }),
      )}
      <div class="ins-grid-4">
        <label class="ins-field">
          <span>L</span>
          <input type="number" min="0" value={ns.l} oninput={(e) => onSet({ ...ns, l: numInput((e.currentTarget as HTMLInputElement).value, 8) })} />
        </label>
        <label class="ins-field">
          <span>T</span>
          <input type="number" min="0" value={ns.t} oninput={(e) => onSet({ ...ns, t: numInput((e.currentTarget as HTMLInputElement).value, 8) })} />
        </label>
        <label class="ins-field">
          <span>R</span>
          <input type="number" min="0" value={ns.r} oninput={(e) => onSet({ ...ns, r: numInput((e.currentTarget as HTMLInputElement).value, 8) })} />
        </label>
        <label class="ins-field">
          <span>B</span>
          <input type="number" min="0" value={ns.b} oninput={(e) => onSet({ ...ns, b: numInput((e.currentTarget as HTMLInputElement).value, 8) })} />
        </label>
      </div>
      {@render colorAlphaRow("9-Slice Tint", ns.tint, "#FFFFFFFF", (hex) => onSet({ ...ns, tint: hex }), () => {
        const copy = { ...ns };
        delete copy.tint;
        onSet(copy);
      })}
    {/if}
  </div>
{/snippet}

<div class="ins-root">
  <div class="ins-header">
    <div class="ins-header-title">
      {#if selection.kind === "theme"}
        <span class="kind">THEME</span>
        <strong>Document & Theme</strong>
      {:else if selection.kind === "surface" && selectedSurface}
        <span class="kind">{selectedSurface.kind.toUpperCase()}</span>
        <strong>{selectedSurface.title}</strong>
      {:else if selection.kind === "node" && selectedNode}
        <span class="kind">{selectedNode.kind.toUpperCase()}</span>
        <strong title={selectedNode.id}>{selectedNode.layer_name || selectedNode.label || selectedNode.title || selectedNode.id}</strong>
      {/if}
    </div>
    {#if selection.kind === "node" && selectedNode && selectedSurface}
      <div class="ins-quick-acts">
        <button type="button" class="small ghost" title="Move Up" onclick={() => onMoveNode(selectedSurface.id, selectedNode.id, -1)}><Icon name="up" size={14}/></button>
        <button type="button" class="small ghost" title="Move Down" onclick={() => onMoveNode(selectedSurface.id, selectedNode.id, 1)}><Icon name="down" size={14}/></button>
        <button type="button" class="small ghost" title="Duplicate" onclick={() => onDuplicateNode(selectedSurface.id, selectedNode.id)}><Icon name="copy" size={14}/></button>
        <button type="button" class="small danger" title="Delete" onclick={() => onDeleteNode(selectedSurface.id, selectedNode.id)}>
          <Icon name="trash" size={12} />
        </button>
      </div>
    {/if}
  </div>

  <div class="ins-tabs">
    {#if selection.kind !== "theme"}
      <button type="button" class="ins-tab" class:on={activeTab === "layout"} onclick={() => (activeTab = "layout")}>Layout</button>
    {/if}
    {#if selection.kind === "node"}
      <button type="button" class="ins-tab" class:on={activeTab === "widget"} onclick={() => (activeTab = "widget")}>Control</button>
    {/if}
    <button type="button" class="ins-tab" class:on={activeTab === "style"} onclick={() => (activeTab = "style")}>Style</button>
    {#if !embedded}<button type="button" class="ins-tab" class:on={activeTab === "fonts"} onclick={() => (activeTab = "fonts")}>Fonts</button>{/if}
    {#if selection.kind !== "theme"}
      <button type="button" class="ins-tab" class:on={activeTab === "bind"} onclick={() => (activeTab = "bind")}>Bind</button>
    {/if}
  </div>

  {#if locked}<div class="locked-note"><Icon name="lock" size={14}/>Unlock in Layers to edit</div>{/if}
  <div class="ins-body" bind:this={inspectorBody} inert={locked}>
    {#if selectedNode && activeTab!=="bind" && activeTab!=="fonts"}
      {@const variants=library.filter(p=>styleCompatible(selectedNode,p.node))}
      {#if variants.length}
        <section class="variants">
          <button type="button" class="variant-toggle" aria-expanded={showStyles} onclick={()=>showStyles=!showStyles}>
            <Icon name="layout" size={15}/>Browse styles <span>{variants.length}</span>
            <Icon name={showStyles?"up":"down"} size={14}/>
          </button>
          {#if showStyles}
            <UiParts theme={doc.theme} parts={[]} query="" category="All" target={selectedNode}
              add={key=>{const part=variants.find(p=>p.key===key);if(part)editSelectedNode(n=>applyAppearance(n,part.node,true))}}/>
          {/if}
        </section>
      {/if}
    {/if}
    <!-- ==================== LAYOUT TAB ==================== -->
    {#if embedded && selection.kind === "surface" && selectedSurface && activeTab !== "style"}
      <div class="ins-box">
        <span class="ins-sec-title">Player page</span>
        <span>The Mods hub handles position, size and visibility. Select a widget to edit its layout or bind it to a mod control.</span>
        <label class="ins-inline-chk"><input type="checkbox" checked={selectedSurface.interactive}
          onchange={(e) => editSelectedSurface(s => s.interactive = e.currentTarget.checked)} />Interactive</label>
      </div>
    {:else if activeTab === "layout" && selection.kind === "surface" && selectedSurface}
      <div class="ins-box">
        <span class="ins-sec-title">Surface</span>
        <div class="ins-grid-2">
          <label class="ins-field">
            <span>ID</span>
            <input
              class="mono"
              value={selectedSurface.id}
              onchange={(e) => editSelectedSurface((s) => (s.id = sanitizeUiId((e.currentTarget as HTMLInputElement).value, s.id)))}
            />
          </label>
          <label class="ins-field">
            <span>Kind</span>
            <select
              value={selectedSurface.kind}
              onchange={(e) => editSelectedSurface((s) => (s.kind = (e.currentTarget as HTMLSelectElement).value as UiSurfaceKind))}
            >
              {#each UI_SURFACE_KINDS as k}<option value={k}>{k}</option>{/each}
            </select>
          </label>
        </div>
        <label class="ins-field">
          <span>Title</span>
          <input
            value={selectedSurface.title}
            oninput={(e) => editSelectedSurface((s) => (s.title = (e.currentTarget as HTMLInputElement).value))}
          />
        </label>
      </div>

      <div class="ins-box">
        <span class="ins-sec-title">Screen anchor</span>
        <div class="anchor-wrap">
          <div class="anchor-grid">
          {#each UI_ANCHORS as anc}
            <button
              type="button"
              class="anchor-cell"
              class:on={selectedSurface.anchor === anc}
              aria-label={anchorLabel(anc)} aria-pressed={selectedSurface.anchor===anc} title={anchorLabel(anc)}
              onclick={() => editSelectedSurface((s) => { s.anchor = anc; delete s.x_pct; delete s.y_pct; })}
            >
              <span></span>
            </button>
          {/each}
          </div>
          <div class="anchor-description">{anchorLabel(selectedSurface.anchor)}<small>Position relative to this point</small></div>
        </div>
        <div class="ins-grid-2">
          <label class="ins-field">
            <span>X</span>
            <input type="number" value={selectedSurface.x} oninput={(e) => editSelectedSurface((s) => (s.x = numInput((e.currentTarget as HTMLInputElement).value, 0)))} />
          </label>
          <label class="ins-field">
            <span>Y</span>
            <input type="number" value={selectedSurface.y} oninput={(e) => editSelectedSurface((s) => (s.y = numInput((e.currentTarget as HTMLInputElement).value, 0)))} />
          </label>
          <label class="ins-field">
            <span>Width</span>
            <input type="number" min="1" disabled={!!selectedSurface.w_pct} value={selectedSurface.w} oninput={(e) => editSelectedSurface((s) => (s.w = Math.max(1, numInput((e.currentTarget as HTMLInputElement).value, 320))))} />
          </label>
          <label class="ins-field">
            <span>Height</span>
            <input type="number" min="0" disabled={!!selectedSurface.h_pct} value={selectedSurface.h} oninput={(e) => editSelectedSurface((s) => (s.h = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 360))))} />
          </label>
        </div>
        <details class="advanced-size" open={!!(selectedSurface.w_pct||selectedSurface.h_pct||selectedSurface.x_pct||selectedSurface.y_pct)}>
          <summary>Relative sizing and position</summary>
          <div class="ins-grid-2">
          {#each ["w_pct","h_pct"] as field}
            {@const key = field as "w_pct" | "h_pct"}
            <label class="ins-field">{key==="w_pct"?"Screen width %":"Screen height %"}
              <input type="number" step=".1" min=".1" max="100" placeholder="Use pixels"
                value={selectedSurface[key]===undefined?"":+((selectedSurface[key]??0)*100).toFixed(3)}
                onchange={e=>editSelectedSurface(s=>{const v=optNumInput(e.currentTarget.value);
                  if(v===undefined || v<=0) delete s[key]; else s[key]=Math.max(.001,Math.min(1,v/100));})}/>
            </label>
          {/each}
          <label class="ins-field">
            <span>X % (optional)</span>
            <input type="number" step="0.5" placeholder="auto" value={selectedSurface.x_pct===undefined?"":+(selectedSurface.x_pct*100).toFixed(3)} oninput={(e) => editSelectedSurface((s) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete s.x_pct; else s.x_pct = v/100; })} />
          </label>
          <label class="ins-field">
            <span>Y % (optional)</span>
            <input type="number" step="0.5" placeholder="auto" value={selectedSurface.y_pct===undefined?"":+(selectedSurface.y_pct*100).toFixed(3)} oninput={(e) => editSelectedSurface((s) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete s.y_pct; else s.y_pct = v/100; })} />
          </label>
        </div>
        </details>
      </div>

      <div class="ins-box">
        <span class="ins-sec-title">Behavior</span>
        <div class="ins-check-grid">
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedSurface.draggable} onchange={(e) => editSelectedSurface((s) => (s.draggable = (e.currentTarget as HTMLInputElement).checked))} /><span>Draggable</span></label>
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedSurface.resizable} onchange={(e) => editSelectedSurface((s) => (s.resizable = (e.currentTarget as HTMLInputElement).checked))} /><span>Resizable</span></label>
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedSurface.interactive} onchange={(e) => editSelectedSurface((s) => (s.interactive = (e.currentTarget as HTMLInputElement).checked))} /><span>Interactive</span></label>
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedSurface.closable} onchange={(e) => editSelectedSurface((s) => (s.closable = (e.currentTarget as HTMLInputElement).checked))} /><span>Closable</span></label>
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedSurface.show_title_bar} onchange={(e) => editSelectedSurface((s) => (s.show_title_bar = (e.currentTarget as HTMLInputElement).checked))} /><span>Show title bar</span></label>
        </div>
      </div>

      <div class="ins-box">
        <span class="ins-sec-title">Entrance</span>
        <div class="ins-grid-2">
          <label class="ins-field">
            <span>Effect</span>
            <select value={selectedSurface.animation.enter} onchange={(e) => editSelectedSurface((s) => (s.animation.enter = (e.currentTarget as HTMLSelectElement).value as UiAnimationEnter))}>
              {#each UI_ANIMATION_ENTERS as ent}<option value={ent}>{ent}</option>{/each}
            </select>
          </label>
          <label class="ins-field">
            <span>Duration (ms)</span>
            <input type="number" min="0" max="2000" step="10" value={selectedSurface.animation.duration_ms} oninput={(e) => editSelectedSurface((s) => (s.animation.duration_ms = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 200))))} />
          </label>
        </div>
      </div>

    {:else if activeTab === "layout" && selection.kind === "node" && selectedNode}
      <div class="ins-box">
        <span class="ins-sec-title">Node Identity & Geometry</span>
        <label class="ins-field">
          <span>Node ID</span>
          <input
            class="mono"
            value={selectedNode.id}
            onchange={(e) => editSelectedNode((n) => (n.id = sanitizeUiId((e.currentTarget as HTMLInputElement).value, n.id)))}
          />
        </label>
        <div class="ins-grid-2">
          <label class="ins-field">
            <span>Width</span>
            <input
              type="number"
              min="0"
              placeholder="auto"
              value={selectedNode.w ?? selectedNode.style?.width ?? ""}
              oninput={(e) =>
                editSelectedNode((n) => {
                  const v = optNumInput((e.currentTarget as HTMLInputElement).value);
                  if (v === undefined || v <= 0) {
                    delete n.w;
                    if (n.style) delete n.style.width;
                  } else {
                    n.w = v;
                    if (n.style) n.style.width = v;
                  }
                })}
            />
          </label>
          <label class="ins-field">
            <span>Height</span>
            <input
              type="number"
              min="0"
              placeholder="auto"
              value={selectedNode.h ?? selectedNode.style?.height ?? ""}
              oninput={(e) =>
                editSelectedNode((n) => {
                  const v = optNumInput((e.currentTarget as HTMLInputElement).value);
                  if (v === undefined || v <= 0) {
                    delete n.h;
                    if (n.style) delete n.style.height;
                  } else {
                    n.h = v;
                    if (n.style) n.style.height = v;
                  }
                })}
            />
          </label>
          <label class="ins-field">
            <span>Min W (px)</span>
            <input
              type="number"
              min="0"
              placeholder="auto"
              value={selectedNode.style?.min_width ?? ""}
              oninput={(e) =>
                editActiveStyle((st) => {
                  const v = optNumInput((e.currentTarget as HTMLInputElement).value);
                  if (v === undefined || v <= 0) delete st.min_width;
                  else st.min_width = v;
                })}
            />
          </label>
          <label class="ins-field">
            <span>Min H (px)</span>
            <input
              type="number"
              min="0"
              placeholder="auto"
              value={selectedNode.style?.min_height ?? ""}
              oninput={(e) =>
                editActiveStyle((st) => {
                  const v = optNumInput((e.currentTarget as HTMLInputElement).value);
                  if (v === undefined || v <= 0) delete st.min_height;
                  else st.min_height = v;
                })}
            />
          </label>
          {#each ["x","y"] as const as axis}
            {@const pos=axis==="x"?"pos_x":"pos_y"}
            {@const offset=axis==="x"?"offset_x":"offset_y"}
            <label class="ins-field">
              <span>{axis.toUpperCase()} {inStackContainer?"position":"offset"}</span>
              <input type="number" step="1" min="-8192" max="8192"
                value={inStackContainer ? (selectedNode.style?.[pos] ?? selectedNode[axis] ?? 0) : (selectedNode[offset]??0)}
                onchange={(e)=>editSelectedNode(n=>{
                  const v=Math.max(-8192,Math.min(8192,+e.currentTarget.value));
                  if(inStackContainer){
                    n[axis]=v;
                    if(n.style)delete n.style[pos];
                  }else n[offset]=v;
                })}/>
            </label>
          {/each}
          {#if selectedNodeLoc?.parent?.kind==="row"}
            <label class="ins-field">Row weight<input type="number" step=".1" min=".01" max="1000" disabled={!!selectedNode.w}
            value={selectedNode.flex??1} onchange={(e)=>editSelectedNode(n=>n.flex=+e.currentTarget.value)}/></label>
          {/if}
          <button type="button" class="small" onclick={()=>editSelectedNode(n=>{
            delete n.offset_x;delete n.offset_y;
            if(inStackContainer){delete n.x;delete n.y;if(n.style){delete n.style.pos_x;delete n.style.pos_y;}}
          })}>Reset position</button>
        </div>
      </div>

      <div class="ins-box">
        <span class="ins-sec-title">Box Spacing & Grid</span>
        <div class="ins-grid-2">
          <label class="ins-field">
            <span>Padding (px)</span>
            <input
              type="number"
              min="0"
              max="64"
              placeholder="theme"
              value={selectedNode.padding ?? selectedNode.style?.padding ?? ""}
              oninput={(e) =>
                editSelectedNode((n) => {
                  const v = optNumInput((e.currentTarget as HTMLInputElement).value);
                  if (v === undefined) {
                    delete n.padding;
                    if (n.style) delete n.style.padding;
                  } else {
                    n.padding = Math.max(0, v);
                    if (!n.style) n.style = {};
                    n.style.padding = Math.max(0, v);
                  }
                })}
            />
          </label>
          <label class="ins-field">
            <span>Margin (px)</span>
            <input
              type="number"
              min="0"
              max="64"
              placeholder="0"
              value={selectedNode.style?.margin ?? ""}
              oninput={(e) =>
                editActiveStyle((st) => {
                  const v = optNumInput((e.currentTarget as HTMLInputElement).value);
                  if (v === undefined) delete st.margin;
                  else st.margin = Math.max(0, v);
                })}
            />
          </label>
          <label class="ins-field">
            <span>Gap (px)</span>
            <input
              type="number"
              min="0"
              max="48"
              placeholder="theme"
              value={selectedNode.spacing ?? selectedNode.style?.gap ?? ""}
              oninput={(e) =>
                editSelectedNode((n) => {
                  const v = optNumInput((e.currentTarget as HTMLInputElement).value);
                  if (v === undefined) {
                    delete n.spacing;
                    if (n.style) delete n.style.gap;
                  } else {
                    n.spacing = Math.max(0, v);
                    if (!n.style) n.style = {};
                    n.style.gap = Math.max(0, v);
                  }
                })}
            />
          </label>
          <label class="ins-field">
            <span>Flex Grow</span>
            <input
              type="number"
              min="0"
              step="0.5"
              placeholder="auto"
              value={selectedNode.flex ?? ""}
              oninput={(e) =>
                editSelectedNode((n) => {
                  const v = optNumInput((e.currentTarget as HTMLInputElement).value);
                  if (v === undefined) delete n.flex;
                  else n.flex = v;
                })}
            />
          </label>
          {#if selectedNode.kind === "grid"}
            <label class="ins-field">
              <span>Max columns</span>
              <input
                type="number"
                min="1"
                max="8"
                placeholder="2"
                value={selectedNode.style?.columns ?? selectedNode.columns ?? ""}
                oninput={(e) =>
                  editSelectedNode((n) => {
                    const v = optNumInput((e.currentTarget as HTMLInputElement).value);
                    if (v === undefined) {
                      delete n.columns;
                      if (n.style) delete n.style.columns;
                    } else {
                      const clamped = Math.max(1, Math.min(8, Math.round(v)));
                      n.columns = clamped;
                      if (!n.style) n.style = {};
                      n.style.columns = clamped;
                    }
                  })}
              />
            </label>
          {/if}
        </div>
        {#if selectedNode.kind === "grid" || selectedNode.kind === "row"}
          {@render reflow(selectedNode)}
        {/if}
        <label class="ins-inline-chk">
          <input type="checkbox" checked={selectedNode.draggable === true} onchange={(e) => editSelectedNode((n) => (n.draggable = (e.currentTarget as HTMLInputElement).checked))} />
          <span>Draggable inside stack</span>
        </label>
      </div>

    <!-- ==================== WIDGET TAB ==================== -->
    {:else if activeTab === "widget" && selection.kind === "node" && selectedNode}
      <div class="ins-box">
        <span class="ins-sec-title">{selectedNode.kind} Properties</span>

        {#if ["slider","ring","chart"].includes(selectedNode.kind)}
          <label class="ins-field">Value size
            <input type="number" min="0" max="128" placeholder="Auto" value={selectedNode.value_size??""}
              oninput={e=>editSelectedNode(n=>n.value_size=Math.min(128,Math.max(0,+e.currentTarget.value)))}/>
          </label>
        {/if}
        {#if selectedNode.kind==="icon" || selectedNode.kind==="button"}
          <div class="ins-grid-2">
            <label class="ins-field">Icon
              <select value={selectedNode.icon??""} onchange={e=>editSelectedNode(n=>{
                const name=e.currentTarget.value;
                if(name)n.icon=name;else delete n.icon;
              })}>
                {#if selectedNode.kind==="button"}<option value="">None</option>{/if}
                {#each glyphs as glyph}<option value={glyph}>{glyph[0].toUpperCase()+glyph.slice(1)}</option>{/each}
              </select>
            </label>
            {#if selectedNode.icon}
              <label class="ins-field">Icon size<input type="number" min="6" max="512"
                value={selectedNode.kind==="icon" ? selectedNode.w??24 : selectedNode.icon_size??16}
                onchange={e=>editSelectedNode(n=>{
                  n.icon_size=Math.min(512,Math.max(6,+e.currentTarget.value));
                  if(n.kind==="icon")n.w=n.h=n.icon_size;
                })}/></label>
            {/if}
          </div>
          {#if selectedNode.icon}
            {@render colorAlphaRow("Icon color",selectedNode.fill??selectedNode.fill_color,"#F5F6F8FF",
              c=>editSelectedNode(n=>{n.fill=c;delete n.fill_color}),
              ()=>editSelectedNode(n=>{delete n.fill;delete n.fill_color}))}
          {/if}
        {/if}
        {#if selectedNode.kind==="chart"}
          {#key selectedNode.id}
            <UiChartInspector node={selectedNode} edit={editSelectedNode}/>
          {/key}
          {@render colorAlphaRow("Primary",selectedNode.fill_color,"#82AEFFFF",
            c=>editSelectedNode(n=>n.fill_color=c),()=>editSelectedNode(n=>delete n.fill_color))}
          {@render colorAlphaRow("Secondary",selectedNode.fill_gradient_end,"#A997F8FF",
            c=>editSelectedNode(n=>n.fill_gradient_end=c),()=>editSelectedNode(n=>delete n.fill_gradient_end))}
          {@render colorAlphaRow("Track",selectedNode.track_color,"#393D45FF",
            c=>editSelectedNode(n=>n.track_color=c),()=>editSelectedNode(n=>delete n.track_color))}
        {:else if selectedNode.kind === "grid"}
          <label class="ins-field">
            <span>Max columns</span>
            <input
              type="number"
              min="1"
              max="8"
              value={selectedNode.style?.columns ?? selectedNode.columns ?? 2}
              oninput={(e) =>
                editSelectedNode((n) => {
                  const c = Math.max(1, Math.min(8, numInput((e.currentTarget as HTMLInputElement).value, 2)));
                  n.columns = c;
                  if (!n.style) n.style = {};
                  n.style.columns = c;
                })}
            />
          </label>

          {@render reflow(selectedNode)}
        {:else if selectedNode.kind === "row"}
          {@render reflow(selectedNode)}
        {:else if selectedNode.kind === "card" || selectedNode.kind === "tab" || selectedNode.kind === "section"}
          <label class="ins-field">
            <span>Title</span>
            <input value={selectedNode.title ?? ""} oninput={(e) => editSelectedNode((n) => (n.title = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          {#if selectedNode.kind === "section"}
            <div class="ins-check-grid">
              <label class="ins-inline-chk"><input type="checkbox" checked={selectedNode.collapsible !== false} onchange={(e) => editSelectedNode((n) => (n.collapsible = (e.currentTarget as HTMLInputElement).checked))} /><span>Collapsible</span></label>
              <label class="ins-inline-chk"><input type="checkbox" checked={selectedNode.default_open !== false} onchange={(e) => editSelectedNode((n) => (n.default_open = (e.currentTarget as HTMLInputElement).checked))} /><span>Open by default</span></label>
            </div>
          {/if}

        {:else if selectedNode.kind === "scroll"}
          <label class="ins-field">
            <span>Max Height</span>
            <input type="number" min="40" value={selectedNode.max_height ?? 200} oninput={(e) => editSelectedNode((n) => (n.max_height = Math.max(40, numInput((e.currentTarget as HTMLInputElement).value, 200))))} />
          </label>

        {:else if selectedNode.kind === "spacer"}
          <label class="ins-field">
            <span>Size (px)</span>
            <input type="number" min="0" value={selectedNode.size ?? 12} oninput={(e) => editSelectedNode((n) => (n.size = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 12))))} />
          </label>

        {:else if selectedNode.kind === "divider"}
          <div class="ins-grid-2">
            <label class="ins-field">Direction
              <select value={selectedNode.vertical ? "vertical" : "horizontal"}
                onchange={e => editSelectedNode(n => {
                  const vertical = e.currentTarget.value === "vertical";
                  if (vertical === !!n.vertical) return;
                  const w = n.w ?? n.style?.width, h = n.h ?? n.style?.height;
                  n.vertical = vertical;
                  n.w = h ?? (vertical ? 8 : undefined);
                  n.h = w ?? (vertical ? 32 : 8);
                  if (n.style) { delete n.style.width; delete n.style.height; }
                })}>
                <option value="horizontal">Horizontal</option>
                <option value="vertical">Vertical</option>
              </select>
            </label>
            <label class="ins-field">Line
              <select value={activeStyle.stroke_style ?? "solid"}
                onchange={e=>editActiveStyle(st=>st.stroke_style=e.currentTarget.value as UiStyleOverride["stroke_style"])}>
                <option value="solid">Solid</option>
                <option value="dashed">Dashed</option>
                <option value="dotted">Dotted</option>
              </select>
            </label>
            <label class="ins-field">Thickness (px)
              <input type="number" min="1" max="16" value={selectedNode.thickness ?? 1}
                onchange={e=>editSelectedNode(n=>n.thickness=Math.max(1,Math.min(16,+e.currentTarget.value)))}/>
            </label>
            <label class="ins-field">Inset (px)
              <input type="number" min="0" max="64" value={activeStyle.padding ?? 0}
                onchange={e=>editActiveStyle(st=>st.padding=Math.max(0,Math.min(64,+e.currentTarget.value)))}/>
            </label>
          </div>
          {@render colorAlphaRow("Line color", selectedNode.stroke, selectedNode.style?.border ?? doc.theme.border,
            hex=>editSelectedNode(n=>n.stroke=hex), ()=>editSelectedNode(n=>delete n.stroke))}
          {#if !selectedNode.vertical}
            <label class="ins-field">Center label
              <input value={selectedNode.label ?? ""} placeholder="Optional section text"
                oninput={e=>editSelectedNode(n=>n.label=e.currentTarget.value)} />
            </label>
          {/if}

        {:else if selectedNode.kind === "heading"}
          <label class="ins-field">
            <span>Heading Text</span>
            <input value={selectedNode.text ?? ""} oninput={(e) => editSelectedNode((n) => (n.text = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          <label class="ins-field">
            <span>Level</span>
            <select value={String(selectedNode.level ?? 2)} onchange={(e) => editSelectedNode((n) => (n.level = Number((e.currentTarget as HTMLSelectElement).value) as 1 | 2 | 3))}>
              <option value="1">H1 (Large)</option>
              <option value="2">H2 (Medium)</option>
              <option value="3">H3 (Compact)</option>
            </select>
          </label>

        {:else if selectedNode.kind === "label"}
          <label class="ins-field">
            <span>Text</span>
            <input value={selectedNode.text ?? ""} oninput={(e) => editSelectedNode((n) => (n.text = (e.currentTarget as HTMLInputElement).value))} />
          </label>

        {:else if selectedNode.kind === "badge"}
          <label class="ins-field">
            <span>Badge Text</span>
            <input value={selectedNode.text ?? ""} oninput={(e) => editSelectedNode((n) => (n.text = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          <label class="ins-field">
            <span>Variant</span>
            <select value={selectedNode.variant ?? "accent"} onchange={(e) => editSelectedNode((n) => (n.variant = (e.currentTarget as HTMLSelectElement).value as UiBadgeVariant))}>
              <option value="default">default</option>
              <option value="accent">accent</option>
              <option value="ok">ok</option>
              <option value="warn">warn</option>
              <option value="danger">danger</option>
            </select>
          </label>

        {:else if selectedNode.kind === "button"}
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedNode.hide_label??false}
            onchange={e=>editSelectedNode(n=>n.hide_label=e.currentTarget.checked)}/>Hide button label</label>
          {@render assetPickerField("Button texture",selectedNode.src??"","Choose texture",
            path=>editSelectedNode(n=>n.src=path),()=>editSelectedNode(n=>delete n.src))}
          <label class="ins-field">
            <span>Label</span>
            <input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          <div class="ins-grid-2">
            <label class="ins-field">
              <span>Variant</span>
              <select value={selectedNode.variant ?? "primary"} onchange={(e) => editSelectedNode((n) => (n.variant = (e.currentTarget as HTMLSelectElement).value as UiButtonVariant))}>
                {#each UI_BUTTON_VARIANTS as v}<option value={v}>{v}</option>{/each}
              </select>
            </label>
            <label class="ins-field">
              <span>Action Event</span>
              <input class="mono" value={selectedNode.action ?? ""} oninput={(e) => editSelectedNode((n) => (n.action = (e.currentTarget as HTMLInputElement).value))} />
            </label>
          </div>

        {:else if selectedNode.kind === "toggle" || selectedNode.kind === "checkbox"}
          <label class="ins-field">
            <span>Label</span>
            <input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          <label class="ins-inline-chk">
            <input type="checkbox" checked={Boolean(selectedNode.default_value ?? selectedNode.value ?? false)} onchange={(e) => editSelectedNode((n) => {delete n.value; n.default_value=e.currentTarget.checked;})} />
            <span>{selectedNode.kind === "checkbox" ? "Default Checked" : "Default Enabled"}</span>
          </label>

          {#if selectedNode.kind==="toggle"}
            {@const sw=selectedNode}
            <label class="ins-field">Switch design
              <select value={sw.switch_style??"auto"} onchange={e=>editSelectedNode(n=>n.switch_style=e.currentTarget.value as UiNode["switch_style"])}>
                <option value="auto">Theme</option><option value="pill">Pill</option>
                <option value="outline">Outline</option><option value="slim">Slim</option>
                <option value="rocker">Rocker</option><option value="power">Power</option>
                <option value="led">Indicator</option>
              </select>
            </label>
            <label class="ins-inline-chk"><input type="checkbox" checked={!sw.hide_label}
              onchange={e=>editSelectedNode(n=>n.hide_label=!e.currentTarget.checked)}/> Show label</label>
            <div class="ins-grid-2">
              {#if sw.switch_style!=="power" && sw.switch_style!=="led"}
                <label class="ins-field">Switch width<input type="number" min="8" max="512" value={sw.switch_w??36}
                  onchange={e=>editSelectedNode(n=>n.switch_w=Math.min(512,Math.max(8,+e.currentTarget.value)))}/></label>
              {/if}
              <label class="ins-field">Switch height<input type="number" min="8" max="256" value={sw.switch_h??20}
                onchange={e=>editSelectedNode(n=>n.switch_h=Math.min(256,Math.max(8,+e.currentTarget.value)))}/></label>
            </div>
            {@render colorAlphaRow("On",sw.fill_color,doc.theme.accent,h=>editSelectedNode(n=>n.fill_color=h),()=>editSelectedNode(n=>delete n.fill_color))}
            {@render colorAlphaRow("Off",sw.track_color,doc.theme.surface,h=>editSelectedNode(n=>n.track_color=h),()=>editSelectedNode(n=>delete n.track_color))}
            {#if sw.switch_style!=="led"}
              {@render colorAlphaRow("Handle",sw.thumb_color,"#FAFAFCFF",h=>editSelectedNode(n=>n.thumb_color=h),()=>editSelectedNode(n=>delete n.thumb_color))}
              {#if sw.switch_style!=="power"}
                <label class="ins-field">Thumb size<input type="number" min="0" max="64" placeholder="Auto" value={sw.thumb_size}
                  onchange={e=>editSelectedNode(n=>n.thumb_size=optNumInput(e.currentTarget.value))}/></label>
                {@render assetPickerField("Thumb texture",sw.thumb_src??"","Choose texture",
                  path=>editSelectedNode(n=>n.thumb_src=path),()=>editSelectedNode(n=>delete n.thumb_src))}
              {/if}
            {/if}
          {/if}

        {:else if selectedNode.kind === "slider"}
          <div class="ins-grid-2">
            <label class="ins-field">Handle
              <select value={selectedNode.thumb??"auto"} onchange={(e)=>editSelectedNode(n=>n.thumb=e.currentTarget.value as typeof n.thumb)}>
                <option value="auto">Theme</option><option value="round">Round</option>
                <option value="block">Block</option><option value="meter">Meter</option>
                <option value="line">Index</option><option value="fader">Grip</option>
                <option value="diamond">Diamond</option><option value="hollow">Hollow</option>
              </select>
            </label>
            <label class="ins-field">Track width
              <input type="number" min="2" max="32" value={selectedNode.track_size??6} onchange={(e)=>editSelectedNode(n=>n.track_size=Math.min(32,Math.max(2,+e.currentTarget.value)))}/>
            </label>
          </div>
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedNode.show_value!==false} onchange={(e)=>editSelectedNode(n=>n.show_value=e.currentTarget.checked)}/>Show value</label>
          {@render meterStyle(selectedNode)}
          {@render colorAlphaRow("Track", selectedNode.track_color, doc.theme.surface, h=>editSelectedNode(n=>n.track_color=h))}
          {@render colorAlphaRow("Fill start", selectedNode.fill_color, doc.theme.accent, h=>editSelectedNode(n=>n.fill_color=h))}
          {@render colorAlphaRow("Fill end", selectedNode.fill_gradient_end, doc.theme.accent_secondary??doc.theme.accent, h=>editSelectedNode(n=>n.fill_gradient_end=h))}
          <label class="ins-field">
            <span>Label</span>
            <input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          <div class="ins-grid-3">
            <label class="ins-field"><span>Min</span><input type="number" step="0.1" value={selectedNode.min ?? 0} oninput={(e) => editSelectedNode((n) => (n.min = numInput((e.currentTarget as HTMLInputElement).value, 0)))} /></label>
            <label class="ins-field"><span>Max</span><input type="number" step="0.1" value={selectedNode.max ?? 1} oninput={(e) => editSelectedNode((n) => (n.max = numInput((e.currentTarget as HTMLInputElement).value, 1)))} /></label>
            <label class="ins-field"><span>Step</span><input type="number" step="0.01" value={selectedNode.step ?? 0.05} oninput={(e) => editSelectedNode((n) => (n.step = numInput((e.currentTarget as HTMLInputElement).value, 0.05)))} /></label>
          </div>
          <div class="ins-grid-2">
            <label class="ins-field"><span>Format</span><input class="mono" value={selectedNode.format ?? "%.2f"} placeholder="%.2fx" oninput={(e) => editSelectedNode((n) => (n.format = (e.currentTarget as HTMLInputElement).value))} /></label>
            <label class="ins-field"><span>Default</span><input type="number" step="0.05" value={selectedNode.value ?? selectedNode.default_value ?? selectedNode.min ?? 0} oninput={(e) => editSelectedNode((n) => {delete n.value; n.default_value=numInput(e.currentTarget.value,0);})} /></label>
          </div>
          <label class="ins-inline-chk">
            <input
              type="checkbox"
              checked={Boolean(selectedNode.slider_vertical)}
              onchange={(e) =>
                editSelectedNode((n) => {
                  const v = (e.currentTarget as HTMLInputElement).checked;
                  if (v) {
                    n.slider_vertical = true;
                    if (!n.h) n.h = 136;
                    if (!n.w) n.w = 34;
                  } else {
                    delete n.slider_vertical;
                  }
                })}
            />
            <span>Vertical slider</span>
          </label>

        {:else if selectedNode.kind === "segmented" || selectedNode.kind === "dropdown" || selectedNode.kind === "listbox"}
          <label class="ins-field">
            <span>Label</span>
            <input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          {#if selectedNode.kind === "listbox"}
            <label class="ins-inline-chk">
              <input
                type="checkbox"
                checked={selectedNode.show_search !== false}
                onchange={(e) => editSelectedNode((n) => (n.show_search = (e.currentTarget as HTMLInputElement).checked))}
              />
              <span>Show search box</span>
            </label>
            <div class="ins-muted-note">Rows support Category|Label formatting (matching BSX listbox).</div>
          {/if}
          <div class="ins-list-head">
            <span class="ins-lbl">Options ({selectedNode.options?.length ?? 0})</span>
            <button type="button" class="small" onclick={() => editSelectedNode((n) => { const opts = n.options ? [...n.options] : []; opts.push(`Option ${opts.length + 1}`); n.options = opts; })}>+ Option</button>
          </div>
          <div class="ins-opt-list">
            {#each selectedNode.options ?? [] as opt, oi}
              <div class="ins-opt-row">
                <input
                  value={opt}
                  oninput={(e) => editSelectedNode((n) => { if (n.options) n.options[oi] = (e.currentTarget as HTMLInputElement).value; })}
                />
                <button type="button" class="small ghost" onclick={() => editSelectedNode((n) => { n.options?.splice(oi, 1); })}><Icon name="x" size={12} /></button>
              </div>
            {/each}
          </div>

        {:else if selectedNode.kind === "color"}
          <label class="ins-field">
            <span>Label</span>
            <input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          {@render colorAlphaRow("Default Color", typeof selectedNode.default_value === "string" ? selectedNode.default_value : "#F04B60FF", "#F04B60FF", (hex) => editSelectedNode((n) => (n.default_value = hex)))}

        {:else if selectedNode.kind === "input"}
          <label class="ins-field"><span>Label</span><input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} /></label>
          <label class="ins-field"><span>Placeholder</span><input value={selectedNode.placeholder ?? ""} oninput={(e) => editSelectedNode((n) => (n.placeholder = (e.currentTarget as HTMLInputElement).value))} /></label>
          <label class="ins-field"><span>Default Text</span><input value={typeof selectedNode.default_value === "string" ? selectedNode.default_value : ""} oninput={(e) => editSelectedNode((n) => (n.default_value = (e.currentTarget as HTMLInputElement).value))} /></label>

        {:else if selectedNode.kind === "hotkey"}
          <label class="ins-field"><span>Label</span><input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} /></label>
          <label class="ins-field"><span>Default Chord</span><input class="mono" value={typeof selectedNode.default_value === "string" ? selectedNode.default_value : "f8"} oninput={(e) => editSelectedNode((n) => (n.default_value = (e.currentTarget as HTMLInputElement).value))} /></label>

        {:else if selectedNode.kind === "xy_pad"}
          <label class="ins-field"><span>Label</span><input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} /></label>
          <div class="ins-grid-2">
            <label class="ins-field"><span>Min X</span><input type="number" step="0.1" value={selectedNode.min_x ?? -1} oninput={(e) => editSelectedNode((n) => (n.min_x = numInput((e.currentTarget as HTMLInputElement).value, -1)))} /></label>
            <label class="ins-field"><span>Max X</span><input type="number" step="0.1" value={selectedNode.max_x ?? 1} oninput={(e) => editSelectedNode((n) => (n.max_x = numInput((e.currentTarget as HTMLInputElement).value, 1)))} /></label>
            <label class="ins-field"><span>Min Y</span><input type="number" step="0.1" value={selectedNode.min_y ?? -1} oninput={(e) => editSelectedNode((n) => (n.min_y = numInput((e.currentTarget as HTMLInputElement).value, -1)))} /></label>
            <label class="ins-field"><span>Max Y</span><input type="number" step="0.1" value={selectedNode.max_y ?? 1} oninput={(e) => editSelectedNode((n) => (n.max_y = numInput((e.currentTarget as HTMLInputElement).value, 1)))} /></label>
            <label class="ins-field"><span>Default X</span><input type="number" step="0.1" value={selectedNode.default_x ?? 0} oninput={(e) => editSelectedNode((n) => (n.default_x = numInput((e.currentTarget as HTMLInputElement).value, 0)))} /></label>
            <label class="ins-field"><span>Default Y</span><input type="number" step="0.1" value={selectedNode.default_y ?? 0} oninput={(e) => editSelectedNode((n) => (n.default_y = numInput((e.currentTarget as HTMLInputElement).value, 0)))} /></label>
          </div>

        {:else if selectedNode.kind === "ring"}
          <label class="ins-inline-chk"><input type="checkbox" checked={!!selectedNode.dial} onchange={(e)=>editSelectedNode(n=>n.dial=e.currentTarget.checked)}/>Interactive dial</label>
          <div class="ins-grid-3">
            <label class="ins-field">Min<input type="number" step="any" value={selectedNode.min??0} onchange={(e)=>editSelectedNode(n=>n.min=+e.currentTarget.value)}/></label>
            <label class="ins-field">Max<input type="number" step="any" value={selectedNode.max??1} onchange={(e)=>editSelectedNode(n=>n.max=+e.currentTarget.value)}/></label>
            <label class="ins-field">Step<input type="number" min="0" step="any" value={selectedNode.step??0} onchange={(e)=>editSelectedNode(n=>n.step=Math.max(0,+e.currentTarget.value))}/></label>
          </div>
          <div class="ins-grid-3">
            {#each [180,270,360] as sweep}
              <button type="button" class="small" onclick={()=>editSelectedNode(n=>{n.start_angle=270-sweep/2;n.end_angle=270+sweep/2;})}>{sweep}°</button>
            {/each}
          </div>
          {@render meterStyle(selectedNode)}
          <label class="ins-field"><span>Label</span><input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} /></label>
          <div class="ins-grid-2">
            <label class="ins-field"><span>Start Angle (deg)</span><input type="number" value={selectedNode.start_angle ?? 135} oninput={(e) => editSelectedNode((n) => (n.start_angle = numInput((e.currentTarget as HTMLInputElement).value, 135)))} /></label>
            <label class="ins-field"><span>End Angle (deg)</span><input type="number" value={selectedNode.end_angle ?? 405} oninput={(e) => editSelectedNode((n) => (n.end_angle = numInput((e.currentTarget as HTMLInputElement).value, 405)))} /></label>
            <label class="ins-field"><span>Radius (px)</span><input type="number" min="12" max="1024" value={selectedNode.radius ?? 44} oninput={(e) => editSelectedNode((n) => (n.radius = numInput((e.currentTarget as HTMLInputElement).value, 44)))} /></label>
            <label class="ins-field"><span>Thickness (px)</span><input type="number" min="2" max="40" value={selectedNode.thickness ?? 9} oninput={(e) => editSelectedNode((n) => (n.thickness = numInput((e.currentTarget as HTMLInputElement).value, 9)))} /></label>
            <label class="ins-field"><span>Preview Value</span><input type="number" step="0.05" value={selectedNode.value ?? selectedNode.default_value ?? 0.75} oninput={(e) => editSelectedNode(n => { n.value = numInput(e.currentTarget.value, 0.75); n.default_value = n.value; })} /></label>
            <label class="ins-field"><span>Format</span><input class="mono" placeholder="Auto (%)" value={selectedNode.format ?? ""} oninput={(e) => editSelectedNode((n) => (n.format = (e.currentTarget as HTMLInputElement).value))} /></label>
          </div>
          <div class="ins-check-grid">
            <label class="ins-inline-chk"><input type="checkbox" checked={!!selectedNode.glow} onchange={(e) => editSelectedNode((n) => (n.glow = (e.currentTarget as HTMLInputElement).checked))} /><span>Glow Effect</span></label>
            <label class="ins-inline-chk"><input type="checkbox" checked={selectedNode.show_value !== false} onchange={(e) => editSelectedNode((n) => (n.show_value = (e.currentTarget as HTMLInputElement).checked))} /><span>Show Value</span></label>
          </div>
          {@render colorAlphaRow("Track Color", selectedNode.track_color, "#252B3B99", (hex) => editSelectedNode((n) => (n.track_color = hex)))}
          {@render colorAlphaRow("Fill Start", selectedNode.fill_color, doc.theme.accent, (hex) => editSelectedNode((n) => (n.fill_color = hex)))}
          {@render colorAlphaRow("Fill Gradient End", selectedNode.fill_gradient_end, doc.theme.accent_secondary ?? doc.theme.accent, (hex) => editSelectedNode((n) => (n.fill_gradient_end = hex)))}

        {:else if selectedNode.kind === "bar"}
          <label class="ins-field"><span>Label</span><input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} /></label>
          <div class="ins-grid-3">
            <label class="ins-field"><span>Ticks</span><input type="number" min="0" max="128" value={selectedNode.ticks ?? 5} oninput={(e) => editSelectedNode((n) => (n.ticks = numInput((e.currentTarget as HTMLInputElement).value, 5)))} /></label>
            <label class="ins-field"><span>Value</span><input type="number" step="0.05" value={selectedNode.value ?? 0.65} oninput={(e) => editSelectedNode((n) => (n.value = numInput((e.currentTarget as HTMLInputElement).value, 0.65)))} /></label>
            <label class="ins-field"><span>Max</span><input type="number" step="0.1" value={selectedNode.max ?? 1} oninput={(e) => editSelectedNode((n) => (n.max = numInput((e.currentTarget as HTMLInputElement).value, 1)))} /></label>
          </div>
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedNode.show_value !== false} onchange={(e) => editSelectedNode((n) => (n.show_value = (e.currentTarget as HTMLInputElement).checked))} /><span>Show Value</span></label>
          {@render colorAlphaRow("Fill Start", selectedNode.fill_color, doc.theme.accent, (hex) => editSelectedNode((n) => (n.fill_color = hex)))}
          {@render colorAlphaRow("Fill End", selectedNode.fill_gradient_end, doc.theme.accent_secondary ?? doc.theme.accent, (hex) => editSelectedNode((n) => (n.fill_gradient_end = hex)))}

        {:else if selectedNode.kind === "radial_menu"}
          <div class="ins-grid-3">
            <label class="ins-field"><span>Inner R</span><input type="number" min="20" max="160" value={selectedNode.inner_radius ?? 56} oninput={(e) => editSelectedNode((n) => (n.inner_radius = numInput((e.currentTarget as HTMLInputElement).value, 56)))} /></label>
            <label class="ins-field"><span>Outer R</span><input type="number" min="50" max="260" value={selectedNode.outer_radius ?? 138} oninput={(e) => editSelectedNode((n) => (n.outer_radius = numInput((e.currentTarget as HTMLInputElement).value, 138)))} /></label>
            <label class="ins-field"><span>Gap (deg)</span><input type="number" min="0" max="20" value={selectedNode.gap_deg ?? 4} oninput={(e) => editSelectedNode((n) => (n.gap_deg = numInput((e.currentTarget as HTMLInputElement).value, 4)))} /></label>
          </div>
          <label class="ins-field">
            <span>Center Hub Label</span>
            <input value={selectedNode.center_label ?? ""} placeholder="Quick Actions" oninput={(e) => editSelectedNode((n) => (n.center_label = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          <div class="ins-list-head">
            <span class="ins-lbl">Wheel Sectors ({selectedNode.items?.length ?? 0})</span>
            <button
              type="button"
              class="small"
              onclick={() =>
                editSelectedNode((n) => {
                  const arr = n.items ? [...n.items] : [];
                  const idx = arr.length + 1;
                  arr.push({
                    id: `slot_${idx}`,
                    label: `Slot ${idx}`,
                    sublabel: "Action",
                    color: "#38BDF8FF",
                    action: `radial_action_${idx}`,
                  });
                  n.items = arr;
                })}
            >+ Sector</button>
          </div>
          <div class="ins-sector-list">
            {#each selectedNode.items ?? [] as item, si (item.id + "_" + si)}
              {@const cParsed = parseHexColor(item.color, doc.theme.accent)}
              <div class="ins-sector-card">
                <div class="ins-sector-top">
                  <input
                    type="color"
                    class="ins-color-pick"
                    value={cParsed.hex6}
                    oninput={(e) => editSelectedNode((n) => { if (n.items?.[si]) n.items[si].color = composeHexAlpha((e.currentTarget as HTMLInputElement).value, 1); })}
                  />
                  <input
                    value={item.label}
                    placeholder="Label"
                    oninput={(e) => editSelectedNode((n) => { if (n.items?.[si]) n.items[si].label = (e.currentTarget as HTMLInputElement).value; })}
                  />
                  <button type="button" class="small ghost" title="Remove sector" onclick={() => editSelectedNode((n) => { n.items?.splice(si, 1); })}>
                    <Icon name="x" size={12} />
                  </button>
                </div>
                <div class="ins-grid-2">
                  <input
                    value={item.sublabel ?? ""}
                    placeholder="Sublabel"
                    oninput={(e) => editSelectedNode((n) => { if (n.items?.[si]) n.items[si].sublabel = (e.currentTarget as HTMLInputElement).value; })}
                  />
                  <input
                    class="mono"
                    value={item.action}
                    placeholder="action_name"
                    oninput={(e) => editSelectedNode((n) => { if (n.items?.[si]) n.items[si].action = (e.currentTarget as HTMLInputElement).value; })}
                  />
                </div>
                {#if bindableControlGroups.length > 0}
                  <select
                    class="ins-bind-sel"
                    value={item.action_widget ?? ""}
                    title="Trigger Mod Button or Checkbox"
                    onchange={(e) =>
                      editSelectedNode((n) => {
                        const v = (e.currentTarget as HTMLSelectElement).value.trim();
                        if (n.items?.[si]) {
                          if (v) n.items[si].action_widget = v;
                          else delete n.items[si].action_widget;
                        }
                      })}
                  >
                    <option value="">Mod control action: none</option>
                    {#each bindableControlGroups as grp}
                      {@const acts = grp.items.filter((it) => it.kind === "button" || it.kind === "checkbox")}
                      {#if acts.length > 0}
                        <optgroup label={grp.panelTitle}>
                          {#each acts as it (it.ref)}
                            <option value={it.ref}>{it.label}</option>
                          {/each}
                        </optgroup>
                      {/if}
                    {/each}
                  </select>
                {/if}
              </div>
            {/each}
          </div>

        {:else if selectedNode.kind === "image"}
          {@render assetPickerField(
            "Image Texture",
            selectedNode.src ?? "",
            "assets/icon.png",
            (rel) => editSelectedNode((n) => (n.src = rel)),
            () => editSelectedNode((n) => delete n.src),
          )}
          <label class="ins-field">
            <span>Image Fit</span>
            <select
              value={selectedNode.image_fit ?? selectedNode.fit ?? "contain"}
              onchange={(e) =>
                editSelectedNode((n) => {
                  const fit = (e.currentTarget as HTMLSelectElement).value as UiImageFit;
                  n.image_fit = fit;
                  n.fit = fit;
                })}
            >
              <option value="contain">contain</option>
              <option value="cover">cover</option>
              <option value="stretch">stretch</option>
              <option value="tile">tile</option>
            </select>
          </label>
          {@render colorAlphaRow("Tint", selectedNode.tint, "#FFFFFFFF", (hex) => editSelectedNode((n) => (n.tint = hex)), () => editSelectedNode((n) => delete n.tint))}
          {@render nineSliceEditor(selectedNode.nine_slice, (v) => setNineSlice("node", v))}

        {:else if selectedNode.kind === "shape"}
          {@const shape = selectedNode.shape_kind ?? "rect"}
          <div class="ins-grid-2">
            <label class="ins-field">Shape
              <select value={shape} onchange={(e) => editSelectedNode(n => {
                n.shape_kind = e.currentTarget.value as UiShapeKind;
                delete n.points;
                const w=n.w??96,h=n.h??96;
                if(n.shape_kind==="bezier") n.points=[[0,h],[w*.4,h],[w*.6,0],[w,0]];
                if(n.shape_kind==="polyline") n.points=[[0,h],[w*.5,h*.25],[w,h*.5]];
                if (["arc","glow_ring","circle","crosshair"].includes(n.shape_kind) && (n.radius ?? 0) <= 2)
                  n.radius = Math.max(4, Math.floor(Math.min(n.w ?? 84,n.h ?? 84)/2)-4);
              })}>
                {#each UI_SHAPE_KINDS as sk}<option value={sk}>{sk}</option>{/each}
              </select>
            </label>
            <label class="ins-field">Stroke width
              <input type="number" min="1" max="80" step="0.5" value={selectedNode.stroke_width ?? 8}
                onchange={(e) => editSelectedNode(n => n.stroke_width=Math.min(80,Math.max(1,+e.currentTarget.value)))}/>
            </label>
            {#if ["arc","glow_ring","circle","crosshair"].includes(shape)}
              <label class="ins-field">Radius<input type="number" min="0" max="1024" value={selectedNode.radius ?? 48}
                onchange={(e) => editSelectedNode(n => n.radius=Math.max(0,+e.currentTarget.value))}/></label>
            {/if}
            {#if shape === "polygon"}
              <label class="ins-field">Sides<input type="number" min="3" max="32" value={selectedNode.sides ?? 6}
                onchange={(e)=>editSelectedNode(n=>{n.sides=Math.min(32,Math.max(3,Math.round(+e.currentTarget.value)));delete n.points;})}/></label>
            {/if}
            {#if ["rect","polygon","circle","frame"].includes(shape)}
              <label class="ins-inline-chk"><input type="checkbox" checked={selectedNode.filled!==false}
                onchange={(e)=>editSelectedNode(n=>n.filled=e.currentTarget.checked)}/>Fill interior</label>
            {/if}
          </div>
          {#if ["polygon","bezier","polyline"].includes(shape)}
            {#key selectedNode.id + shape}
              <UiPathEditor node={selectedNode} edit={editSelectedNode} />
            {/key}
          {/if}
          {#if shape === "arc"}
            <div class="ins-grid-2">
              <label class="ins-field">Start angle (°)<input type="number" value={selectedNode.start_angle??-90}
                onchange={(e)=>editSelectedNode(n=>n.start_angle=+e.currentTarget.value)}/></label>
              <label class="ins-field">End angle (°)<input type="number" value={selectedNode.end_angle??270}
                onchange={(e)=>editSelectedNode(n=>n.end_angle=+e.currentTarget.value)}/></label>
            </div>
          {:else if shape === "line"}
            <div class="ins-grid-2">
              <label class="ins-field">End X<input type="number" value={selectedNode.x2??selectedNode.w??84}
                onchange={(e)=>editSelectedNode(n=>n.x2=+e.currentTarget.value)}/></label>
              <label class="ins-field">End Y<input type="number" value={selectedNode.y2??0}
                onchange={(e)=>editSelectedNode(n=>n.y2=+e.currentTarget.value)}/></label>
            </div>
          {/if}
          {#if shape !== "line"}
            {@render colorAlphaRow("Fill", selectedNode.fill, doc.theme.accent, hex=>editSelectedNode(n=>n.fill=hex))}
          {/if}
          {#if ["rect","arc","frame","polygon"].includes(shape)}
            {@render colorAlphaRow("Gradient end", selectedNode.fill_gradient_end, selectedNode.fill??doc.theme.accent,
              hex=>editSelectedNode(n=>n.fill_gradient_end=hex), ()=>editSelectedNode(n=>delete n.fill_gradient_end))}
          {/if}
          {#if shape!=="arc" && shape!=="glow_ring"}
            {@render colorAlphaRow("Stroke", selectedNode.stroke, doc.theme.border, hex=>editSelectedNode(n=>n.stroke=hex),
              ()=>editSelectedNode(n=>delete n.stroke))}
          {/if}

        {:else}
          <div class="ins-muted-note">No extra widget parameters for "{selectedNode.kind}". Use Layout, Style, or Bind tabs.</div>
        {/if}
      </div>

    <!-- ==================== STYLE TAB ==================== -->
    {:else if activeTab === "style"}
      {#if selection.kind === "theme"}
        <div class="ins-box">
          {#if embedded}
            <span class="ins-sec-title">Player page</span>
            <span>Use Mod Controls to add working buttons, sliders and switches. Edit the frame under Mod Menu.</span>
          {:else}
          <span class="ins-sec-title">Document Identity</span>
          <div class="ins-grid-2">
            <label class="ins-field">
              <span>Document ID</span>
              <input class="mono" value={doc.id} onchange={(e) => onUpdateDoc((d) => (d.id = sanitizeUiId((e.currentTarget as HTMLInputElement).value, d.id)))} />
            </label>
            <label class="ins-field">
              <span>Title</span>
              <input value={doc.title} oninput={(e) => onUpdateDoc((d) => (d.title = (e.currentTarget as HTMLInputElement).value))} />
            </label>
          </div>
          <label class="ins-inline-chk">
            <input
              type="checkbox"
              checked={Boolean(doc.replace_default_ui)}
              onchange={(e) =>
                onUpdateDoc((d) => {
                  const v = (e.currentTarget as HTMLInputElement).checked;
                  if (v) d.replace_default_ui = true;
                  else delete d.replace_default_ui;
                })}
            />
            <span>Replace default mod menu</span>
          </label>
          <div class="ins-muted-note">Suppresses the mod's stock BSX ImGui menu while this Custom UI is active.</div>
          {/if}
        </div>

        <div class="ins-box">
          <span class="ins-sec-title">Color themes</span>
          <div class="ins-muted-note">Linked colors follow the theme. Choose Fixed on a layer to keep its own color.</div>
          <div class="preset-grid">
            {#each UI_THEME_PRESETS as preset (preset.id)}
              <button
                type="button"
                class="preset-card"
                class:on={activePalette(doc.theme) === preset.id}
                title={preset.tagline}
                aria-pressed={activePalette(doc.theme) === preset.id}
                style:background={preset.theme.bg}
                style:color={preset.theme.text}
                onclick={() => onApplyPreset(preset.id)}
              >
                <span class="preset-name">{preset.name}
                  {#if activePalette(doc.theme) === preset.id}<Icon name="check" size={14} stroke={2.2}/>{/if}
                </span>
                <span class="preset-strip" aria-hidden="true">
                  {#each preset.swatches as sw}
                    <span style:background={sw}></span>
                  {/each}
                </span>
              </button>
            {/each}
          </div>
        </div>

        <div class="ins-box">
          <span class="ins-sec-title">Colors & Gradients</span>
          {@render colorAlphaRow("Background", doc.theme.bg, "#0D1015F5", (h) => onUpdateDoc((d) => (d.theme.bg = h)))}
          {@render colorAlphaRow("Background Gradient End", doc.theme.bg_gradient_end, doc.theme.bg, (h) => onUpdateDoc((d) => (d.theme.bg_gradient_end = h)), () => onUpdateDoc((d) => delete d.theme.bg_gradient_end))}
          {@render colorAlphaRow("Card / Surface", doc.theme.surface, "#171B22F5", (h) => onUpdateDoc((d) => (d.theme.surface = h)))}
          {@render colorAlphaRow("Primary Accent", doc.theme.accent, "#F04B60FF", (h) => onUpdateDoc((d) => (d.theme.accent = h)))}
          {@render colorAlphaRow("Secondary Accent", doc.theme.accent_secondary, "#D7263DFF", (h) => onUpdateDoc((d) => (d.theme.accent_secondary = h)), () => onUpdateDoc((d) => delete d.theme.accent_secondary))}
          {@render colorAlphaRow("Primary Text", doc.theme.text, "#F1F2F4FF", (h) => onUpdateDoc((d) => (d.theme.text = h)))}
          {@render colorAlphaRow("Muted Text", doc.theme.text_muted, "#A0A7B2FF", (h) => onUpdateDoc((d) => (d.theme.text_muted = h)))}
          {@render colorAlphaRow("Border Color", doc.theme.border, "#2A2F38FF", (h) => onUpdateDoc((d) => (d.theme.border = h)))}
        </div>

        <div class="ins-box">
          <span class="ins-sec-title">Borders, Corners, Shadows & Spacing</span>
          <div class="ins-grid-2">
            <label class="ins-field"><span>Border Width</span><input type="number" min="0" max="8" value={doc.theme.border_width} oninput={(e) => onUpdateDoc((d) => (d.theme.border_width = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 1))))} /></label>
            <label class="ins-field"><span>Corner Radius</span><input type="number" min="0" max="32" value={doc.theme.radius} oninput={(e) => onUpdateDoc((d) => (d.theme.radius = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 2))))} /></label>
            <label class="ins-field"><span>Shadow Alpha</span><input type="number" min="0" max="1" step="0.05" value={doc.theme.shadow_alpha} oninput={(e) => onUpdateDoc((d) => (d.theme.shadow_alpha = Math.max(0, Math.min(1, numInput((e.currentTarget as HTMLInputElement).value, 0)))))} /></label>
            <label class="ins-field"><span>Shadow Size</span><input type="number" min="0" max="64" value={doc.theme.shadow_size} oninput={(e) => onUpdateDoc((d) => (d.theme.shadow_size = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 0))))} /></label>
            <label class="ins-field"><span>Padding (px)</span><input type="number" min="0" max="48" value={doc.theme.padding} oninput={(e) => onUpdateDoc((d) => (d.theme.padding = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 12))))} /></label>
            <label class="ins-field"><span>Spacing (px)</span><input type="number" min="0" max="32" value={doc.theme.spacing} oninput={(e) => onUpdateDoc((d) => (d.theme.spacing = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 8))))} /></label>
          </div>
        </div>

        {@render nineSliceEditor(doc.theme.nine_slice, (v) => setNineSlice("theme", v))}

      {:else}
        {#if selection.kind==="surface" || (selectedNode && ["button","card","badge"].includes(selectedNode.kind)) || (selectedNode?.kind==="shape" && (selectedNode.shape_kind??"rect")==="rect")}
          <div class="ins-box">
            <div class="ins-row-head">
              <span class="ins-sec-title">Edges</span>
              <button type="button" class="link-mini" onclick={()=>editActiveStyle(st=>{
                delete st.edge;delete st.corners;delete st.border_edges;delete st.stroke_style;delete st.gradient_angle;
              })}>Reset edges</button>
            </div>
            <div class="ins-grid-4">
              {#each ["square","round","cut","pill"] as edge}
                <button type="button" class="edge-choice" aria-pressed={(activeStyle.edge??"round")===edge}
                  onclick={()=>editActiveStyle(st=>{st.edge=edge as UiStyleOverride["edge"];
                    if ((edge==="cut"||edge==="round") && !st.corners && !st.radius) st.radius=10;})}>
                  <svg width="26" height="14" viewBox="0 0 26 14" aria-hidden="true">
                    {#if edge==="cut"}<path d="M1 6L6 1H20L25 6V8L20 13H6L1 8Z"/>
                    {:else}<rect x="1" y="1" width="24" height="12" rx={edge==="round"?3:edge==="pill"?6:0}/>{/if}
                  </svg>{edge}
                </button>
              {/each}
            </div>
            {#if !["square","pill"].includes(activeStyle.edge??"round")}
              <label class="ins-inline-chk"><input type="checkbox" checked={!!activeStyle.corners}
                onchange={e=>editActiveStyle(st=>{const r=st.radius??doc.theme.radius;
                  if(e.currentTarget.checked) st.corners=[r,r,r,r];else delete st.corners;})}/>Independent corners</label>
              {#if activeStyle.corners}
                <div class="ins-grid-2">
                  {#each [0,1,3,2] as corner}
                    <label class="ins-field">{["Top left","Top right","Bottom right","Bottom left"][corner]}
                      <input type="number" min="0" max="4096" value={activeStyle.corners[corner]}
                        oninput={e=>editActiveStyle(st=>{if(st.corners)st.corners[corner]=Math.max(0,Math.min(4096,+e.currentTarget.value));})}/>
                    </label>
                  {/each}
                </div>
              {/if}
            {/if}
            <div class="ins-grid-4">
              {#each ["Top","Right","Bottom","Left"] as side,i}
                {@const id="trbl"[i]}
                <button type="button" class="edge-choice" aria-pressed={(activeStyle.border_edges??"trbl").includes(id)}
                  onclick={()=>editActiveStyle(st=>{
                    const mask=st.border_edges??"trbl";
                    st.border_edges=[..."trbl"].filter(k=>k===id?!mask.includes(k):mask.includes(k)).join("");
                  })}>{side}</button>
              {/each}
            </div>
            <div class="ins-grid-2">
              <label class="ins-field">Outline<select value={activeStyle.stroke_style??"solid"} onchange={e=>editActiveStyle(st=>st.stroke_style=e.currentTarget.value as UiStyleOverride["stroke_style"])}>
                <option value="solid">Solid</option><option value="dashed">Dashed</option><option value="dotted">Dotted</option>
              </select></label>
              <label class="ins-field">Gradient (°)<input type="number" min="-360" max="360" placeholder="Auto" value={activeStyle.gradient_angle??""}
                oninput={e=>editActiveStyle(st=>{if(e.currentTarget.value==="")delete st.gradient_angle;else st.gradient_angle=Math.max(-360,Math.min(360,+e.currentTarget.value));})}/></label>
            </div>
            {#if selection.kind==="surface" && selectedSurface?.show_title_bar && (selectedSurface.kind==="window" || selectedSurface.kind==="drawer")}
              <label class="ins-inline-chk"><input type="checkbox" checked={activeStyle.top_rule??true}
                onchange={e=>editActiveStyle(st=>st.top_rule=e.currentTarget.checked)}/>Title accent line</label>
            {/if}
            {#if selectedNode?.kind==="button"}
              {@render colorAlphaRow("Hover",activeStyle.hover_bg,doc.theme.accent,h=>editActiveStyle(st=>st.hover_bg=h),()=>editActiveStyle(st=>delete st.hover_bg))}
              {@render colorAlphaRow("Pressed",activeStyle.pressed_bg,doc.theme.accent_secondary??doc.theme.accent,h=>editActiveStyle(st=>st.pressed_bg=h),()=>editActiveStyle(st=>delete st.pressed_bg))}
              {@render colorAlphaRow("Selected",activeStyle.selected_bg,doc.theme.accent,h=>editActiveStyle(st=>st.selected_bg=h),()=>editActiveStyle(st=>delete st.selected_bg))}
              {@render colorAlphaRow("Selected text",activeStyle.selected_color,doc.theme.text,h=>editActiveStyle(st=>st.selected_color=h),()=>editActiveStyle(st=>delete st.selected_color))}
            {/if}
          </div>
        {/if}
        <div class="ins-box">
          <div class="ins-row-head">
            <span class="ins-sec-title">Style Overrides ({selection.kind})</span>
            <button type="button" class="link-mini" onclick={clearActiveStyle}>Clear all</button>
          </div>
          {@render colorAlphaRow("Background", activeStyle.bg, doc.theme.bg, (h) => editActiveStyle((st) => (st.bg = h)), () => editActiveStyle((st) => delete st.bg))}
          {@render colorAlphaRow("Gradient End", activeStyle.bg_gradient_end, doc.theme.bg_gradient_end ?? doc.theme.bg, (h) => editActiveStyle((st) => (st.bg_gradient_end = h)), () => editActiveStyle((st) => delete st.bg_gradient_end))}
          {@render colorAlphaRow("Text Color", activeStyle.text??activeStyle.color, doc.theme.text,
            h=>editActiveStyle(st=>{delete st.text;st.color=h;}), ()=>editActiveStyle(st=>{delete st.color;delete st.text;}))}
          {#if selectedNode && ["label","heading","button"].includes(selectedNode.kind)}
            <label class="ins-field">Alignment<select value={activeStyle.text_align??""} onchange={e=>editActiveStyle(st=>{
              if(e.currentTarget.value)st.text_align=e.currentTarget.value;else delete st.text_align;
            })}>
              <option value="">Automatic</option><option value="left">Left</option><option value="center">Center</option><option value="right">Right</option>
            </select></label>
            <div class="ins-grid-2">
              <label class="ins-field">Vertical<select value={activeStyle.vertical_align??"center"}
                onchange={e=>editActiveStyle(st=>{
                  if(e.currentTarget.value!=="center")st.vertical_align=e.currentTarget.value;else delete st.vertical_align;
                })}>
                <option value="top">Top</option><option value="center">Middle</option><option value="bottom">Bottom</option>
              </select></label>
              <label class="ins-field">Overflow<select value={activeStyle.text_overflow??""}
                onchange={e=>editActiveStyle(st=>{
                  if(e.currentTarget.value)st.text_overflow=e.currentTarget.value;else delete st.text_overflow;
                })}>
                <option value="">Automatic</option><option value="wrap">Wrap</option><option value="clip">Clip</option>
                <option value="ellipsis">Ellipsis</option><option value="shrink">Scale to fit</option>
              </select></label>
            </div>
          {/if}
          {@render colorAlphaRow("Accent", activeStyle.accent, doc.theme.accent, (h) => editActiveStyle((st) => (st.accent = h)), () => editActiveStyle((st) => delete st.accent))}
          {@render colorAlphaRow("Border", activeStyle.border, doc.theme.border, (h) => editActiveStyle((st) => (st.border = h)), () => editActiveStyle((st) => delete st.border))}

          <div class="ins-grid-2">
            <label class="ins-field"><span>Border W</span><input type="number" min="0" max="8" placeholder="inherit" value={activeStyle.border_width ?? ""} oninput={(e) => editActiveStyle((st) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete st.border_width; else st.border_width = v; })} /></label>
            <label class="ins-field"><span>Radius</span><input type="number" min="0" max="4096" disabled={!!activeStyle.corners} placeholder="inherit" value={activeStyle.radius ?? ""} oninput={(e) => editActiveStyle((st) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete st.radius; else st.radius = v; })} /></label>
            <label class="ins-field"><span>Padding</span><input type="number" min="0" max="48" placeholder="inherit" value={activeStyle.padding ?? ""} oninput={(e) => editActiveStyle((st) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete st.padding; else st.padding = v; })} /></label>
            <label class="ins-field"><span>Opacity</span><input type="number" min="0" max="1" step="0.05" placeholder="1.0" value={activeStyle.opacity ?? ""} oninput={(e) => editActiveStyle((st) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete st.opacity; else st.opacity = Math.max(0, Math.min(1, v)); })} /></label>
            <label class="ins-field"><span>Shadow Alpha</span><input type="number" min="0" max="1" step="0.05" placeholder="inherit" value={activeStyle.shadow_alpha ?? ""} oninput={(e) => editActiveStyle((st) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete st.shadow_alpha; else st.shadow_alpha = Math.max(0, Math.min(1, v)); })} /></label>
            <label class="ins-field"><span>Shadow Size</span><input type="number" min="0" max="64" placeholder="inherit" value={activeStyle.shadow_size ?? ""} oninput={(e) => editActiveStyle((st) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete st.shadow_size; else st.shadow_size = Math.max(0, v); })} /></label>
          </div>
        </div>
        {@render nineSliceEditor(activeStyle.nine_slice, (v) => setNineSlice("style", v))}
      {/if}

    <!-- ==================== FONTS / TYPOGRAPHY TAB ==================== -->
    {:else if activeTab === "fonts"}
      <div class="ins-box">
        <span class="ins-sec-title">Typography ({selection.kind === "theme" ? "Global Theme" : selection.kind})</span>
        {#if selection.kind === "theme"}
          <div class="ins-grid-2">
            <label class="ins-field">
              <span>Default Font</span>
              <select value={doc.theme.font ?? ""} onchange={(e) => onUpdateDoc((d) => (d.theme.font = (e.currentTarget as HTMLSelectElement).value))}>
                <option value="">Overlay Default</option>
                {#each doc.fonts as f}<option value={f.id}>{f.id} ({f.size}px)</option>{/each}
              </select>
            </label>
            <label class="ins-field">
              <span>Base Size (px)</span>
              <input type="number" min="10" max="36" value={doc.theme.font_size} oninput={(e) => onUpdateDoc((d) => (d.theme.font_size = Math.max(10, Math.min(36, numInput((e.currentTarget as HTMLInputElement).value, 14)))))} />
            </label>
          </div>
        {:else}
          <div class="ins-grid-2">
            <label class="ins-field">
              <span>Font Override</span>
              <select value={activeStyle.font ?? ""} onchange={(e) => editActiveStyle((st) => { const v = (e.currentTarget as HTMLSelectElement).value; if (!v) delete st.font; else st.font = v; })}>
                <option value="">Inherit Theme</option>
                {#each doc.fonts as f}<option value={f.id}>{f.id} ({f.size}px)</option>{/each}
              </select>
            </label>
            <label class="ins-field">
              <span>Size Override (px)</span>
              <input type="number" min="8" max="48" placeholder="inherit" value={activeStyle.font_size ?? ""} oninput={(e) => editActiveStyle((st) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete st.font_size; else st.font_size = v; })} />
            </label>
          </div>
        {/if}
      </div>

      <div class="ins-box">
        <div class="ins-row-head">
          <span class="ins-sec-title">Mod-Bundled Fonts (.ttf / .otf)</span>
          <button type="button" class="small" onclick={addFont}>+ Add Font</button>
        </div>
        <div class="ins-muted-note">Paths stay relative to the script folder (e.g. fonts/Cinzel.ttf). Parent traversal (..) is rejected by BSX.</div>
        {#if doc.fonts.length === 0}
          <div class="ins-muted-note">No custom fonts defined yet.</div>
        {:else}
          <div class="ins-sector-list">
            {#each doc.fonts as f, fi}
              <div class="ins-sector-card">
                <div class="ins-sector-top">
                  <input
                    class="mono"
                    value={f.id}
                    placeholder="font_id"
                    onchange={(e) => onUpdateDoc((d) => { d.fonts[fi].id = sanitizeUiId((e.currentTarget as HTMLInputElement).value, d.fonts[fi].id); })}
                  />
                  <input
                    type="number"
                    min="8"
                    max="72"
                    class="ins-num-sm"
                    value={f.size}
                    oninput={(e) => onUpdateDoc((d) => { d.fonts[fi].size = numInput((e.currentTarget as HTMLInputElement).value, 15); })}
                  />
                  <button type="button" class="small ghost" onclick={() => removeFont(fi)}><Icon name="x" size={12} /></button>
                </div>
                <input
                  class="mono"
                  value={f.file}
                  placeholder="fonts/MyFont.ttf"
                  oninput={(e) => onUpdateDoc((d) => { d.fonts[fi].file = (e.currentTarget as HTMLInputElement).value; })}
                />
              </div>
            {/each}
          </div>
        {/if}
      </div>

    <!-- ==================== BINDING & VISIBILITY TAB ==================== -->
    {:else if activeTab === "bind" && selection.kind === "surface" && selectedSurface}
      <div class="ins-box">
        <span class="ins-sec-title">Surface Hotkey & Visibility</span>
        <label class="ins-field">
          <span>Toggle Hotkey</span>
          <input
            class="mono"
            value={selectedSurface.hotkey ?? ""}
            placeholder="f8, tab, ctrl+shift+u"
            oninput={(e) => editSelectedSurface((s) => { const v = (e.currentTarget as HTMLInputElement).value.trim(); if (!v) delete s.hotkey; else s.hotkey = v; })}
          />
        </label>
        <label class="ins-field">
          <span>Visible When (Expression)</span>
          <input
            class="mono"
            value={selectedSurface.visible_when ?? ""}
            placeholder="state.hud_enabled && !state.menu_open"
            oninput={(e) => editSelectedSurface((s) => { const v = (e.currentTarget as HTMLInputElement).value.trim(); if (!v) delete s.visible_when; else s.visible_when = v; })}
          />
        </label>
        <div class="ins-muted-note">Supported operators: state.key, !state.key, ==, !=, &lt;, &lt;=, &gt;, &gt;=, &amp;&amp;, ||</div>
      </div>

    {:else if activeTab === "bind" && selection.kind === "node" && selectedNode}
      <div class="ins-box">
        <span class="ins-sec-title">Live Mod Control Link</span>
        {#if selectedNode.kind === "xy_pad"}
          {@render modControlSelect("Bind X to Mod Control", selectedNode.bind_widget_x, (ref) =>
            editSelectedNode((n) => {
              if (ref) n.bind_widget_x = ref;
              else delete n.bind_widget_x;
            }), ["slider", "drag_float"])}
          {@render modControlSelect("Bind Y to Mod Control", selectedNode.bind_widget_y, (ref) =>
            editSelectedNode((n) => {
              if (ref) n.bind_widget_y = ref;
              else delete n.bind_widget_y;
            }), ["slider", "drag_float"])}
        {:else if selectedNode.kind === "button"}
          <label class="ins-field">Selected when
            <input class="mono" placeholder='state.mode == "portrait"' value={selectedNode.selected_when??""}
              oninput={e=>editSelectedNode(n=>n.selected_when=e.currentTarget.value)}/>
          </label>
          <label class="ins-field">Toggle a switch on click
            <input class="mono" placeholder="State key, e.g. pinned" value={selectedNode.toggle_state??""}
              onchange={e=>editSelectedNode(n=>{
                const v=e.currentTarget.value.trim();
                if(v)n.toggle_state=v;else delete n.toggle_state;
              })}/>
          </label>
          <label class="ins-field">Step a number on click
            <input class="mono" placeholder="State key, e.g. page" value={selectedNode.step_state?.key??""}
              onchange={e=>editSelectedNode(n=>{
                const key=e.currentTarget.value.trim();
                if(key)n.step_state={...n.step_state,key};else delete n.step_state;
              })}/>
          </label>
          {#if selectedNode.step_state}
            <div class="ins-grid-3">
            {#each ["by","min","max"] as key}
              {@const k=key as "by"|"min"|"max"}
              <label class="ins-field">{key==="by"?"Step":key==="min"?"Min":"Max"}
                <input type="number" step="any" value={selectedNode.step_state[k]??(k==="min"?0:k==="by"?1:100)}
                  onchange={e=>editSelectedNode(n=>{if(n.step_state)n.step_state[k]=+e.currentTarget.value})}/></label>
            {/each}
            </div>
            <label class="ins-inline-chk"><input type="checkbox" checked={selectedNode.step_state.wrap??false}
              onchange={e=>editSelectedNode(n=>{if(n.step_state)n.step_state.wrap=e.currentTarget.checked})}/>Wrap around</label>
          {/if}
          <span class="ins-sec-title">Set local values on click</span>
          {#each Object.entries(selectedNode.set_state??{}) as [path,value]}
            <div class="state-row">
              <input aria-label="State path" value={path} onchange={(e)=>{
                const k=e.currentTarget.value.trim();
                if(!/^[a-zA-Z0-9_]+(\.[a-zA-Z0-9_]+){0,7}$/.test(k)||k.length>96||Object.hasOwn(selectedNode?.set_state??{},k)) {e.currentTarget.value=path;return;}
                editSelectedNode(n=>{if(n.set_state){delete n.set_state[path];n.set_state={...n.set_state,[k]:value};}});
              }}/>
              <input aria-label="State value" value={JSON.stringify(value)} onchange={e=>{
                let v:string|boolean|number;
                try {v=JSON.parse(e.currentTarget.value);} catch {v=e.currentTarget.value;}
                if(!["boolean","string","number"].includes(typeof v)) {e.currentTarget.value=JSON.stringify(value);return;}
                editSelectedNode(n=>{n.set_state={...n.set_state,[path]:v};});
              }}/>
              <button type="button" aria-label="Remove assignment" onclick={()=>editSelectedNode(n=>{delete n.set_state?.[path];})}>×</button>
            </div>
          {/each}
          <button type="button" disabled={Object.keys(selectedNode.set_state??{}).length>=16}
            onclick={()=>editSelectedNode(n=>{
              let i=1;while(Object.hasOwn(n.set_state??{},"field"+i)) i++;
              n.set_state={...n.set_state,["field"+i]:true};
            })}>+ Set value</button>
          <div class="ins-muted-note">Use a control's Bind key and a number, true, false or quoted text. These changes run before the click event.</div>
          {@render modControlSelect("Trigger Mod Control (action_widget)", selectedNode.action_widget, (ref) =>
            editSelectedNode((n) => {
              if (ref) n.action_widget = ref;
              else delete n.action_widget;
            }), ["button", "checkbox"])}
        {:else}
          {@render modControlSelect("Bind to Mod Control (bind_widget)", selectedNode.bind_widget, (ref) =>
            editSelectedNode((n) => {
              if (ref) n.bind_widget = ref;
              else delete n.bind_widget;
            }))}
        {/if}
        <div class="ins-muted-note">Reads and writes the mod's live BSX.Lua.UI/6 control directly in-game without editing Lua.</div>
      </div>

      <div class="ins-box">
        <span class="ins-sec-title">Lua State Binding & Events</span>
        {#if selectedNode.kind === "xy_pad"}
          <div class="ins-grid-2">
            <label class="ins-field">
              <span>Bind X Key</span>
              <input class="mono" value={selectedNode.bind_x ?? ""} placeholder="offset_x" oninput={(e) => editSelectedNode((n) => (n.bind_x = (e.currentTarget as HTMLInputElement).value.trim()))} />
            </label>
            <label class="ins-field">
              <span>Bind Y Key</span>
              <input class="mono" value={selectedNode.bind_y ?? ""} placeholder="offset_y" oninput={(e) => editSelectedNode((n) => (n.bind_y = (e.currentTarget as HTMLInputElement).value.trim()))} />
            </label>
          </div>
        {:else}
          <label class="ins-field">
            <span>State Bind Key</span>
            <input
              class="mono"
              value={selectedNode.bind ?? ""}
              placeholder="e.g. damage_mult"
              oninput={(e) => editSelectedNode((n) => { const v = (e.currentTarget as HTMLInputElement).value.trim(); if (!v) delete n.bind; else n.bind = v; })}
            />
          </label>
        {/if}

        {#if selectedNode.kind === "button"}
          <label class="ins-field">
            <span>Action Event Name</span>
            <input
              class="mono"
              value={selectedNode.action ?? ""}
              placeholder="apply_settings"
              oninput={(e) => editSelectedNode((n) => (n.action = (e.currentTarget as HTMLInputElement).value.trim()))}
            />
          </label>
        {/if}

        <label class="ins-field">
          <span>Tooltip</span>
          <textarea rows="3" value={selectedNode.tooltip ?? ""}
            placeholder="Hover hint shown in overlay"
            oninput={e=>editSelectedNode(n=>{ const v = e.currentTarget.value; if (v) n.tooltip = v; else delete n.tooltip; })}
          ></textarea>
        </label>
      </div>

      <div class="ins-box">
        <span class="ins-sec-title">Conditional Rules</span>
        <label class="ins-field">
          <span>Visible When</span>
          <input
            class="mono"
            value={selectedNode.visible_when ?? ""}
            placeholder="state.mod_enabled"
            oninput={(e) => editSelectedNode((n) => { const v = (e.currentTarget as HTMLInputElement).value.trim(); if (!v) delete n.visible_when; else n.visible_when = v; })}
          />
        </label>
        <label class="ins-field">
          <span>Disabled When</span>
          <input
            class="mono"
            value={selectedNode.disabled_when ?? ""}
            placeholder="!state.mod_enabled"
            oninput={(e) => editSelectedNode((n) => { const v = (e.currentTarget as HTMLInputElement).value.trim(); if (!v) delete n.disabled_when; else n.disabled_when = v; })}
          />
        </label>
        <div class="ins-muted-note">Examples: state.enabled, state.mode == 'Combat', state.hp_ratio &lt; 0.5</div>
      </div>
    {/if}
  </div>
</div>

<style>
  .locked-note {display:flex;align-items:center;gap:8px;font-size:12px;padding:12px;color:#edc583}
  .ins-body[inert] {opacity:.55}
  .ins-root {
    display: flex;
    flex-direction: column;
    height: 100%;
    min-height: 0;
    min-width: 0;
    width: clamp(264px, 22vw, 332px);
    flex: none;
    overflow: hidden;
    background: var(--side);
    border-left: 1px solid var(--line);
  }

  .ins-header {
    padding: 7px 10px;
    border-bottom: 1px solid var(--line);
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    flex-wrap: wrap;
    min-width: 0;
  }

  .ins-header-title {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
    font-size: 12px;
  }

  .ins-header-title strong {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .ins-quick-acts {
    display: flex;
    align-items: center;
    gap: 3px;
    flex: none;
  }

  .ins-tabs {
    display: flex;
    border-bottom: 1px solid var(--line);
    background: var(--bg);
    padding: 0 2px;
    min-width: 0;
    overflow: hidden;
    flex: none;
  }

  .ins-tab {
    flex: 1 1 0;
    min-width: 0;
    border: none;
    border-radius: 0;
    border-bottom: 2px solid transparent;
    background: transparent;
    color: var(--muted);
    justify-content: center;
    padding: 6px 2px;
    min-height: 28px;
    font-size: 11px;
    font-weight: 600;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }

  .ins-tab:hover {
    color: var(--text);
    background: transparent;
  }

  .ins-tab.on {
    color: var(--text);
    border-bottom-color: var(--accent);
  }

  .ins-body {
    flex: 1;
    min-height: 0;
    min-width: 0;
    overflow-y: auto;
    overflow-x: hidden;
    padding: 8px;
    display: grid;
    gap: 8px;
    grid-auto-rows: max-content;
    align-content: start;
  }

  .ins-box {
    background: transparent;
    border-bottom: 1px solid var(--line);
    border-radius: 0;
    padding: 10px 6px 16px;
    display: grid;
    gap: 10px;
    min-width: 0;
    overflow: hidden;
  }

  .ins-sec-title {
    font-size: 10.5px;
    font-weight: 700;
    text-transform: uppercase;
    letter-spacing: 0.06em;
    color: var(--muted);
  }

  .ins-row-head,
  .ins-list-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    min-width: 0;
  }

  .ins-inline-acts {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    flex: none;
  }

  .ins-field {
    display: grid;
    gap: 3px;
    font-size: 11.5px;
    color: var(--muted);
    min-width: 0;
  }

  .ins-field input,
  .ins-field select {
    min-height: 24px;
    padding: 2px 6px;
    font-size: 11.5px;
    min-width: 0;
  }

  select.paint-link {
    margin-left:auto;
    width:auto;
    max-width:120px;
    min-height:22px;
    padding:1px 5px;
    font-size:11.5px;
    color:var(--muted);
    background-color:transparent;
    border-color:var(--line);
  }
  .ins-lbl {
    font-size: 11.5px;
    color: var(--muted);
  }

  .state-row{display:grid;grid-template-columns:1fr 1fr auto;gap:4px}.state-row input{min-width:0;width:100%}
  .edge-choice{padding:5px 1px;display:grid;place-items:center;gap:4px;text-transform:capitalize;font-size:11px}
  .edge-choice svg{fill:none;stroke:currentColor;stroke-width:1.2}
  .edge-choice[aria-pressed=true]{border-color:var(--accent,#f04b60);background:#ea415412;color:var(--text,#eee)}
  .ins-grid-2 { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 6px; }
  .ins-grid-3 { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 5px; }
  .ins-grid-4 { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 4px; }

  .ins-check-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 6px;
  }

  .ins-inline-chk {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    font-size: 11.5px;
    color: var(--text);
    cursor: pointer;
    min-width: 0;
  }

  .anchor-wrap {display:flex;align-items:center;gap:14px}
  .anchor-description {display:grid;gap:3px;font-size:13px;font-weight:550}
  .anchor-description small {color:var(--muted);font-size:11.5px;font-weight:400}
  .anchor-grid {
    display:grid;flex:none;grid-template-columns:repeat(3,28px);gap:0;padding:2px;
    background:var(--field-bg,var(--bg));border:1px solid var(--line);border-radius:8px;
  }
  .anchor-cell {
    display:grid;place-items:center;min-height:20px;height:20px;padding:0;
    border:0;background:transparent;box-shadow:none;border-radius:4px;
  }
  .anchor-cell span {width:5px;height:5px;border-radius:50%;background:#798493}
  .anchor-cell:hover {background:#fff1}
  .anchor-cell.on span {width:8px;height:8px;background:var(--accent);box-shadow:0 0 0 3px #f3546b29}
  .advanced-size summary {cursor:pointer;color:var(--muted);font-size:12px}
  .advanced-size[open] summary {margin-bottom:10px}

  .ins-col-row {
    display: grid;
    gap: 3px;
    min-width: 0;
  }

  .ins-color-controls {
    display: flex;
    align-items: center;
    gap: 4px;
    min-width: 0;
  }

  .ins-color-pick {
    width: 24px;
    height: 24px;
    min-height: 24px;
    padding: 1px;
    flex: none;
    cursor: pointer;
  }

  .ins-hex-inp {
    width: 78px;
    flex: 0 1 78px;
    min-width: 58px;
    min-height: 24px;
    padding: 2px 4px;
    font-size: 10.5px;
  }

  .ins-alpha-rng {
    flex: 1 1 32px;
    min-width: 24px;
  }

  .ins-alpha-pct {
    width: 30px;
    text-align: right;
    font-size: 10px;
    color: var(--muted);
    flex: none;
  }

  .ins-asset-pick,
  .ins-bind-field {
    display: grid;
    gap: 4px;
    min-width: 0;
  }

  .ins-asset-row {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
  }

  .ins-asset-thumb {
    width: 28px;
    height: 28px;
    object-fit: cover;
    border-radius: 2px;
    border: 1px solid var(--line2);
    background: repeating-conic-gradient(#1b2029 0% 25%, #11151b 0% 50%) 50% / 8px 8px;
    flex: none;
  }

  .ins-asset-thumb.empty {
    display: inline-grid;
    place-items: center;
    font-size: 9px;
    color: var(--muted);
  }

  .ins-asset-sel,
  .ins-bind-sel {
    flex: 1;
    min-width: 0;
    min-height: 24px;
    padding: 2px 5px;
    font-size: 11px;
  }

  .link-mini {
    all: unset;
    cursor: pointer;
    font-size: 11px;
    color: var(--muted);
    text-decoration: underline;
    white-space: nowrap;
  }

  .link-mini:hover {
    color: var(--text);
  }

  .preset-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 7px;
  }

  .preset-card {
    display: grid;
    grid-template-columns: minmax(0,1fr);
    gap: 7px;
    padding: 8px 9px;
    border: 1px solid var(--line);
    border-radius: 7px;
  }

  .preset-card:hover, .preset-card:focus-visible {border-color: var(--muted)}
  .preset-card.on {outline: 1.5px solid var(--accent);outline-offset: 1px}
  .preset-strip {
    height: 7px;
    display: grid;
    grid-template-columns: 2fr 1fr 1fr 1.5fr;
    overflow: hidden;
    border-radius: 2px;
  }

  .preset-name {
    display: flex;
    align-items: center;
    justify-content: space-between;
    font-size: 11.5px;
    line-height: 16px;
    font-weight: 600;
    white-space: normal;
    text-align: left;
  }

  .ins-opt-list,
  .ins-sector-list {
    display: grid;
    gap: 5px;
    min-width: 0;
  }

  .ins-opt-row {
    display: flex;
    align-items: center;
    gap: 4px;
    min-width: 0;
  }

  .ins-opt-row input {
    min-height: 24px;
    padding: 2px 6px;
    font-size: 11.5px;
  }

  .ins-sector-card {
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: 2px;
    padding: 6px;
    display: grid;
    gap: 5px;
    min-width: 0;
  }

  .ins-sector-top {
    display: flex;
    align-items: center;
    gap: 5px;
    min-width: 0;
  }

  .ins-sector-card input:not([type="color"]) {
    min-height: 24px;
    padding: 2px 5px;
    font-size: 11px;
  }

  .ins-num-sm {
    width: 52px;
    flex: none;
  }

  .ins-muted-note {
    font-size: 11px;
    color: var(--muted);
    line-height: 1.38;
  }

  .ins-sec-title {font-size:12.5px;font-weight:600;letter-spacing:0;text-transform:none;color:var(--text)}
  .ins-tab {font-size:12px;font-weight:500;min-height:36px}
  .variants {flex-shrink:0;background:#12151b;border-radius:8px;border:1px solid #2b3039}
  .variant-toggle {width:100%;display:flex;align-items:center;gap:8px;border:none;padding:9px 10px;background:transparent;color:#e3e7ed;font-size:12px}
  .variant-toggle span {margin-left:auto;color:var(--muted);font:11px/1.3 var(--mono)}
  .variants:has([aria-expanded=true]) {padding-bottom:8px}
  .ins-header {min-height:45px;padding:7px 14px}
  .ins-header-title strong {font-size:13px;font-weight:600}
  .ins-header .kind {border:0;background:var(--field-bg,var(--bg));border-radius:5px;color:var(--muted);font:500 10px/1.3 "Segoe UI",sans-serif;letter-spacing:.04em}
  .ins-body {padding:6px 10px 24px;gap:7px}
  .ins-box {padding:11px 6px 17px;gap:12px}
  .ins-grid-2 {gap:10px}
  .ins-field,.ins-inline-chk,.ins-chk {font-size:12px;line-height:1.45;color:var(--tool-ink,var(--muted));gap:5px}
  .ins-field input:not([type=checkbox]):not([type=range]):not([type=color]),.ins-field select,
  .ins-grid-2 select {
    min-height:30px;font-size:12.5px;font-family:inherit;font-weight:400;
    padding:5px 8px;background:var(--field-bg,var(--bg));color:var(--text);
    font-variant-numeric:tabular-nums;border:1px solid var(--line);border-radius:6px;
  }
  .ins-field input:focus-visible,.ins-field select:focus-visible {outline:1px solid var(--accent)}
  .ins-quick-acts button {border-radius:6px;padding:4px 5px}
  .ins-chk {display:flex;align-items:center}
  .ins-header {flex-wrap:nowrap}
  .ins-header-title {min-width:0}
  .ins-quick-acts {gap:1px}
  @container designer (max-width:1100px) {
    .ins-root {width:250px}
    .ins-body {padding:4px}
    .ins-tab {padding:8px 4px;font-size:11.5px}
  }
</style>
