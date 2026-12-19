<script lang="ts">
  import Icon from "./Icon.svelte";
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
    type UiNode,
    type UiNineSlice,
    type UiSelection,
    type UiShapeKind,
    type UiStyleOverride,
    type UiSurface,
    type UiSurfaceKind,
  } from "./ui_schema";
  import { UI_THEME_PRESETS } from "./ui_theme_presets";

  interface Props {
    doc: UiDocument;
    selection: UiSelection;
    onApplyPreset: (presetId: string) => void;
    onUpdateDoc: (mutator: (doc: UiDocument) => void) => void;
    onDuplicateNode: (surfaceId: string, nodeId: string) => void;
    onDeleteNode: (surfaceId: string, nodeId: string) => void;
    onMoveNode: (surfaceId: string, nodeId: string, dir: -1 | 1) => void;
  }

  let {
    doc,
    selection,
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

  const selectedNode = $derived<UiNode | null>(selectedNodeLoc?.node ?? null);

  $effect(() => {
    if (selection.kind === "theme" && (activeTab === "layout" || activeTab === "widget" || activeTab === "bind")) {
      activeTab = "style";
    }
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
    const map: Record<UiAnchor, string> = {
      top_left: "TL",
      top_center: "TC",
      top_right: "TR",
      center_left: "CL",
      center: "C",
      center_right: "CR",
      bottom_left: "BL",
      bottom_center: "BC",
      bottom_right: "BR",
    };
    return map[a];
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

  const activeStyle = $derived(getActiveStyle());
</script>

{#snippet colorAlphaRow(label: string, value: string | undefined, fallback: string, onSet: (hex8: string) => void, onClear?: () => void)}
  {@const parsed = parseHexColor(value, fallback)}
  <div class="ins-col-row">
    <div class="ins-row-head">
      <span class="ins-lbl">{label}</span>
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
        class="mono ins-hex-inp"
        value={value ?? ""}
        placeholder={fallback}
        onchange={(e) => {
          const raw = (e.currentTarget as HTMLInputElement).value.trim();
          if (!raw && onClear) onClear();
          else if (raw) onSet(raw);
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
              onSet({ image: "assets/frame_9slice.png", l: 12, t: 12, r: 12, b: 12, tint: "#FFFFFFFF" });
            } else {
              onSet(undefined);
            }
          }}
        />
        <span>Enable</span>
      </label>
    </div>
    {#if ns}
      <label class="ins-field">
        <span>Image Path (mod-relative PNG)</span>
        <input
          class="mono"
          value={ns.image}
          placeholder="assets/frame_9slice.png"
          oninput={(e) => onSet({ ...ns, image: (e.currentTarget as HTMLInputElement).value })}
        />
      </label>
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
        <strong>Global Theme & Document</strong>
      {:else if selection.kind === "surface" && selectedSurface}
        <span class="kind">{selectedSurface.kind.toUpperCase()}</span>
        <strong>{selectedSurface.title}</strong>
      {:else if selection.kind === "node" && selectedNode}
        <span class="kind">{selectedNode.kind.toUpperCase()}</span>
        <strong class="mono">{selectedNode.id}</strong>
      {/if}
    </div>
    {#if selection.kind === "node" && selectedNode && selectedSurface}
      <div class="ins-quick-acts">
        <button type="button" class="small ghost" title="Move Up" onclick={() => onMoveNode(selectedSurface.id, selectedNode.id, -1)}>Up</button>
        <button type="button" class="small ghost" title="Move Down" onclick={() => onMoveNode(selectedSurface.id, selectedNode.id, 1)}>Dn</button>
        <button type="button" class="small ghost" title="Duplicate" onclick={() => onDuplicateNode(selectedSurface.id, selectedNode.id)}>Dup</button>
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
      <button type="button" class="ins-tab" class:on={activeTab === "widget"} onclick={() => (activeTab = "widget")}>Widget</button>
    {/if}
    <button type="button" class="ins-tab" class:on={activeTab === "style"} onclick={() => (activeTab = "style")}>Style</button>
    <button type="button" class="ins-tab" class:on={activeTab === "fonts"} onclick={() => (activeTab = "fonts")}>Fonts</button>
    {#if selection.kind !== "theme"}
      <button type="button" class="ins-tab" class:on={activeTab === "bind"} onclick={() => (activeTab = "bind")}>Bind</button>
    {/if}
  </div>

  <div class="ins-body">
    <!-- ==================== LAYOUT TAB ==================== -->
    {#if activeTab === "layout" && selection.kind === "surface" && selectedSurface}
      <div class="ins-box">
        <span class="ins-sec-title">Surface Identity</span>
        <div class="ins-grid-2">
          <label class="ins-field">
            <span>Surface ID</span>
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
        <span class="ins-sec-title">9-Point Viewport Anchor</span>
        <div class="anchor-grid">
          {#each UI_ANCHORS as anc}
            <button
              type="button"
              class="anchor-cell mono"
              class:on={selectedSurface.anchor === anc}
              title={anc}
              onclick={() => editSelectedSurface((s) => { s.anchor = anc; delete s.x_pct; delete s.y_pct; })}
            >
              {anchorLabel(anc)}
            </button>
          {/each}
        </div>
        <div class="ins-grid-2">
          <label class="ins-field">
            <span>Offset X (px)</span>
            <input type="number" value={selectedSurface.x} oninput={(e) => editSelectedSurface((s) => (s.x = numInput((e.currentTarget as HTMLInputElement).value, 0)))} />
          </label>
          <label class="ins-field">
            <span>Offset Y (px)</span>
            <input type="number" value={selectedSurface.y} oninput={(e) => editSelectedSurface((s) => (s.y = numInput((e.currentTarget as HTMLInputElement).value, 0)))} />
          </label>
          <label class="ins-field">
            <span>Width (px)</span>
            <input type="number" min="80" value={selectedSurface.w} oninput={(e) => editSelectedSurface((s) => (s.w = Math.max(80, numInput((e.currentTarget as HTMLInputElement).value, 320))))} />
          </label>
          <label class="ins-field">
            <span>Height (px)</span>
            <input type="number" min="60" value={selectedSurface.h} oninput={(e) => editSelectedSurface((s) => (s.h = Math.max(60, numInput((e.currentTarget as HTMLInputElement).value, 360))))} />
          </label>
          <label class="ins-field">
            <span>X % (optional)</span>
            <input type="number" step="0.5" placeholder="auto" value={selectedSurface.x_pct ?? ""} oninput={(e) => editSelectedSurface((s) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete s.x_pct; else s.x_pct = v; })} />
          </label>
          <label class="ins-field">
            <span>Y % (optional)</span>
            <input type="number" step="0.5" placeholder="auto" value={selectedSurface.y_pct ?? ""} oninput={(e) => editSelectedSurface((s) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete s.y_pct; else s.y_pct = v; })} />
          </label>
        </div>
      </div>

      <div class="ins-box">
        <span class="ins-sec-title">Behavior & Chrome</span>
        <div class="ins-check-grid">
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedSurface.draggable} onchange={(e) => editSelectedSurface((s) => (s.draggable = (e.currentTarget as HTMLInputElement).checked))} /><span>Draggable</span></label>
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedSurface.resizable} onchange={(e) => editSelectedSurface((s) => (s.resizable = (e.currentTarget as HTMLInputElement).checked))} /><span>Resizable</span></label>
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedSurface.interactive} onchange={(e) => editSelectedSurface((s) => (s.interactive = (e.currentTarget as HTMLInputElement).checked))} /><span>Interactive</span></label>
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedSurface.closable} onchange={(e) => editSelectedSurface((s) => (s.closable = (e.currentTarget as HTMLInputElement).checked))} /><span>Closable</span></label>
          <label class="ins-inline-chk"><input type="checkbox" checked={selectedSurface.show_title_bar} onchange={(e) => editSelectedSurface((s) => (s.show_title_bar = (e.currentTarget as HTMLInputElement).checked))} /><span>Show Title Bar</span></label>
        </div>
      </div>

      <div class="ins-box">
        <span class="ins-sec-title">Enter Animation</span>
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
            <span>Width (px)</span>
            <input type="number" placeholder="auto" value={selectedNode.w ?? ""} oninput={(e) => editSelectedNode((n) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete n.w; else n.w = v; })} />
          </label>
          <label class="ins-field">
            <span>Height (px)</span>
            <input type="number" placeholder="auto" value={selectedNode.h ?? ""} oninput={(e) => editSelectedNode((n) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete n.h; else n.h = v; })} />
          </label>
          <label class="ins-field">
            <span>Flex Grow</span>
            <input type="number" min="0" step="0.5" placeholder="auto" value={selectedNode.flex ?? ""} oninput={(e) => editSelectedNode((n) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete n.flex; else n.flex = v; })} />
          </label>
          <label class="ins-field">
            <span>Spacing (px)</span>
            <input type="number" min="0" placeholder="theme" value={selectedNode.spacing ?? ""} oninput={(e) => editSelectedNode((n) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete n.spacing; else n.spacing = v; })} />
          </label>
          <label class="ins-field">
            <span>Stack X (px)</span>
            <input type="number" placeholder="auto" value={selectedNode.x ?? ""} oninput={(e) => editSelectedNode((n) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete n.x; else n.x = v; })} />
          </label>
          <label class="ins-field">
            <span>Stack Y (px)</span>
            <input type="number" placeholder="auto" value={selectedNode.y ?? ""} oninput={(e) => editSelectedNode((n) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete n.y; else n.y = v; })} />
          </label>
        </div>
        <label class="ins-inline-chk">
          <input type="checkbox" checked={selectedNode.draggable === true} onchange={(e) => editSelectedNode((n) => (n.draggable = (e.currentTarget as HTMLInputElement).checked))} />
          <span>Draggable inside stack</span>
        </label>
      </div>

    <!-- ==================== WIDGET TAB ==================== -->
    {:else if activeTab === "widget" && selection.kind === "node" && selectedNode}
      <div class="ins-box">
        <span class="ins-sec-title">{selectedNode.kind} Properties</span>

        {#if selectedNode.kind === "grid"}
          <label class="ins-field">
            <span>Columns</span>
            <input type="number" min="1" max="8" value={selectedNode.columns ?? 2} oninput={(e) => editSelectedNode((n) => (n.columns = Math.max(1, Math.min(8, numInput((e.currentTarget as HTMLInputElement).value, 2)))))} />
          </label>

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
            <span>Max Height (px)</span>
            <input type="number" min="40" value={selectedNode.max_height ?? 200} oninput={(e) => editSelectedNode((n) => (n.max_height = Math.max(40, numInput((e.currentTarget as HTMLInputElement).value, 200))))} />
          </label>

        {:else if selectedNode.kind === "spacer"}
          <label class="ins-field">
            <span>Size (px)</span>
            <input type="number" min="0" value={selectedNode.size ?? 12} oninput={(e) => editSelectedNode((n) => (n.size = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 12))))} />
          </label>

        {:else if selectedNode.kind === "divider"}
          <label class="ins-field">
            <span>Divider Label (optional)</span>
            <input value={selectedNode.label ?? ""} placeholder="Optional section text" oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} />
          </label>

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

        {:else if selectedNode.kind === "toggle"}
          <label class="ins-field">
            <span>Label</span>
            <input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          <label class="ins-inline-chk">
            <input type="checkbox" checked={Boolean(selectedNode.default_value ?? true)} onchange={(e) => editSelectedNode((n) => (n.default_value = (e.currentTarget as HTMLInputElement).checked))} />
            <span>Default Enabled</span>
          </label>

        {:else if selectedNode.kind === "slider"}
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
            <label class="ins-field"><span>Default</span><input type="number" step="0.05" value={typeof selectedNode.default_value === "number" ? selectedNode.default_value : (selectedNode.min ?? 0)} oninput={(e) => editSelectedNode((n) => (n.default_value = numInput((e.currentTarget as HTMLInputElement).value, 0)))} /></label>
          </div>

        {:else if selectedNode.kind === "segmented" || selectedNode.kind === "dropdown"}
          <label class="ins-field">
            <span>Label</span>
            <input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          <div class="ins-list-head">
            <span class="ins-lbl">Options</span>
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
          {@render colorAlphaRow("Default Color", typeof selectedNode.default_value === "string" ? selectedNode.default_value : "#E23B50FF", "#E23B50FF", (hex) => editSelectedNode((n) => (n.default_value = hex)))}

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
          <label class="ins-field"><span>Label</span><input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} /></label>
          <div class="ins-grid-2">
            <label class="ins-field"><span>Start Angle (deg)</span><input type="number" value={selectedNode.start_angle ?? 135} oninput={(e) => editSelectedNode((n) => (n.start_angle = numInput((e.currentTarget as HTMLInputElement).value, 135)))} /></label>
            <label class="ins-field"><span>End Angle (deg)</span><input type="number" value={selectedNode.end_angle ?? 405} oninput={(e) => editSelectedNode((n) => (n.end_angle = numInput((e.currentTarget as HTMLInputElement).value, 405)))} /></label>
            <label class="ins-field"><span>Radius (px)</span><input type="number" min="16" max="200" value={selectedNode.radius ?? 44} oninput={(e) => editSelectedNode((n) => (n.radius = numInput((e.currentTarget as HTMLInputElement).value, 44)))} /></label>
            <label class="ins-field"><span>Thickness (px)</span><input type="number" min="2" max="40" value={selectedNode.thickness ?? 9} oninput={(e) => editSelectedNode((n) => (n.thickness = numInput((e.currentTarget as HTMLInputElement).value, 9)))} /></label>
            <label class="ins-field"><span>Preview Value</span><input type="number" step="0.05" value={selectedNode.value ?? 0.75} oninput={(e) => editSelectedNode((n) => (n.value = numInput((e.currentTarget as HTMLInputElement).value, 0.75)))} /></label>
            <label class="ins-field"><span>Format</span><input class="mono" value={selectedNode.format ?? "%.0f%%"} oninput={(e) => editSelectedNode((n) => (n.format = (e.currentTarget as HTMLInputElement).value))} /></label>
          </div>
          <div class="ins-check-grid">
            <label class="ins-inline-chk"><input type="checkbox" checked={selectedNode.glow !== false} onchange={(e) => editSelectedNode((n) => (n.glow = (e.currentTarget as HTMLInputElement).checked))} /><span>Glow Effect</span></label>
            <label class="ins-inline-chk"><input type="checkbox" checked={selectedNode.show_value !== false} onchange={(e) => editSelectedNode((n) => (n.show_value = (e.currentTarget as HTMLInputElement).checked))} /><span>Show Value</span></label>
          </div>
          {@render colorAlphaRow("Track Color", selectedNode.track_color, "#252B3B99", (hex) => editSelectedNode((n) => (n.track_color = hex)))}
          {@render colorAlphaRow("Fill Start", selectedNode.fill_color, doc.theme.accent, (hex) => editSelectedNode((n) => (n.fill_color = hex)))}
          {@render colorAlphaRow("Fill Gradient End", selectedNode.fill_gradient_end, doc.theme.accent_secondary ?? doc.theme.accent, (hex) => editSelectedNode((n) => (n.fill_gradient_end = hex)))}

        {:else if selectedNode.kind === "bar"}
          <label class="ins-field"><span>Label</span><input value={selectedNode.label ?? ""} oninput={(e) => editSelectedNode((n) => (n.label = (e.currentTarget as HTMLInputElement).value))} /></label>
          <div class="ins-grid-3">
            <label class="ins-field"><span>Ticks</span><input type="number" min="0" max="20" value={selectedNode.ticks ?? 5} oninput={(e) => editSelectedNode((n) => (n.ticks = numInput((e.currentTarget as HTMLInputElement).value, 5)))} /></label>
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
              </div>
            {/each}
          </div>

        {:else if selectedNode.kind === "image"}
          <label class="ins-field">
            <span>Image Source (mod-relative PNG/JPG)</span>
            <input class="mono" value={selectedNode.src ?? ""} placeholder="assets/icon.png" oninput={(e) => editSelectedNode((n) => (n.src = (e.currentTarget as HTMLInputElement).value))} />
          </label>
          <label class="ins-field">
            <span>Fit</span>
            <select value={selectedNode.fit ?? "contain"} onchange={(e) => editSelectedNode((n) => (n.fit = (e.currentTarget as HTMLSelectElement).value as "contain" | "cover" | "stretch"))}>
              <option value="contain">contain</option>
              <option value="cover">cover</option>
              <option value="stretch">stretch</option>
            </select>
          </label>
          {@render colorAlphaRow("Tint", selectedNode.tint, "#FFFFFFFF", (hex) => editSelectedNode((n) => (n.tint = hex)), () => editSelectedNode((n) => delete n.tint))}
          {@render nineSliceEditor(selectedNode.nine_slice, (v) => setNineSlice("node", v))}

        {:else if selectedNode.kind === "shape"}
          <div class="ins-grid-2">
            <label class="ins-field">
              <span>Shape</span>
              <select value={selectedNode.shape_kind ?? "rect"} onchange={(e) => editSelectedNode((n) => (n.shape_kind = (e.currentTarget as HTMLSelectElement).value as UiShapeKind))}>
                {#each UI_SHAPE_KINDS as sk}<option value={sk}>{sk}</option>{/each}
              </select>
            </label>
            <label class="ins-field">
              <span>Stroke Width</span>
              <input type="number" min="0" max="20" value={selectedNode.stroke_width ?? 2} oninput={(e) => editSelectedNode((n) => (n.stroke_width = numInput((e.currentTarget as HTMLInputElement).value, 2)))} />
            </label>
          </div>
          <div class="ins-grid-2">
            <label class="ins-field"><span>Radius</span><input type="number" min="0" value={selectedNode.radius ?? 8} oninput={(e) => editSelectedNode((n) => (n.radius = numInput((e.currentTarget as HTMLInputElement).value, 8)))} /></label>
            {#if selectedNode.shape_kind === "polygon"}
              <label class="ins-field"><span>Sides</span><input type="number" min="3" max="12" value={selectedNode.sides ?? 6} oninput={(e) => editSelectedNode((n) => (n.sides = numInput((e.currentTarget as HTMLInputElement).value, 6)))} /></label>
            {/if}
          </div>
          {@render colorAlphaRow("Fill", selectedNode.fill, "#E23B5033", (hex) => editSelectedNode((n) => (n.fill = hex)))}
          {@render colorAlphaRow("Stroke", selectedNode.stroke, doc.theme.accent, (hex) => editSelectedNode((n) => (n.stroke = hex)))}

        {:else}
          <div class="ins-muted-note">No extra widget parameters for "{selectedNode.kind}". Use Layout, Style, or Bind tabs.</div>
        {/if}
      </div>

    <!-- ==================== STYLE TAB ==================== -->
    {:else if activeTab === "style"}
      {#if selection.kind === "theme"}
        <div class="ins-box">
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
        </div>

        <div class="ins-box">
          <span class="ins-sec-title">Theme Presets</span>
          <div class="preset-grid">
            {#each UI_THEME_PRESETS as preset (preset.id)}
              <button
                type="button"
                class="preset-card"
                class:on={doc.theme.preset === preset.id}
                onclick={() => onApplyPreset(preset.id)}
              >
                <div class="preset-dots">
                  {#each preset.swatches as sw}
                    <span class="preset-dot" style={`background:${sw};`}></span>
                  {/each}
                </div>
                <span class="preset-name">{preset.name}</span>
              </button>
            {/each}
          </div>
        </div>

        <div class="ins-box">
          <span class="ins-sec-title">Colors & Gradients</span>
          {@render colorAlphaRow("Background", doc.theme.bg, "#12131AE8", (h) => onUpdateDoc((d) => (d.theme.bg = h)))}
          {@render colorAlphaRow("Background Gradient End", doc.theme.bg_gradient_end, "#1C121BE8", (h) => onUpdateDoc((d) => (d.theme.bg_gradient_end = h)), () => onUpdateDoc((d) => delete d.theme.bg_gradient_end))}
          {@render colorAlphaRow("Card / Surface", doc.theme.surface, "#1B1E29E6", (h) => onUpdateDoc((d) => (d.theme.surface = h)))}
          {@render colorAlphaRow("Primary Accent", doc.theme.accent, "#E23B50FF", (h) => onUpdateDoc((d) => (d.theme.accent = h)))}
          {@render colorAlphaRow("Secondary Accent", doc.theme.accent_secondary, "#FF8A65FF", (h) => onUpdateDoc((d) => (d.theme.accent_secondary = h)), () => onUpdateDoc((d) => delete d.theme.accent_secondary))}
          {@render colorAlphaRow("Primary Text", doc.theme.text, "#F3F4F8FF", (h) => onUpdateDoc((d) => (d.theme.text = h)))}
          {@render colorAlphaRow("Muted Text", doc.theme.text_muted, "#9AA2B4FF", (h) => onUpdateDoc((d) => (d.theme.text_muted = h)))}
          {@render colorAlphaRow("Border Color", doc.theme.border, "#363D52CC", (h) => onUpdateDoc((d) => (d.theme.border = h)))}
        </div>

        <div class="ins-box">
          <span class="ins-sec-title">Borders, Corners, Shadows & Spacing</span>
          <div class="ins-grid-2">
            <label class="ins-field"><span>Border Width</span><input type="number" min="0" max="8" value={doc.theme.border_width} oninput={(e) => onUpdateDoc((d) => (d.theme.border_width = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 1))))} /></label>
            <label class="ins-field"><span>Corner Radius</span><input type="number" min="0" max="32" value={doc.theme.radius} oninput={(e) => onUpdateDoc((d) => (d.theme.radius = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 10))))} /></label>
            <label class="ins-field"><span>Shadow Alpha</span><input type="number" min="0" max="1" step="0.05" value={doc.theme.shadow_alpha} oninput={(e) => onUpdateDoc((d) => (d.theme.shadow_alpha = Math.max(0, Math.min(1, numInput((e.currentTarget as HTMLInputElement).value, 0.5)))))} /></label>
            <label class="ins-field"><span>Shadow Size</span><input type="number" min="0" max="64" value={doc.theme.shadow_size} oninput={(e) => onUpdateDoc((d) => (d.theme.shadow_size = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 20))))} /></label>
            <label class="ins-field"><span>Padding (px)</span><input type="number" min="0" max="48" value={doc.theme.padding} oninput={(e) => onUpdateDoc((d) => (d.theme.padding = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 14))))} /></label>
            <label class="ins-field"><span>Spacing (px)</span><input type="number" min="0" max="32" value={doc.theme.spacing} oninput={(e) => onUpdateDoc((d) => (d.theme.spacing = Math.max(0, numInput((e.currentTarget as HTMLInputElement).value, 10))))} /></label>
          </div>
        </div>

        {@render nineSliceEditor(doc.theme.nine_slice, (v) => setNineSlice("theme", v))}

      {:else}
        <div class="ins-box">
          <div class="ins-row-head">
            <span class="ins-sec-title">Style Overrides ({selection.kind})</span>
            <button type="button" class="link-mini" onclick={clearActiveStyle}>Clear all</button>
          </div>
          {@render colorAlphaRow("Background", activeStyle.bg, doc.theme.bg, (h) => editActiveStyle((st) => (st.bg = h)), () => editActiveStyle((st) => delete st.bg))}
          {@render colorAlphaRow("Gradient End", activeStyle.bg_gradient_end, doc.theme.bg_gradient_end ?? doc.theme.bg, (h) => editActiveStyle((st) => (st.bg_gradient_end = h)), () => editActiveStyle((st) => delete st.bg_gradient_end))}
          {@render colorAlphaRow("Text Color", activeStyle.color, doc.theme.text, (h) => editActiveStyle((st) => (st.color = h)), () => editActiveStyle((st) => delete st.color))}
          {@render colorAlphaRow("Accent", activeStyle.accent, doc.theme.accent, (h) => editActiveStyle((st) => (st.accent = h)), () => editActiveStyle((st) => delete st.accent))}
          {@render colorAlphaRow("Border", activeStyle.border, doc.theme.border, (h) => editActiveStyle((st) => (st.border = h)), () => editActiveStyle((st) => delete st.border))}

          <div class="ins-grid-2">
            <label class="ins-field"><span>Border W</span><input type="number" min="0" max="8" placeholder="inherit" value={activeStyle.border_width ?? ""} oninput={(e) => editActiveStyle((st) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete st.border_width; else st.border_width = v; })} /></label>
            <label class="ins-field"><span>Radius</span><input type="number" min="0" max="32" placeholder="inherit" value={activeStyle.radius ?? ""} oninput={(e) => editActiveStyle((st) => { const v = optNumInput((e.currentTarget as HTMLInputElement).value); if (v === undefined) delete st.radius; else st.radius = v; })} /></label>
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
        <span class="ins-sec-title">State Binding & Events</span>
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
          <input
            value={selectedNode.tooltip ?? ""}
            placeholder="Hover hint shown in overlay"
            oninput={(e) => editSelectedNode((n) => { const v = (e.currentTarget as HTMLInputElement).value; if (!v) delete n.tooltip; else n.tooltip = v; })}
          />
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
  .ins-root {
    display: flex;
    flex-direction: column;
    height: 100%;
    min-height: 0;
    background: var(--side);
    border-left: 1px solid var(--line);
    width: 304px;
    flex: none;
  }

  .ins-header {
    padding: 8px 10px;
    border-bottom: 1px solid var(--line);
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    flex-wrap: wrap;
  }

  .ins-header-title {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
    font-size: 12.5px;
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
  }

  .ins-tabs {
    display: flex;
    border-bottom: 1px solid var(--line);
    background: var(--bg);
    padding: 0 4px;
  }

  .ins-tab {
    flex: 1;
    border: none;
    border-radius: 0;
    border-bottom: 2px solid transparent;
    background: transparent;
    color: var(--muted);
    justify-content: center;
    padding: 6px 4px;
    min-height: 28px;
    font-size: 11.5px;
    font-weight: 600;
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
    overflow: auto;
    padding: 10px;
    display: grid;
    gap: 10px;
    align-content: start;
  }

  .ins-box {
    background: var(--bg);
    border: 1px solid var(--line);
    border-radius: var(--radius);
    padding: 9px 10px;
    display: grid;
    gap: 8px;
  }

  .ins-sec-title {
    font-size: 11px;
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
  }

  .ins-field {
    display: grid;
    gap: 3px;
    font-size: 11.5px;
    color: var(--muted);
  }

  .ins-field input,
  .ins-field select {
    min-height: 25px;
    padding: 2px 6px;
    font-size: 12px;
  }

  .ins-lbl {
    font-size: 11.5px;
    color: var(--muted);
  }

  .ins-grid-2 { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 7px; }
  .ins-grid-3 { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 6px; }
  .ins-grid-4 { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 5px; }

  .ins-check-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 6px;
  }

  .ins-inline-chk {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    font-size: 12px;
    color: var(--text);
    cursor: pointer;
  }

  .anchor-grid {
    display: grid;
    grid-template-columns: repeat(3, 1fr);
    gap: 4px;
    padding: 4px;
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: var(--radius-sm);
  }

  .anchor-cell {
    justify-content: center;
    padding: 4px;
    min-height: 26px;
    font-size: 10.5px;
    background: var(--bg);
    border: 1px solid var(--line);
    color: var(--muted);
  }

  .anchor-cell.on {
    background: var(--accent);
    border-color: var(--accent);
    color: var(--on-accent);
  }

  .ins-col-row {
    display: grid;
    gap: 3px;
  }

  .ins-color-controls {
    display: flex;
    align-items: center;
    gap: 5px;
  }

  .ins-color-pick {
    width: 26px;
    height: 24px;
    min-height: 24px;
    padding: 1px;
    flex: none;
    cursor: pointer;
  }

  .ins-hex-inp {
    width: 92px;
    flex: none;
    min-height: 24px;
    padding: 2px 5px;
    font-size: 11px;
  }

  .ins-alpha-rng {
    flex: 1;
    min-width: 48px;
  }

  .ins-alpha-pct {
    width: 32px;
    text-align: right;
    font-size: 10.5px;
    color: var(--muted);
    flex: none;
  }

  .link-mini {
    all: unset;
    cursor: pointer;
    font-size: 11px;
    color: var(--muted);
    text-decoration: underline;
  }

  .link-mini:hover {
    color: var(--text);
  }

  .preset-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 6px;
  }

  .preset-card {
    display: grid;
    gap: 4px;
    justify-items: start;
    padding: 6px 8px;
    min-height: 0;
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: var(--radius-sm);
  }

  .preset-card.on {
    border-color: var(--accent);
    background: var(--sel);
  }

  .preset-dots {
    display: flex;
    gap: 4px;
  }

  .preset-dot {
    width: 10px;
    height: 10px;
    border-radius: 50%;
    border: 1px solid rgba(255, 255, 255, 0.25);
  }

  .preset-name {
    font-size: 11.5px;
    font-weight: 600;
    color: var(--text);
  }

  .ins-opt-list,
  .ins-sector-list {
    display: grid;
    gap: 6px;
  }

  .ins-opt-row {
    display: flex;
    align-items: center;
    gap: 4px;
  }

  .ins-opt-row input {
    min-height: 24px;
    padding: 2px 6px;
    font-size: 12px;
  }

  .ins-sector-card {
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: var(--radius-sm);
    padding: 6px;
    display: grid;
    gap: 5px;
  }

  .ins-sector-top {
    display: flex;
    align-items: center;
    gap: 5px;
  }

  .ins-sector-card input:not([type="color"]) {
    min-height: 24px;
    padding: 2px 6px;
    font-size: 11.5px;
  }

  .ins-num-sm {
    width: 56px;
    flex: none;
  }

  .ins-muted-note {
    font-size: 11px;
    color: var(--muted);
    line-height: 1.4;
  }
</style>
