<script lang="ts">
  import {
    evaluateCondition,
    formatNumericValue,
    hexToCssRgba,
    parseHexColor,
    composeHexAlpha,
    UI_ANCHORS,
    type UiAnchor,
    type UiDocument,
    type UiNode,
    type UiRadialItem,
    type UiSelection,
    type UiSurface,
  } from "./ui_schema";

  export type ViewportAspect = "16:9" | "21:9" | "16:10";

  interface Props {
    doc: UiDocument;
    activeSurfaceId: string | null;
    hiddenSurfaceIds: Record<string, boolean>;
    selection: UiSelection;
    mode: "design" | "preview";
    aspect: ViewportAspect;
    showGrid: boolean;
    snapToGrid: boolean;
    showAnchorGuides: boolean;
    previewState: Record<string, unknown>;
    lastEventLog: string;
    onSelect: (sel: UiSelection) => void;
    onDragStart?: () => void;
    onMoveSurface: (surfaceId: string, x: number, y: number) => void;
    onResizeSurface: (surfaceId: string, w: number, h: number) => void;
    onMoveStackNode: (surfaceId: string, nodeId: string, x: number, y: number) => void;
    onResizeStackNode: (surfaceId: string, nodeId: string, w: number, h: number) => void;
    onPreviewStateChange: (key: string, value: unknown) => void;
    onPreviewAction: (surfaceId: string, nodeId: string, action: string, detail?: string) => void;
  }

  let {
    doc,
    activeSurfaceId,
    hiddenSurfaceIds,
    selection,
    mode,
    aspect,
    showGrid,
    snapToGrid,
    showAnchorGuides,
    previewState,
    lastEventLog,
    onSelect,
    onDragStart,
    onMoveSurface,
    onResizeSurface,
    onMoveStackNode,
    onResizeStackNode,
    onPreviewStateChange,
    onPreviewAction,
  }: Props = $props();

  let stageEl = $state<HTMLDivElement | null>(null);
  let stageWidth = $state(900);
  let stageHeight = $state(540);
  let userZoom = $state(1.0);
  let panX = $state(0);
  let panY = $state(0);
  let panning = $state(false);
  let panStartX = 0;
  let panStartY = 0;
  let panOrigX = 0;
  let panOrigY = 0;

  let activeTabs = $state<Record<string, string>>({});
  let collapsedSections = $state<Record<string, boolean>>({});
  let hoveredRadial = $state<Record<string, number>>({});
  let capturingHotkeyNodeId = $state<string | null>(null);

  type DragOp =
    | {
        kind: "move_surface";
        surfaceId: string;
        startClientX: number;
        startClientY: number;
        origX: number;
        origY: number;
      }
    | {
        kind: "resize_surface";
        surfaceId: string;
        handle: "se" | "e" | "s";
        startClientX: number;
        startClientY: number;
        origW: number;
        origH: number;
      }
    | {
        kind: "move_node";
        surfaceId: string;
        nodeId: string;
        startClientX: number;
        startClientY: number;
        origX: number;
        origY: number;
      }
    | {
        kind: "resize_node";
        surfaceId: string;
        nodeId: string;
        startClientX: number;
        startClientY: number;
        origW: number;
        origH: number;
      };

  let dragOp = $state<DragOp | null>(null);

  const viewportDims = $derived.by(() => {
    if (aspect === "21:9") return { w: 1512, h: 648 };
    if (aspect === "16:10") return { w: 1280, h: 800 };
    return { w: 1280, h: 720 };
  });

  const baseFitScale = $derived.by(() => {
    const padX = 48;
    const padY = 56;
    const availW = Math.max(240, stageWidth - padX);
    const availH = Math.max(180, stageHeight - padY);
    return Math.min(availW / viewportDims.w, availH / viewportDims.h, 1.0);
  });

  const effectiveScale = $derived(Math.max(0.25, Math.min(2.0, baseFitScale * userZoom)));

  $effect(() => {
    if (!stageEl) return;
    const ro = new ResizeObserver((entries) => {
      for (const entry of entries) {
        stageWidth = entry.contentRect.width;
        stageHeight = entry.contentRect.height;
      }
    });
    ro.observe(stageEl);
    return () => ro.disconnect();
  });

  $effect(() => {
    if (!capturingHotkeyNodeId) return;
    const targetNodeId = capturingHotkeyNodeId;
    const handler = (ev: KeyboardEvent) => {
      ev.preventDefault();
      ev.stopPropagation();
      const parts: string[] = [];
      if (ev.ctrlKey) parts.push("ctrl");
      if (ev.altKey) parts.push("alt");
      if (ev.shiftKey) parts.push("shift");
      const key = ev.key.toLowerCase();
      if (key !== "control" && key !== "alt" && key !== "shift" && key !== "meta") {
        parts.push(key === " " ? "space" : key);
      }
      if (parts.length > 0) {
        for (const s of doc.surfaces) {
          const found = findBindForNode(s.children, targetNodeId);
          if (found) {
            onPreviewStateChange(found, parts.join("+"));
            break;
          }
        }
      }
      capturingHotkeyNodeId = null;
    };
    window.addEventListener("keydown", handler, { capture: true });
    return () => window.removeEventListener("keydown", handler, { capture: true });
  });

  function findBindForNode(nodes: UiNode[] | undefined, nodeId: string): string | null {
    if (!nodes) return null;
    for (const n of nodes) {
      if (n.id === nodeId) return n.bind ?? n.id;
      if (n.children) {
        const hit = findBindForNode(n.children, nodeId);
        if (hit) return hit;
      }
    }
    return null;
  }

  function snapVal(v: number): number {
    return snapToGrid ? Math.round(v / 8) * 8 : Math.round(v);
  }

  function anchorCoords(anchor: UiAnchor, vw: number, vh: number): { ax: number; ay: number } {
    const ax = anchor.endsWith("_left") ? 0 : anchor.endsWith("_right") ? vw : vw / 2;
    const ay = anchor.startsWith("top_") ? 0 : anchor.startsWith("bottom_") ? vh : vh / 2;
    return { ax, ay };
  }

  function computeSurfaceRect(surface: UiSurface): { left: number; top: number; w: number; h: number } {
    const vw = viewportDims.w;
    const vh = viewportDims.h;
    const w = Math.max(80, surface.w);
    const h = Math.max(60, surface.h);
    let left: number;
    if (surface.x_pct !== undefined) {
      left = (surface.x_pct / 100) * vw;
    } else if (surface.anchor.endsWith("_left")) {
      left = surface.x;
    } else if (surface.anchor.endsWith("_right")) {
      left = vw - w + surface.x;
    } else {
      left = (vw - w) / 2 + surface.x;
    }
    let top: number;
    if (surface.y_pct !== undefined) {
      top = (surface.y_pct / 100) * vh;
    } else if (surface.anchor.startsWith("top_")) {
      top = surface.y;
    } else if (surface.anchor.startsWith("bottom_")) {
      top = vh - h + surface.y;
    } else {
      top = (vh - h) / 2 + surface.y;
    }
    return { left, top, w, h };
  }

  function resolveThemeFont(fontId?: string): string {
    if (!fontId) return "var(--font)";
    const def = doc.fonts.find((f) => f.id === fontId);
    if (!def) return fontId;
    return `"${def.id}", var(--font)`;
  }

  function surfaceBoxStyle(surface: UiSurface): string {
    const th = doc.theme;
    const st = surface.style;
    const rect = computeSurfaceRect(surface);
    const bg = hexToCssRgba(st?.bg ?? th.bg, "rgba(18, 19, 26, 0.92)");
    const bgEnd = st?.bg_gradient_end ?? (st?.bg ? undefined : th.bg_gradient_end);
    const background = bgEnd
      ? `linear-gradient(160deg, ${bg} 0%, ${hexToCssRgba(bgEnd, bg)} 100%)`
      : bg;
    const borderCol = hexToCssRgba(st?.border ?? th.border, "rgba(60, 68, 90, 0.7)");
    const borderW = st?.border_width ?? th.border_width;
    const radius = st?.radius ?? th.radius;
    const shadowAlpha = st?.shadow_alpha ?? th.shadow_alpha;
    const shadowSize = st?.shadow_size ?? th.shadow_size;
    const shadow = shadowAlpha > 0 && shadowSize > 0
      ? `0 ${Math.round(shadowSize * 0.35)}px ${shadowSize}px rgba(0, 0, 0, ${shadowAlpha})`
      : "none";
    const opacity = st?.opacity ?? 1;
    const color = hexToCssRgba(st?.color ?? th.text, "#F3F4F8");
    const fontSize = st?.font_size ?? th.font_size;
    const fontFamily = resolveThemeFont(st?.font ?? th.font);
    return [
      `left:${rect.left}px`,
      `top:${rect.top}px`,
      `width:${rect.w}px`,
      `height:${rect.h}px`,
      `background:${background}`,
      `border:${borderW}px solid ${borderCol}`,
      `border-radius:${radius}px`,
      `box-shadow:${shadow}`,
      `opacity:${opacity}`,
      `color:${color}`,
      `font-size:${fontSize}px`,
      `font-family:${fontFamily}`,
    ].join(";");
  }

  function nodeStyleStr(node: UiNode, inStack: boolean): string {
    const st = node.style;
    const parts: string[] = [];
    if (inStack) {
      parts.push("position:absolute");
      parts.push(`left:${node.x ?? 12}px`);
      parts.push(`top:${node.y ?? 12}px`);
    }
    if (node.w !== undefined) parts.push(`width:${node.w}px`);
    if (node.h !== undefined) parts.push(`height:${node.h}px`);
    if (node.flex !== undefined && !inStack) parts.push(`flex:${node.flex}`);
    if (st?.bg) {
      const bg = hexToCssRgba(st.bg);
      parts.push(
        st.bg_gradient_end
          ? `background:linear-gradient(155deg, ${bg}, ${hexToCssRgba(st.bg_gradient_end, bg)})`
          : `background:${bg}`,
      );
    }
    if (st?.color) parts.push(`color:${hexToCssRgba(st.color)}`);
    if (st?.border || st?.border_width !== undefined) {
      const bw = st.border_width ?? 1;
      parts.push(`border:${bw}px solid ${hexToCssRgba(st.border ?? doc.theme.border)}`);
    }
    if (st?.radius !== undefined) parts.push(`border-radius:${st.radius}px`);
    if (st?.padding !== undefined) parts.push(`padding:${st.padding}px`);
    if (st?.opacity !== undefined) parts.push(`opacity:${st.opacity}`);
    if (st?.font_size !== undefined) parts.push(`font-size:${st.font_size}px`);
    if (st?.font) parts.push(`font-family:${resolveThemeFont(st.font)}`);
    if (st?.shadow_alpha && st.shadow_alpha > 0) {
      const sz = st.shadow_size ?? 14;
      parts.push(`box-shadow:0 4px ${sz}px rgba(0,0,0,${st.shadow_alpha})`);
    }
    return parts.join(";");
  }

  function isSelectedSurface(surfaceId: string): boolean {
    return selection.kind === "surface" && selection.surfaceId === surfaceId;
  }

  function isSelectedNode(surfaceId: string, nodeId: string): boolean {
    return selection.kind === "node" && selection.surfaceId === surfaceId && selection.nodeId === nodeId;
  }

  function onStageWheel(e: WheelEvent) {
    if (!e.ctrlKey && !e.metaKey) return;
    e.preventDefault();
    const delta = e.deltaY < 0 ? 0.1 : -0.1;
    userZoom = Math.max(0.4, Math.min(2.2, Math.round((userZoom + delta) * 100) / 100));
  }

  function onStagePointerDown(e: PointerEvent) {
    if (e.button === 1 || (e.button === 0 && e.shiftKey)) {
      e.preventDefault();
      panning = true;
      panStartX = e.clientX;
      panStartY = e.clientY;
      panOrigX = panX;
      panOrigY = panY;
      (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
      return;
    }
    if (e.target === e.currentTarget || (e.target as HTMLElement)?.dataset?.backdrop === "1") {
      onSelect({ kind: "theme" });
    }
  }

  function onStagePointerMove(e: PointerEvent) {
    if (panning) {
      panX = Math.round(panOrigX + (e.clientX - panStartX));
      panY = Math.round(panOrigY + (e.clientY - panStartY));
      return;
    }
    if (!dragOp) return;
    const dx = (e.clientX - dragOp.startClientX) / effectiveScale;
    const dy = (e.clientY - dragOp.startClientY) / effectiveScale;
    if (dragOp.kind === "move_surface") {
      onMoveSurface(dragOp.surfaceId, snapVal(dragOp.origX + dx), snapVal(dragOp.origY + dy));
    } else if (dragOp.kind === "resize_surface") {
      const nextW = dragOp.handle === "s" ? dragOp.origW : Math.max(120, snapVal(dragOp.origW + dx));
      const nextH = dragOp.handle === "e" ? dragOp.origH : Math.max(80, snapVal(dragOp.origH + dy));
      onResizeSurface(dragOp.surfaceId, nextW, nextH);
    } else if (dragOp.kind === "move_node") {
      onMoveStackNode(
        dragOp.surfaceId,
        dragOp.nodeId,
        Math.max(0, snapVal(dragOp.origX + dx)),
        Math.max(0, snapVal(dragOp.origY + dy)),
      );
    } else if (dragOp.kind === "resize_node") {
      onResizeStackNode(
        dragOp.surfaceId,
        dragOp.nodeId,
        Math.max(24, snapVal(dragOp.origW + dx)),
        Math.max(20, snapVal(dragOp.origH + dy)),
      );
    }
  }

  function onStagePointerUp() {
    panning = false;
    dragOp = null;
  }

  function startSurfaceDrag(surface: UiSurface, e: PointerEvent) {
    if (e.button !== 0) return;
    if (mode === "preview" && !surface.draggable) return;
    e.stopPropagation();
    onSelect({ kind: "surface", surfaceId: surface.id });
    onDragStart?.();
    dragOp = {
      kind: "move_surface",
      surfaceId: surface.id,
      startClientX: e.clientX,
      startClientY: e.clientY,
      origX: surface.x,
      origY: surface.y,
    };
    stageEl?.setPointerCapture(e.pointerId);
  }

  function startSurfaceResize(surface: UiSurface, handle: "se" | "e" | "s", e: PointerEvent) {
    if (e.button !== 0 || mode !== "design") return;
    e.stopPropagation();
    onSelect({ kind: "surface", surfaceId: surface.id });
    onDragStart?.();
    dragOp = {
      kind: "resize_surface",
      surfaceId: surface.id,
      handle,
      startClientX: e.clientX,
      startClientY: e.clientY,
      origW: surface.w,
      origH: surface.h,
    };
    stageEl?.setPointerCapture(e.pointerId);
  }

  function startStackNodeDrag(surfaceId: string, node: UiNode, e: PointerEvent) {
    if (e.button !== 0 || mode !== "design") return;
    e.stopPropagation();
    onSelect({ kind: "node", surfaceId, nodeId: node.id });
    onDragStart?.();
    dragOp = {
      kind: "move_node",
      surfaceId,
      nodeId: node.id,
      startClientX: e.clientX,
      startClientY: e.clientY,
      origX: node.x ?? 12,
      origY: node.y ?? 12,
    };
    stageEl?.setPointerCapture(e.pointerId);
  }

  function startStackNodeResize(surfaceId: string, node: UiNode, e: PointerEvent) {
    if (e.button !== 0 || mode !== "design") return;
    e.stopPropagation();
    onSelect({ kind: "node", surfaceId, nodeId: node.id });
    onDragStart?.();
    dragOp = {
      kind: "resize_node",
      surfaceId,
      nodeId: node.id,
      startClientX: e.clientX,
      startClientY: e.clientY,
      origW: node.w ?? 120,
      origH: node.h ?? 64,
    };
    stageEl?.setPointerCapture(e.pointerId);
  }

  function selectNodeClick(surfaceId: string, nodeId: string, e: MouseEvent) {
    if (mode !== "design") return;
    e.stopPropagation();
    onSelect({ kind: "node", surfaceId, nodeId });
  }

  // ---------- Live State Accessors ----------

  function getBool(node: UiNode): boolean {
    if (node.bind && node.bind in previewState) return Boolean(previewState[node.bind]);
    return Boolean(node.default_value ?? true);
  }

  function getNum(node: UiNode, fallback = 0): number {
    if (node.bind && node.bind in previewState) {
      const n = Number(previewState[node.bind]);
      if (Number.isFinite(n)) return n;
    }
    if (typeof node.value === "number") return node.value;
    if (typeof node.default_value === "number") return node.default_value;
    return fallback;
  }

  function getStr(node: UiNode, fallback = ""): string {
    if (node.bind && node.bind in previewState) return String(previewState[node.bind] ?? "");
    if (typeof node.default_value === "string") return node.default_value;
    return fallback;
  }

  function getXy(node: UiNode): { x: number; y: number } {
    const xRaw = node.bind_x && node.bind_x in previewState ? Number(previewState[node.bind_x]) : (node.default_x ?? 0);
    const yRaw = node.bind_y && node.bind_y in previewState ? Number(previewState[node.bind_y]) : (node.default_y ?? 0);
    return {
      x: Number.isFinite(xRaw) ? xRaw : 0,
      y: Number.isFinite(yRaw) ? yRaw : 0,
    };
  }

  function handleXyPadPointer(node: UiNode, surfaceId: string, e: PointerEvent) {
    if (mode !== "preview") return;
    const el = e.currentTarget as HTMLElement;
    const rect = el.getBoundingClientRect();
    if (rect.width <= 0 || rect.height <= 0) return;
    const nx = Math.max(0, Math.min(1, (e.clientX - rect.left) / rect.width));
    const ny = Math.max(0, Math.min(1, 1 - (e.clientY - rect.top) / rect.height));
    const minX = node.min_x ?? -1;
    const maxX = node.max_x ?? 1;
    const minY = node.min_y ?? -1;
    const maxY = node.max_y ?? 1;
    const vx = Math.round((minX + nx * (maxX - minX)) * 100) / 100;
    const vy = Math.round((minY + ny * (maxY - minY)) * 100) / 100;
    if (node.bind_x) onPreviewStateChange(node.bind_x, vx);
    if (node.bind_y) onPreviewStateChange(node.bind_y, vy);
    onPreviewAction(surfaceId, node.id, "xy", `(${vx}, ${vy})`);
  }

  // ---------- SVG Geometry Helpers (Ring & Radial Menu) ----------

  function polarToCartesian(cx: number, cy: number, r: number, angleDeg: number): { x: number; y: number } {
    const rad = (angleDeg * Math.PI) / 180;
    return { x: cx + r * Math.cos(rad), y: cy + r * Math.sin(rad) };
  }

  function describeArc(cx: number, cy: number, r: number, startDeg: number, endDeg: number): string {
    const sweep = Math.max(0.01, Math.min(359.95, endDeg - startDeg));
    const start = polarToCartesian(cx, cy, r, startDeg);
    const end = polarToCartesian(cx, cy, r, startDeg + sweep);
    const largeArc = sweep > 180 ? 1 : 0;
    return `M ${start.x.toFixed(2)} ${start.y.toFixed(2)} A ${r.toFixed(2)} ${r.toFixed(2)} 0 ${largeArc} 1 ${end.x.toFixed(2)} ${end.y.toFixed(2)}`;
  }

  function describeAnnularSector(
    cx: number,
    cy: number,
    innerR: number,
    outerR: number,
    startDeg: number,
    endDeg: number,
  ): string {
    const sweep = Math.max(1, Math.min(359.5, endDeg - startDeg));
    const a1 = startDeg;
    const a2 = startDeg + sweep;
    const p1 = polarToCartesian(cx, cy, outerR, a1);
    const p2 = polarToCartesian(cx, cy, outerR, a2);
    const p3 = polarToCartesian(cx, cy, innerR, a2);
    const p4 = polarToCartesian(cx, cy, innerR, a1);
    const large = sweep > 180 ? 1 : 0;
    return [
      `M ${p1.x.toFixed(2)} ${p1.y.toFixed(2)}`,
      `A ${outerR.toFixed(2)} ${outerR.toFixed(2)} 0 ${large} 1 ${p2.x.toFixed(2)} ${p2.y.toFixed(2)}`,
      `L ${p3.x.toFixed(2)} ${p3.y.toFixed(2)}`,
      `A ${innerR.toFixed(2)} ${innerR.toFixed(2)} 0 ${large} 0 ${p4.x.toFixed(2)} ${p4.y.toFixed(2)}`,
      "Z",
    ].join(" ");
  }

  function polygonPoints(cx: number, cy: number, r: number, sides: number): string {
    const count = Math.max(3, Math.min(12, Math.round(sides)));
    const pts: string[] = [];
    for (let i = 0; i < count; i++) {
      const a = -90 + (360 / count) * i;
      const p = polarToCartesian(cx, cy, r, a);
      pts.push(`${p.x.toFixed(1)},${p.y.toFixed(1)}`);
    }
    return pts.join(" ");
  }

  function activeTabIdFor(node: UiNode): string {
    const tabs = (node.children ?? []).filter((c) => c.kind === "tab");
    if (tabs.length === 0) return "";
    if (mode === "preview" && node.bind && typeof previewState[node.bind] === "string") {
      const bound = String(previewState[node.bind]);
      if (tabs.some((t) => t.id === bound)) return bound;
    }
    const local = activeTabs[node.id];
    if (local && tabs.some((t) => t.id === local)) return local;
    return tabs[0].id;
  }

  function pickTab(node: UiNode, tabId: string, surfaceId: string) {
    activeTabs = { ...activeTabs, [node.id]: tabId };
    if (mode === "preview" && node.bind) {
      onPreviewStateChange(node.bind, tabId);
      onPreviewAction(surfaceId, node.id, "tab", tabId);
    }
  }

  function resetView() {
    userZoom = 1.0;
    panX = 0;
    panY = 0;
  }

  const activeSurface = $derived(
    doc.surfaces.find((s) => s.id === activeSurfaceId) ?? doc.surfaces[0] ?? null,
  );
</script>

{#snippet renderNode(node: UiNode, surface: UiSurface, inStack: boolean)}
  {@const condVisible = evaluateCondition(node.visible_when, previewState, true)}
  {@const condDisabled = node.disabled_when ? evaluateCondition(node.disabled_when, previewState, false) : false}
  {@const selected = isSelectedNode(surface.id, node.id)}
  {@const accentCol = hexToCssRgba(node.style?.accent ?? surface.style?.accent ?? doc.theme.accent, "#E23B50")}
  {@const accentCol2 = hexToCssRgba(doc.theme.accent_secondary ?? doc.theme.accent, "#FF8A65")}
  {@const textCol = hexToCssRgba(node.style?.color ?? surface.style?.color ?? doc.theme.text, "#F3F4F8")}
  {@const mutedCol = hexToCssRgba(doc.theme.text_muted, "#9AA2B4")}
  {@const surfCol = hexToCssRgba(doc.theme.surface, "rgba(27,30,40,0.9)")}
  {@const borderCol = hexToCssRgba(node.style?.border ?? doc.theme.border, "rgba(60,68,90,0.6)")}
  {@const radiusPx = node.style?.radius ?? Math.max(4, doc.theme.radius - 2)}

  {#if mode === "design" || condVisible}
    <!-- svelte-ignore a11y_click_events_have_key_events -->
    <!-- svelte-ignore a11y_no_static_element_interactions -->
    <div
      class="ui-node"
      class:design-mode={mode === "design"}
      class:node-selected={selected}
      class:node-stack-child={inStack}
      class:node-cond-hidden={mode === "design" && !condVisible}
      class:node-disabled={condDisabled}
      style={nodeStyleStr(node, inStack)}
      title={node.tooltip ?? (mode === "design" ? `${node.kind} #${node.id}` : undefined)}
      onclick={(e) => selectNodeClick(surface.id, node.id, e)}
      onpointerdown={(e) => {
        if (inStack && mode === "design") startStackNodeDrag(surface.id, node, e);
      }}
    >
      {#if mode === "design" && selected}
        <span class="sel-tag">{node.kind}: {node.id}</span>
      {/if}
      {#if mode === "design" && !condVisible}
        <span class="cond-tag">hidden by expr</span>
      {/if}

      {#if node.kind === "column"}
        <div class="w-col" style={`gap:${node.spacing ?? doc.theme.spacing}px; padding:${node.padding ?? 0}px;`}>
          {#each node.children ?? [] as child (child.id)}
            {@render renderNode(child, surface, false)}
          {/each}
          {#if mode === "design" && (!node.children || node.children.length === 0)}
            <div class="empty-slot">Column (empty)</div>
          {/if}
        </div>

      {:else if node.kind === "row"}
        <div class="w-row" style={`gap:${node.spacing ?? doc.theme.spacing}px; padding:${node.padding ?? 0}px;`}>
          {#each node.children ?? [] as child (child.id)}
            {@render renderNode(child, surface, false)}
          {/each}
          {#if mode === "design" && (!node.children || node.children.length === 0)}
            <div class="empty-slot">Row (empty)</div>
          {/if}
        </div>

      {:else if node.kind === "grid"}
        <div
          class="w-grid"
          style={`grid-template-columns:repeat(${Math.max(1, node.columns ?? 2)}, minmax(0, 1fr)); gap:${node.spacing ?? doc.theme.spacing}px; padding:${node.padding ?? 0}px;`}
        >
          {#each node.children ?? [] as child (child.id)}
            {@render renderNode(child, surface, false)}
          {/each}
          {#if mode === "design" && (!node.children || node.children.length === 0)}
            <div class="empty-slot">Grid ({node.columns ?? 2} cols)</div>
          {/if}
        </div>

      {:else if node.kind === "stack"}
        <div class="w-stack" style={`min-height:${node.h ?? 150}px; border-radius:${radiusPx}px;`}>
          {#each node.children ?? [] as child (child.id)}
            {@render renderNode(child, surface, true)}
          {/each}
          {#if mode === "design" && (!node.children || node.children.length === 0)}
            <div class="empty-slot">Free Stack (x / y layers)</div>
          {/if}
        </div>

      {:else if node.kind === "card"}
        <div
          class="w-card"
          style={`background:${node.style?.bg ? hexToCssRgba(node.style.bg) : surfCol}; border:${node.style?.border_width ?? 1}px solid ${borderCol}; border-radius:${radiusPx}px; padding:${node.style?.padding ?? Math.max(8, doc.theme.padding - 2)}px; gap:${node.spacing ?? Math.max(6, doc.theme.spacing - 2)}px;`}
        >
          {#if node.title}
            <div class="w-card-title" style={`color:${textCol}; border-bottom-color:${borderCol};`}>{node.title}</div>
          {/if}
          {#each node.children ?? [] as child (child.id)}
            {@render renderNode(child, surface, false)}
          {/each}
          {#if mode === "design" && (!node.children || node.children.length === 0)}
            <div class="empty-slot">Card (drop widgets here)</div>
          {/if}
        </div>

      {:else if node.kind === "tabs"}
        {@const tabs = (node.children ?? []).filter((c) => c.kind === "tab")}
        {@const activeId = activeTabIdFor(node)}
        <div class="w-tabs" style={`gap:${doc.theme.spacing}px;`}>
          <div class="w-tab-bar" style={`background:${surfCol}; border:1px solid ${borderCol}; border-radius:${Math.min(radiusPx, 8)}px;`}>
            {#each tabs as tab (tab.id)}
              <button
                type="button"
                class="w-tab-btn"
                class:on={tab.id === activeId}
                style={tab.id === activeId ? `background:${accentCol}; color:#FFFFFF;` : `color:${mutedCol};`}
                onclick={(e) => {
                  e.stopPropagation();
                  pickTab(node, tab.id, surface.id);
                  if (mode === "design") onSelect({ kind: "node", surfaceId: surface.id, nodeId: tab.id });
                }}
              >
                {tab.title ?? tab.id}
              </button>
            {/each}
          </div>
          {#each tabs as tab (tab.id)}
            {#if tab.id === activeId}
              <div class="w-tab-body" style={`gap:${doc.theme.spacing}px;`}>
                {#each tab.children ?? [] as child (child.id)}
                  {@render renderNode(child, surface, false)}
                {/each}
                {#if mode === "design" && (!tab.children || tab.children.length === 0)}
                  <div class="empty-slot">Tab "{tab.title ?? tab.id}" (empty)</div>
                {/if}
              </div>
            {/if}
          {/each}
        </div>

      {:else if node.kind === "tab"}
        <div class="w-col" style={`gap:${doc.theme.spacing}px;`}>
          {#each node.children ?? [] as child (child.id)}
            {@render renderNode(child, surface, false)}
          {/each}
        </div>

      {:else if node.kind === "section"}
        {@const isOpen = !(collapsedSections[node.id] ?? (node.default_open === false))}
        <div class="w-section" style={`border-color:${borderCol};`}>
          <button
            type="button"
            class="w-sec-head"
            style={`color:${textCol};`}
            onclick={(e) => {
              if (mode === "preview" && node.collapsible !== false) {
                e.stopPropagation();
                collapsedSections = { ...collapsedSections, [node.id]: isOpen };
              }
            }}
          >
            <span class="w-sec-caret" style={`color:${accentCol};`}>{isOpen ? "v" : ">"}</span>
            <span>{node.title ?? "Section"}</span>
          </button>
          {#if isOpen}
            <div class="w-col" style={`gap:${node.spacing ?? doc.theme.spacing}px; padding-top:6px;`}>
              {#each node.children ?? [] as child (child.id)}
                {@render renderNode(child, surface, false)}
              {/each}
            </div>
          {/if}
        </div>

      {:else if node.kind === "scroll"}
        <div
          class="w-scroll"
          style={`max-height:${node.max_height ?? 200}px; gap:${node.spacing ?? doc.theme.spacing}px; border:1px dashed ${borderCol}; border-radius:${radiusPx}px; padding:6px;`}
        >
          {#each node.children ?? [] as child (child.id)}
            {@render renderNode(child, surface, false)}
          {/each}
        </div>

      {:else if node.kind === "spacer"}
        <div class="w-spacer" style={`height:${node.size ?? 12}px;`}>
          {#if mode === "design"}<span class="w-spacer-lbl">{node.size ?? 12}px</span>{/if}
        </div>

      {:else if node.kind === "divider"}
        <div class="w-divider" style={`color:${mutedCol};`}>
          <span class="w-div-line" style={`background:${borderCol};`}></span>
          {#if node.label}<span class="w-div-lbl">{node.label}</span><span class="w-div-line" style={`background:${borderCol};`}></span>{/if}
        </div>

      {:else if node.kind === "heading"}
        {@const sz = node.level === 1 ? 1.35 : node.level === 3 ? 0.95 : 1.12}
        <div class="w-heading" style={`font-size:${sz}em; color:${textCol};`}>{node.text ?? "Heading"}</div>

      {:else if node.kind === "label"}
        <div class="w-label" style={`color:${mutedCol};`}>
          {#if node.bind && node.bind in previewState}
            <span>{node.text ? `${node.text}: ` : ""}{String(previewState[node.bind])}</span>
          {:else}
            <span>{node.text ?? "Label"}</span>
          {/if}
        </div>

      {:else if node.kind === "badge"}
        {@const badgeBg =
          node.variant === "ok"
            ? "rgba(16, 185, 129, 0.22)"
            : node.variant === "warn"
              ? "rgba(245, 158, 11, 0.24)"
              : node.variant === "danger"
                ? "rgba(239, 68, 68, 0.24)"
                : node.variant === "accent"
                  ? accentCol
                  : surfCol}
        {@const badgeFg =
          node.variant === "ok"
            ? "#6EE7B7"
            : node.variant === "warn"
              ? "#FCD34D"
              : node.variant === "danger"
                ? "#FCA5A5"
                : node.variant === "accent"
                  ? "#FFFFFF"
                  : textCol}
        <span class="w-badge" style={`background:${badgeBg}; color:${badgeFg}; border:1px solid ${borderCol};`}>
          {node.bind && node.bind in previewState ? String(previewState[node.bind]) : (node.text ?? "BADGE")}
        </span>

      {:else if node.kind === "button"}
        {@const variant = node.variant ?? "primary"}
        {@const btnBg =
          variant === "primary"
            ? `linear-gradient(135deg, ${accentCol}, ${accentCol2})`
            : variant === "danger"
              ? "linear-gradient(135deg, #DC2626, #991B1B)"
              : variant === "ghost"
                ? "transparent"
                : surfCol}
        {@const btnFg = variant === "primary" || variant === "danger" ? "#FFFFFF" : textCol}
        {@const btnBorder = variant === "ghost" ? borderCol : variant === "primary" ? "transparent" : borderCol}
        <button
          type="button"
          class="w-button"
          disabled={condDisabled}
          style={`background:${btnBg}; color:${btnFg}; border:1px solid ${btnBorder}; border-radius:${Math.min(radiusPx, 8)}px;`}
          onclick={(e) => {
            if (mode === "preview") {
              e.stopPropagation();
              onPreviewAction(surface.id, node.id, node.action ?? node.id);
            }
          }}
        >
          {node.label ?? "Button"}
        </button>

      {:else if node.kind === "toggle"}
        {@const isOn = getBool(node)}
        <div class="w-ctrl-row">
          <span class="w-ctrl-lbl" style={`color:${textCol};`}>{node.label ?? "Toggle"}</span>
          <button
            type="button"
            class="w-toggle"
            class:on={isOn}
            disabled={condDisabled}
            aria-label={node.label ?? "Toggle"}
            style={`background:${isOn ? accentCol : "rgba(255,255,255,0.14)"}; box-shadow:${isOn ? `0 0 12px ${accentCol}66` : "none"};`}
            onclick={(e) => {
              if (mode === "preview") {
                e.stopPropagation();
                const next = !isOn;
                if (node.bind) onPreviewStateChange(node.bind, next);
                onPreviewAction(surface.id, node.id, "change", `${node.bind ?? node.id}=${next}`);
              }
            }}
          >
            <span class="w-toggle-thumb"></span>
          </button>
        </div>

      {:else if node.kind === "slider"}
        {@const min = node.min ?? 0}
        {@const max = node.max ?? 1}
        {@const step = node.step ?? 0.05}
        {@const val = getNum(node, (min + max) / 2)}
        {@const pct = max > min ? Math.max(0, Math.min(100, ((val - min) / (max - min)) * 100)) : 0}
        <div class="w-slider-wrap">
          <div class="w-ctrl-row">
            <span class="w-ctrl-lbl" style={`color:${textCol};`}>{node.label ?? "Slider"}</span>
            <span class="w-val-mono" style={`color:${accentCol};`}>{formatNumericValue(val, node.format)}</span>
          </div>
          <div class="w-slider-track-shell">
            <div class="w-slider-track" style="background:rgba(255,255,255,0.12);">
              <div
                class="w-slider-fill"
                style={`width:${pct}%; background:linear-gradient(90deg, ${accentCol}, ${accentCol2});`}
              ></div>
              <div
                class="w-slider-knob"
                style={`left:${pct}%; border-color:${accentCol}; box-shadow:0 0 10px ${accentCol}88;`}
              ></div>
            </div>
            {#if mode === "preview"}
              <input
                type="range"
                class="w-slider-native"
                {min}
                {max}
                {step}
                value={val}
                disabled={condDisabled}
                oninput={(e) => {
                  const v = Number((e.currentTarget as HTMLInputElement).value);
                  if (node.bind) onPreviewStateChange(node.bind, v);
                  onPreviewAction(surface.id, node.id, "change", `${node.bind ?? node.id}=${v}`);
                }}
              />
            {/if}
          </div>
        </div>

      {:else if node.kind === "segmented"}
        {@const opts = node.options && node.options.length > 0 ? node.options : ["A", "B", "C"]}
        {@const cur = getStr(node, opts[0])}
        <div class="w-field-stack">
          {#if node.label}<span class="w-ctrl-lbl" style={`color:${mutedCol};`}>{node.label}</span>{/if}
          <div class="w-segmented" style={`background:${surfCol}; border:1px solid ${borderCol}; border-radius:${Math.min(radiusPx, 8)}px;`}>
            {#each opts as opt}
              <button
                type="button"
                class="w-seg-opt"
                class:on={cur === opt}
                disabled={condDisabled}
                style={cur === opt ? `background:${accentCol}; color:#FFFFFF;` : `color:${mutedCol};`}
                onclick={(e) => {
                  if (mode === "preview") {
                    e.stopPropagation();
                    if (node.bind) onPreviewStateChange(node.bind, opt);
                    onPreviewAction(surface.id, node.id, "change", `${node.bind ?? node.id}=${opt}`);
                  }
                }}
              >
                {opt}
              </button>
            {/each}
          </div>
        </div>

      {:else if node.kind === "dropdown"}
        {@const opts = node.options && node.options.length > 0 ? node.options : ["Default", "Option 2"]}
        {@const cur = getStr(node, opts[0])}
        <div class="w-field-stack">
          {#if node.label}<span class="w-ctrl-lbl" style={`color:${mutedCol};`}>{node.label}</span>{/if}
          <select
            class="w-dropdown"
            value={cur}
            disabled={mode !== "preview" || condDisabled}
            style={`background:${surfCol}; color:${textCol}; border:1px solid ${borderCol}; border-radius:${Math.min(radiusPx, 8)}px;`}
            onchange={(e) => {
              const v = (e.currentTarget as HTMLSelectElement).value;
              if (node.bind) onPreviewStateChange(node.bind, v);
              onPreviewAction(surface.id, node.id, "change", `${node.bind ?? node.id}=${v}`);
            }}
          >
            {#each opts as opt}
              <option value={opt}>{opt}</option>
            {/each}
          </select>
        </div>

      {:else if node.kind === "color"}
        {@const rawCol = getStr(node, "#E23B50FF")}
        {@const parsedCol = parseHexColor(rawCol, "#E23B50FF")}
        <div class="w-ctrl-row">
          <span class="w-ctrl-lbl" style={`color:${textCol};`}>{node.label ?? "Color"}</span>
          <div class="w-color-chip">
            <span class="w-color-hex" style={`color:${mutedCol};`}>{rawCol.toUpperCase()}</span>
            <label class="w-swatch-box" style={`border-color:${borderCol};`}>
              <span class="w-swatch-fill" style={`background:${hexToCssRgba(rawCol)};`}></span>
              {#if mode === "preview"}
                <input
                  type="color"
                  class="w-swatch-input"
                  value={parsedCol.hex6}
                  oninput={(e) => {
                    const nextHex = composeHexAlpha((e.currentTarget as HTMLInputElement).value, parsedCol.alpha);
                    if (node.bind) onPreviewStateChange(node.bind, nextHex);
                    onPreviewAction(surface.id, node.id, "change", `${node.bind ?? node.id}=${nextHex}`);
                  }}
                />
              {/if}
            </label>
          </div>
        </div>

      {:else if node.kind === "input"}
        {@const cur = getStr(node, "")}
        <div class="w-field-stack">
          {#if node.label}<span class="w-ctrl-lbl" style={`color:${mutedCol};`}>{node.label}</span>{/if}
          <input
            type="text"
            class="w-text-inp"
            value={cur}
            placeholder={node.placeholder ?? "Enter value..."}
            readonly={mode !== "preview"}
            disabled={condDisabled}
            style={`background:${surfCol}; color:${textCol}; border:1px solid ${borderCol}; border-radius:${Math.min(radiusPx, 8)}px;`}
            oninput={(e) => {
              if (mode === "preview") {
                const v = (e.currentTarget as HTMLInputElement).value;
                if (node.bind) onPreviewStateChange(node.bind, v);
              }
            }}
          />
        </div>

      {:else if node.kind === "hotkey"}
        {@const chord = getStr(node, "f8")}
        {@const capturing = capturingHotkeyNodeId === node.id}
        <div class="w-ctrl-row">
          <span class="w-ctrl-lbl" style={`color:${textCol};`}>{node.label ?? "Hotkey"}</span>
          <button
            type="button"
            class="w-keycap"
            style={`background:${capturing ? accentCol : surfCol}; color:${capturing ? "#FFFFFF" : textCol}; border:1px solid ${capturing ? accentCol : borderCol};`}
            onclick={(e) => {
              if (mode === "preview") {
                e.stopPropagation();
                capturingHotkeyNodeId = capturing ? null : node.id;
              }
            }}
          >
            {capturing ? "Press key..." : chord.toUpperCase()}
          </button>
        </div>

      {:else if node.kind === "xy_pad"}
        {@const xy = getXy(node)}
        {@const minX = node.min_x ?? -1}
        {@const maxX = node.max_x ?? 1}
        {@const minY = node.min_y ?? -1}
        {@const maxY = node.max_y ?? 1}
        {@const px = maxX > minX ? Math.max(0, Math.min(100, ((xy.x - minX) / (maxX - minX)) * 100)) : 50}
        {@const py = maxY > minY ? Math.max(0, Math.min(100, (1 - (xy.y - minY) / (maxY - minY)) * 100)) : 50}
        <div class="w-field-stack">
          <div class="w-ctrl-row">
            <span class="w-ctrl-lbl" style={`color:${textCol};`}>{node.label ?? "XY Pad"}</span>
            <span class="w-val-mono" style={`color:${accentCol};`}>{xy.x.toFixed(2)}, {xy.y.toFixed(2)}</span>
          </div>
          <div
            class="w-xy-pad"
            style={`height:${node.h ?? 128}px; background:${surfCol}; border:1px solid ${borderCol}; border-radius:${Math.min(radiusPx, 8)}px;`}
            onpointerdown={(e) => {
              if (mode === "preview") {
                e.stopPropagation();
                (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
                handleXyPadPointer(node, surface.id, e);
              }
            }}
            onpointermove={(e) => {
              if (mode === "preview" && e.buttons === 1) {
                handleXyPadPointer(node, surface.id, e);
              }
            }}
          >
            <div class="w-xy-axis-h" style={`background:${borderCol};`}></div>
            <div class="w-xy-axis-v" style={`background:${borderCol};`}></div>
            <div class="w-xy-cross-h" style={`top:${py}%; background:${accentCol}66;`}></div>
            <div class="w-xy-cross-v" style={`left:${px}%; background:${accentCol}66;`}></div>
            <div
              class="w-xy-dot"
              style={`left:${px}%; top:${py}%; background:${accentCol}; box-shadow:0 0 12px ${accentCol};`}
            ></div>
          </div>
        </div>

      {:else if node.kind === "ring"}
        {@const r = Math.max(18, node.radius ?? 44)}
        {@const thick = Math.max(2, node.thickness ?? 9)}
        {@const pad = Math.ceil(thick + (node.glow ? 8 : 3))}
        {@const box = (r + pad) * 2}
        {@const cx = box / 2}
        {@const cy = box / 2}
        {@const startA = node.start_angle ?? 135}
        {@const endA = node.end_angle ?? 405}
        {@const min = node.min ?? 0}
        {@const max = node.max ?? 1}
        {@const rawVal = getNum(node, node.value ?? 0.75)}
        {@const ratio = max > min ? Math.max(0, Math.min(1, (rawVal - min) / (max - min))) : 0}
        {@const sweepEnd = startA + Math.max(0.5, (endA - startA) * ratio)}
        {@const gradId = `rg_${surface.id}_${node.id}`}
        {@const glowId = `gl_${surface.id}_${node.id}`}
        {@const fill1 = hexToCssRgba(node.fill_color ?? doc.theme.accent, "#E23B50")}
        {@const fill2 = hexToCssRgba(node.fill_gradient_end ?? node.fill_color ?? doc.theme.accent_secondary ?? doc.theme.accent, fill1)}
        {@const trackCol = hexToCssRgba(node.track_color, "rgba(255,255,255,0.14)")}
        <div class="w-ring-wrap">
          <svg width={box} height={box} viewBox={`0 0 ${box} ${box}`} class="w-ring-svg">
            <defs>
              <linearGradient id={gradId} x1="0%" y1="0%" x2="100%" y2="100%">
                <stop offset="0%" stop-color={fill1} />
                <stop offset="100%" stop-color={fill2} />
              </linearGradient>
              {#if node.glow}
                <filter id={glowId} x="-35%" y="-35%" width="170%" height="170%">
                  <feGaussianBlur stdDeviation="3.2" result="blur" />
                  <feMerge>
                    <feMergeNode in="blur" />
                    <feMergeNode in="SourceGraphic" />
                  </feMerge>
                </filter>
              {/if}
            </defs>
            <path
              d={describeArc(cx, cy, r, startA, endA)}
              fill="none"
              stroke={trackCol}
              stroke-width={thick}
              stroke-linecap="round"
            />
            {#if ratio > 0.002}
              <path
                d={describeArc(cx, cy, r, startA, sweepEnd)}
                fill="none"
                stroke={`url(#${gradId})`}
                stroke-width={thick}
                stroke-linecap="round"
                filter={node.glow ? `url(#${glowId})` : undefined}
              />
            {/if}
            {#if node.show_value !== false}
              <text
                x={cx}
                y={node.label ? cy - 2 : cy + 4}
                text-anchor="middle"
                fill={textCol}
                font-size={Math.max(11, Math.round(r * 0.34))}
                font-weight="700"
                font-family="var(--mono)"
              >
                {formatNumericValue(rawVal, node.format ?? "%.0f%%")}
              </text>
            {/if}
            {#if node.label}
              <text
                x={cx}
                y={cy + Math.max(12, Math.round(r * 0.32))}
                text-anchor="middle"
                fill={mutedCol}
                font-size={Math.max(9, Math.round(r * 0.22))}
              >
                {node.label}
              </text>
            {/if}
          </svg>
        </div>

      {:else if node.kind === "bar"}
        {@const min = node.min ?? 0}
        {@const max = node.max ?? 1}
        {@const rawVal = getNum(node, node.value ?? 0.65)}
        {@const pct = max > min ? Math.max(0, Math.min(100, ((rawVal - min) / (max - min)) * 100)) : 0}
        {@const f1 = hexToCssRgba(node.fill_color ?? doc.theme.accent, "#E23B50")}
        {@const f2 = hexToCssRgba(node.fill_gradient_end ?? doc.theme.accent_secondary ?? f1, f1)}
        {@const tickCount = Math.max(0, Math.min(20, Math.round(node.ticks ?? 0)))}
        <div class="w-field-stack">
          {#if node.label || node.show_value !== false}
            <div class="w-ctrl-row">
              <span class="w-ctrl-lbl" style={`color:${textCol};`}>{node.label ?? ""}</span>
              {#if node.show_value !== false}
                <span class="w-val-mono" style={`color:${mutedCol};`}>{formatNumericValue(rawVal, node.format ?? "%.0f%%")}</span>
              {/if}
            </div>
          {/if}
          <div class="w-bar-track" style={`border:1px solid ${borderCol};`}>
            <div class="w-bar-fill" style={`width:${pct}%; background:linear-gradient(90deg, ${f1}, ${f2});`}></div>
            {#if tickCount > 1}
              <div class="w-bar-ticks">
                {#each Array.from({ length: tickCount - 1 }) as _, ti}
                  <span class="w-bar-tick" style={`left:${((ti + 1) / tickCount) * 100}%;`}></span>
                {/each}
              </div>
            {/if}
          </div>
        </div>

      {:else if node.kind === "radial_menu"}
        {@const items = (node.items && node.items.length > 0 ? node.items : []) as UiRadialItem[]}
        {@const innerR = Math.max(24, node.inner_radius ?? 56)}
        {@const outerR = Math.max(innerR + 24, node.outer_radius ?? 138)}
        {@const gap = Math.max(0, Math.min(20, node.gap_deg ?? 4))}
        {@const box = (outerR + 18) * 2}
        {@const cx = box / 2}
        {@const cy = box / 2}
        {@const hovIdx = hoveredRadial[node.id] ?? -1}
        {@const hovItem = hovIdx >= 0 && hovIdx < items.length ? items[hovIdx] : null}
        {@const count = Math.max(1, items.length)}
        {@const sliceDeg = 360 / count}
        <div class="w-radial-wrap">
          <svg width={box} height={box} viewBox={`0 0 ${box} ${box}`} class="w-radial-svg">
            <circle
              {cx}
              {cy}
              r={innerR - 6}
              fill={hexToCssRgba(doc.theme.bg, "rgba(14,16,24,0.92)")}
              stroke={hovItem ? hexToCssRgba(hovItem.color ?? doc.theme.accent) : borderCol}
              stroke-width="2"
            />
            {#each items as item, idx (item.id)}
              {@const startDeg = -90 + idx * sliceDeg + gap / 2}
              {@const endDeg = -90 + (idx + 1) * sliceDeg - gap / 2}
              {@const midDeg = (startDeg + endDeg) / 2}
              {@const isHov = hovIdx === idx}
              {@const rOut = isHov ? outerR + 7 : outerR}
              {@const secCol = hexToCssRgba(item.color ?? doc.theme.accent, accentCol)}
              {@const lblPos = polarToCartesian(cx, cy, (innerR + rOut) / 2, midDeg)}
              <!-- svelte-ignore a11y_click_events_have_key_events -->
              <!-- svelte-ignore a11y_no_static_element_interactions -->
              <g
                class="w-radial-sector"
                onmouseenter={() => (hoveredRadial = { ...hoveredRadial, [node.id]: idx })}
                onmouseleave={() => (hoveredRadial = { ...hoveredRadial, [node.id]: -1 })}
                onclick={(e) => {
                  if (mode === "preview") {
                    e.stopPropagation();
                    onPreviewAction(surface.id, node.id, item.action, item.label);
                  }
                }}
              >
                <path
                  d={describeAnnularSector(cx, cy, innerR, rOut, startDeg, endDeg)}
                  fill={isHov ? secCol : hexToCssRgba(doc.theme.surface, "rgba(25,29,39,0.9)")}
                  fill-opacity={isHov ? 0.92 : 0.88}
                  stroke={secCol}
                  stroke-width={isHov ? 2.2 : 1.2}
                />
                <text
                  x={lblPos.x}
                  y={lblPos.y + (item.sublabel ? -2 : 4)}
                  text-anchor="middle"
                  fill={isHov ? "#FFFFFF" : textCol}
                  font-size="11.5"
                  font-weight="600"
                  pointer-events="none"
                >
                  {item.label}
                </text>
                {#if item.sublabel}
                  <text
                    x={lblPos.x}
                    y={lblPos.y + 11}
                    text-anchor="middle"
                    fill={isHov ? "rgba(255,255,255,0.88)" : mutedCol}
                    font-size="9.5"
                    pointer-events="none"
                  >
                    {item.sublabel}
                  </text>
                {/if}
              </g>
            {/each}
            <text
              x={cx}
              y={cy + (hovItem?.sublabel ? -3 : 4)}
              text-anchor="middle"
              fill={textCol}
              font-size="12"
              font-weight="700"
              pointer-events="none"
            >
              {hovItem ? hovItem.label : (node.center_label ?? "Actions")}
            </text>
            {#if hovItem?.sublabel}
              <text
                x={cx}
                y={cy + 12}
                text-anchor="middle"
                fill={mutedCol}
                font-size="9.5"
                pointer-events="none"
              >
                {hovItem.sublabel}
              </text>
            {/if}
          </svg>
        </div>

      {:else if node.kind === "image"}
        <div
          class="w-image-box"
          style={`height:${node.h ?? 88}px; border:1px dashed ${borderCol}; border-radius:${radiusPx}px; background:${surfCol};`}
        >
          {#if node.nine_slice}
            <div class="w-ns-guide-t" style={`top:${Math.min(40, node.nine_slice.t)}%;`}></div>
            <div class="w-ns-guide-b" style={`bottom:${Math.min(40, node.nine_slice.b)}%;`}></div>
            <div class="w-ns-guide-l" style={`left:${Math.min(40, node.nine_slice.l)}%;`}></div>
            <div class="w-ns-guide-r" style={`right:${Math.min(40, node.nine_slice.r)}%;`}></div>
          {/if}
          <span class="w-img-tag">{node.nine_slice ? "9-SLICE" : "IMG"}</span>
          <span class="w-img-path mono">{node.src || "assets/image.png"}</span>
        </div>

      {:else if node.kind === "shape"}
        {@const sw = node.w ?? 84}
        {@const sh = node.h ?? 84}
        {@const sk = node.shape_kind ?? "rect"}
        {@const sFill = hexToCssRgba(node.fill, "rgba(226,59,80,0.2)")}
        {@const sStroke = hexToCssRgba(node.stroke, accentCol)}
        {@const sStrokeW = node.stroke_width ?? 2}
        {@const shGlow = `shgl_${surface.id}_${node.id}`}
        <svg width={sw} height={sh} viewBox={`0 0 ${sw} ${sh}`} class="w-shape-svg">
          <defs>
            <filter id={shGlow} x="-35%" y="-35%" width="170%" height="170%">
              <feGaussianBlur stdDeviation="3.2" result="b" />
              <feMerge>
                <feMergeNode in="b" />
                <feMergeNode in="SourceGraphic" />
              </feMerge>
            </filter>
          </defs>
          {#if sk === "rect"}
            <rect
              x={sStrokeW}
              y={sStrokeW}
              width={Math.max(4, sw - sStrokeW * 2)}
              height={Math.max(4, sh - sStrokeW * 2)}
              rx={node.radius ?? 8}
              fill={sFill}
              stroke={sStroke}
              stroke-width={sStrokeW}
            />
          {:else if sk === "circle"}
            <circle
              cx={sw / 2}
              cy={sh / 2}
              r={Math.max(4, Math.min(sw, sh) / 2 - sStrokeW)}
              fill={sFill}
              stroke={sStroke}
              stroke-width={sStrokeW}
            />
          {:else if sk === "glow_ring"}
            <circle
              cx={sw / 2}
              cy={sh / 2}
              r={Math.max(6, Math.min(sw, sh) / 2 - sStrokeW - 4)}
              fill={sFill}
              stroke={sStroke}
              stroke-width={sStrokeW + 1}
              filter={`url(#${shGlow})`}
            />
          {:else if sk === "arc"}
            <path
              d={describeArc(sw / 2, sh / 2, Math.max(6, Math.min(sw, sh) / 2 - sStrokeW - 2), node.start_angle ?? 200, node.end_angle ?? 340)}
              fill="none"
              stroke={sStroke}
              stroke-width={sStrokeW + 1}
              stroke-linecap="round"
            />
          {:else if sk === "line"}
            <line
              x1={4}
              y1={sh / 2}
              x2={sw - 4}
              y2={sh / 2}
              stroke={sStroke}
              stroke-width={sStrokeW}
              stroke-linecap="round"
            />
          {:else if sk === "polygon"}
            <polygon
              points={polygonPoints(sw / 2, sh / 2, Math.max(6, Math.min(sw, sh) / 2 - sStrokeW), node.sides ?? 6)}
              fill={sFill}
              stroke={sStroke}
              stroke-width={sStrokeW}
            />
          {/if}
        </svg>
      {/if}

      {#if inStack && mode === "design" && selected}
        <div
          class="resize-corner"
          title="Drag to resize node"
          onpointerdown={(e) => startStackNodeResize(surface.id, node, e)}
        ></div>
      {/if}
    </div>
  {/if}
{/snippet}

<!-- svelte-ignore a11y_no_static_element_interactions -->
<div
  class="stage-root"
  bind:this={stageEl}
  onwheel={onStageWheel}
  onpointerdown={onStagePointerDown}
  onpointermove={onStagePointerMove}
  onpointerup={onStagePointerUp}
  onpointercancel={onStagePointerUp}
>
  <div class="stage-hud-top">
    <span class="stage-chip mono">{viewportDims.w} x {viewportDims.h} ({aspect})</span>
    <span class="stage-chip">{mode === "design" ? "Design Mode" : "Live Preview"}</span>
    {#if snapToGrid && mode === "design"}
      <span class="stage-chip">Snap 8px</span>
    {/if}
    <div class="stage-zoom-controls">
      <button type="button" class="z-btn" title="Zoom out" onclick={() => (userZoom = Math.max(0.4, Math.round((userZoom - 0.1) * 100) / 100))}>-</button>
      <button type="button" class="z-btn mono" title="Reset zoom & pan" onclick={resetView}>{Math.round(effectiveScale * 100)}%</button>
      <button type="button" class="z-btn" title="Zoom in" onclick={() => (userZoom = Math.min(2.2, Math.round((userZoom + 0.1) * 100) / 100))}>+</button>
    </div>
  </div>

  <div
    class="viewport-frame"
    data-backdrop="1"
    style={`width:${viewportDims.w}px; height:${viewportDims.h}px; transform:translate(${panX}px, ${panY}px) scale(${effectiveScale});`}
  >
    <div class="game-backdrop" data-backdrop="1">
      <div class="game-horizon" data-backdrop="1"></div>
      <div class="game-vignette" data-backdrop="1"></div>
      {#if showGrid}
        <div class="stage-grid" data-backdrop="1"></div>
      {/if}
      <div class="game-watermark mono" data-backdrop="1">CRIMSON DESERT VIEWPORT PREVIEW (BSX.CustomUI/1)</div>
    </div>

    {#if showAnchorGuides && mode === "design"}
      <svg class="anchor-svg" width={viewportDims.w} height={viewportDims.h} viewBox={`0 0 ${viewportDims.w} ${viewportDims.h}`}>
        {#each UI_ANCHORS as anc}
          {@const pt = anchorCoords(anc, viewportDims.w, viewportDims.h)}
          {@const isAct = activeSurface?.anchor === anc}
          <circle
            cx={pt.ax === 0 ? 10 : pt.ax === viewportDims.w ? viewportDims.w - 10 : pt.ax}
            cy={pt.ay === 0 ? 10 : pt.ay === viewportDims.h ? viewportDims.h - 10 : pt.ay}
            r={isAct ? 6 : 3.5}
            fill={isAct ? "#F04B60" : "rgba(255,255,255,0.28)"}
            stroke={isAct ? "#FFFFFF" : "none"}
            stroke-width="1.5"
          />
        {/each}
        {#if activeSurface && !hiddenSurfaceIds[activeSurface.id]}
          {@const ancPt = anchorCoords(activeSurface.anchor, viewportDims.w, viewportDims.h)}
          {@const sr = computeSurfaceRect(activeSurface)}
          <line
            x1={ancPt.ax}
            y1={ancPt.ay}
            x2={sr.left + sr.w / 2}
            y2={sr.top + sr.h / 2}
            stroke="#F04B60"
            stroke-opacity="0.55"
            stroke-width="1.5"
            stroke-dasharray="5 5"
          />
        {/if}
      </svg>
    {/if}

    {#each doc.surfaces as surface (surface.id)}
      {@const surfVisible = !hiddenSurfaceIds[surface.id] && (mode === "design" || evaluateCondition(surface.visible_when, previewState, true))}
      {#if surfVisible}
        {@const surfSelected = isSelectedSurface(surface.id)}
        {@const isActiveSurf = surface.id === activeSurfaceId}
        {@const surfAccent = hexToCssRgba(surface.style?.accent ?? doc.theme.accent, "#E23B50")}
        {@const surfBorder = hexToCssRgba(surface.style?.border ?? doc.theme.border, "rgba(60,68,90,0.7)")}
        {@const surfPad = surface.style?.padding ?? doc.theme.padding}
        {@const surfGap = surface.style?.spacing ?? doc.theme.spacing}
        <!-- svelte-ignore a11y_click_events_have_key_events -->
        <!-- svelte-ignore a11y_no_static_element_interactions -->
        <div
          class="ui-surface"
          class:surf-selected={mode === "design" && surfSelected}
          class:surf-active={mode === "design" && isActiveSurf && !surfSelected}
          class:surf-design={mode === "design"}
          style={surfaceBoxStyle(surface)}
          onclick={(e) => {
            if (mode === "design") {
              e.stopPropagation();
              onSelect({ kind: "surface", surfaceId: surface.id });
            }
          }}
        >
          {#if mode === "design" && (surfSelected || isActiveSurf)}
            <div
              class="surf-badge-bar"
              onpointerdown={(e) => startSurfaceDrag(surface, e)}
            >
              <span class="mono">{surface.kind}</span>
              <span>{surface.id}</span>
              <span class="mono">{surface.anchor} ({surface.x}, {surface.y})</span>
            </div>
          {/if}

          {#if surface.style?.nine_slice || doc.theme.nine_slice}
            <div class="surf-nineslice-ring" title="9-slice frame active"></div>
          {/if}

          {#if surface.show_title_bar}
            <div
              class="surf-titlebar"
              style={`border-bottom:1px solid ${surfBorder}; padding:10px ${surfPad}px;`}
              onpointerdown={(e) => startSurfaceDrag(surface, e)}
            >
              <span class="surf-accent-dot" style={`background:${surfAccent};`}></span>
              <span class="surf-title-txt">{surface.title}</span>
              {#if surface.hotkey}
                <span class="surf-hotkey mono">{surface.hotkey.toUpperCase()}</span>
              {/if}
              {#if surface.closable}
                <button
                  type="button"
                  class="surf-close-btn"
                  onclick={(e) => {
                    if (mode === "preview") {
                      e.stopPropagation();
                      onPreviewAction(surface.id, surface.id, "close_surface", surface.title);
                    }
                  }}
                >x</button>
              {/if}
            </div>
          {:else if mode === "design"}
            <div class="surf-drag-strip" title="Drag surface" onpointerdown={(e) => startSurfaceDrag(surface, e)}></div>
          {/if}

          <div
            class="surf-body"
            style={`padding:${surfPad}px; gap:${surfGap}px;`}
            onpointerdown={(e) => {
              if (!surface.show_title_bar && mode === "design" && e.target === e.currentTarget) {
                startSurfaceDrag(surface, e);
              }
            }}
          >
            {#each surface.children as node (node.id)}
              {@render renderNode(node, surface, false)}
            {/each}
            {#if mode === "design" && surface.children.length === 0}
              <div class="empty-slot">Empty surface: pick a widget from the left palette</div>
            {/if}
          </div>

          {#if mode === "design" && (surfSelected || isActiveSurf)}
            <div class="resize-handle-e" onpointerdown={(e) => startSurfaceResize(surface, "e", e)}></div>
            <div class="resize-handle-s" onpointerdown={(e) => startSurfaceResize(surface, "s", e)}></div>
            <div class="resize-handle-se" onpointerdown={(e) => startSurfaceResize(surface, "se", e)}></div>
          {/if}
        </div>
      {/if}
    {/each}
  </div>

  {#if mode === "preview" && lastEventLog}
    <div class="stage-event-toast mono">{lastEventLog}</div>
  {/if}
  <div class="stage-hint">
    {mode === "design"
      ? "Click to select. Drag title bar or badge to move. Shift+drag or middle-click to pan. Ctrl+scroll to zoom."
      : "Interactive Live Preview: click buttons, drag sliders & XY pads, hover radial sectors."}
  </div>
</div>

<style>
  .stage-root {
    position: relative;
    flex: 1;
    min-width: 0;
    min-height: 0;
    overflow: hidden;
    display: flex;
    align-items: center;
    justify-content: center;
    background: radial-gradient(circle at 50% 40%, #171C27 0%, #0B0E14 100%);
    user-select: none;
  }

  .stage-hud-top {
    position: absolute;
    top: 8px;
    left: 10px;
    right: 10px;
    z-index: 20;
    display: flex;
    align-items: center;
    gap: 6px;
    pointer-events: none;
  }

  .stage-chip {
    background: rgba(13, 16, 23, 0.82);
    border: 1px solid rgba(255, 255, 255, 0.14);
    color: #CBD5E1;
    border-radius: 3px;
    padding: 2px 7px;
    font-size: 11px;
    pointer-events: auto;
  }

  .stage-zoom-controls {
    margin-left: auto;
    display: inline-flex;
    border: 1px solid rgba(255, 255, 255, 0.14);
    border-radius: 3px;
    overflow: hidden;
    background: rgba(13, 16, 23, 0.85);
    pointer-events: auto;
  }

  .z-btn {
    border: none;
    border-radius: 0;
    background: transparent;
    color: #E2E8F0;
    min-height: 22px;
    padding: 1px 7px;
    font-size: 11px;
  }

  .z-btn:hover {
    background: rgba(255, 255, 255, 0.1);
  }

  .viewport-frame {
    position: relative;
    flex: none;
    transform-origin: center center;
    border: 1px solid rgba(255, 255, 255, 0.2);
    box-shadow: 0 24px 64px rgba(0, 0, 0, 0.72);
    overflow: hidden;
    border-radius: 4px;
  }

  .game-backdrop {
    position: absolute;
    inset: 0;
    background:
      radial-gradient(ellipse at 28% 24%, rgba(164, 52, 66, 0.22), transparent 52%),
      radial-gradient(ellipse at 76% 72%, rgba(44, 88, 134, 0.22), transparent 56%),
      linear-gradient(180deg, #131926 0%, #0D1119 56%, #18141A 100%);
  }

  .game-horizon {
    position: absolute;
    left: 0;
    right: 0;
    bottom: 0;
    height: 36%;
    background: linear-gradient(180deg, transparent, rgba(5, 7, 11, 0.85));
    pointer-events: none;
  }

  .game-vignette {
    position: absolute;
    inset: 0;
    box-shadow: inset 0 0 120px rgba(0, 0, 0, 0.65);
    pointer-events: none;
  }

  .stage-grid {
    position: absolute;
    inset: 0;
    background-image:
      linear-gradient(to right, rgba(255, 255, 255, 0.05) 1px, transparent 1px),
      linear-gradient(to bottom, rgba(255, 255, 255, 0.05) 1px, transparent 1px);
    background-size: 32px 32px;
    pointer-events: none;
  }

  .game-watermark {
    position: absolute;
    left: 14px;
    bottom: 10px;
    font-size: 10.5px;
    letter-spacing: 0.08em;
    color: rgba(255, 255, 255, 0.2);
    pointer-events: none;
  }

  .anchor-svg {
    position: absolute;
    inset: 0;
    pointer-events: none;
    z-index: 4;
  }

  .ui-surface {
    position: absolute;
    display: flex;
    flex-direction: column;
    z-index: 6;
    box-sizing: border-box;
    transition: box-shadow 0.12s ease;
  }

  .ui-surface.surf-selected {
    outline: 2px solid #F04B60;
    outline-offset: 2px;
    z-index: 9;
  }

  .ui-surface.surf-active {
    outline: 1px dashed rgba(240, 75, 96, 0.65);
    outline-offset: 2px;
    z-index: 8;
  }

  .surf-badge-bar {
    position: absolute;
    top: -22px;
    left: 0;
    display: inline-flex;
    align-items: center;
    gap: 6px;
    padding: 2px 7px;
    border-radius: 3px 3px 0 0;
    background: #F04B60;
    color: #FFFFFF;
    font-size: 10.5px;
    font-weight: 600;
    white-space: nowrap;
    cursor: grab;
    z-index: 12;
  }

  .surf-nineslice-ring {
    position: absolute;
    inset: 4px;
    border: 1px dashed rgba(255, 210, 120, 0.35);
    border-radius: inherit;
    pointer-events: none;
  }

  .surf-titlebar {
    display: flex;
    align-items: center;
    gap: 8px;
    cursor: grab;
    flex: none;
  }

  .surf-drag-strip {
    position: absolute;
    top: 0;
    left: 0;
    right: 0;
    height: 10px;
    cursor: grab;
    z-index: 3;
  }

  .surf-accent-dot {
    width: 7px;
    height: 7px;
    border-radius: 50%;
    flex: none;
  }

  .surf-title-txt {
    font-weight: 600;
    font-size: 0.96em;
    flex: 1;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .surf-hotkey {
    font-size: 10px;
    padding: 1px 5px;
    border-radius: 3px;
    background: rgba(255, 255, 255, 0.1);
    color: inherit;
    opacity: 0.8;
  }

  .surf-close-btn {
    border: none;
    background: transparent;
    color: inherit;
    opacity: 0.7;
    padding: 0 5px;
    min-height: 20px;
    font-size: 12px;
  }

  .surf-close-btn:hover {
    opacity: 1;
    background: rgba(255, 255, 255, 0.12);
  }

  .surf-body {
    flex: 1;
    min-height: 0;
    overflow: auto;
    display: flex;
    flex-direction: column;
  }

  .resize-handle-e {
    position: absolute;
    top: 8px;
    bottom: 12px;
    right: -4px;
    width: 8px;
    cursor: ew-resize;
    z-index: 12;
  }

  .resize-handle-s {
    position: absolute;
    left: 8px;
    right: 12px;
    bottom: -4px;
    height: 8px;
    cursor: ns-resize;
    z-index: 12;
  }

  .resize-handle-se,
  .resize-corner {
    position: absolute;
    right: -5px;
    bottom: -5px;
    width: 11px;
    height: 11px;
    border-radius: 2px;
    background: #F04B60;
    border: 1.5px solid #FFFFFF;
    cursor: nwse-resize;
    z-index: 14;
  }

  /* Nodes */
  .ui-node {
    position: relative;
    min-width: 0;
  }

  .ui-node.design-mode:hover {
    outline: 1px dashed rgba(240, 75, 96, 0.55);
    outline-offset: 1px;
  }

  .ui-node.node-selected {
    outline: 1.5px solid #F04B60 !important;
    outline-offset: 2px;
  }

  .ui-node.node-stack-child.design-mode {
    cursor: move;
  }

  .ui-node.node-cond-hidden {
    opacity: 0.45;
  }

  .ui-node.node-disabled {
    opacity: 0.5;
    pointer-events: none;
  }

  .sel-tag {
    position: absolute;
    top: -16px;
    right: 0;
    background: #F04B60;
    color: #FFFFFF;
    font: 600 9.5px/1.2 var(--mono);
    padding: 1px 5px;
    border-radius: 2px;
    pointer-events: none;
    z-index: 15;
    white-space: nowrap;
  }

  .cond-tag {
    position: absolute;
    top: 2px;
    right: 2px;
    background: rgba(217, 169, 43, 0.9);
    color: #0B0E14;
    font: 700 9px var(--mono);
    padding: 1px 4px;
    border-radius: 2px;
    pointer-events: none;
    z-index: 10;
  }

  .w-col { display: flex; flex-direction: column; min-width: 0; }
  .w-row { display: flex; align-items: center; flex-wrap: nowrap; min-width: 0; }
  .w-grid { display: grid; min-width: 0; }
  .w-stack { position: relative; width: 100%; border: 1px dashed rgba(255, 255, 255, 0.14); overflow: hidden; }
  .w-card { display: flex; flex-direction: column; min-width: 0; }
  .w-card-title { font-weight: 600; font-size: 0.92em; padding-bottom: 6px; border-bottom: 1px solid; margin-bottom: 2px; }
  .w-tabs { display: flex; flex-direction: column; }
  .w-tab-bar { display: flex; gap: 3px; padding: 3px; }
  .w-tab-btn { flex: 1; border: none; background: transparent; padding: 5px 8px; min-height: 26px; border-radius: 5px; font-size: 0.88em; font-weight: 600; justify-content: center; }
  .w-tab-body { display: flex; flex-direction: column; }
  .w-section { border-top: 1px solid; padding-top: 6px; }
  .w-sec-head { border: none; background: transparent; padding: 2px 0; min-height: 22px; font-weight: 600; font-size: 0.92em; width: 100%; justify-content: flex-start; }
  .w-sec-caret { font: 700 10px var(--mono); width: 12px; }
  .w-scroll { display: flex; flex-direction: column; overflow: auto; }
  .w-spacer { display: flex; align-items: center; justify-content: center; }
  .w-spacer-lbl { font: 10px var(--mono); opacity: 0.38; }
  .w-divider { display: flex; align-items: center; gap: 8px; padding: 2px 0; }
  .w-div-line { flex: 1; height: 1px; }
  .w-div-lbl { font-size: 0.8em; text-transform: uppercase; letter-spacing: 0.06em; }

  .w-heading { font-weight: 700; letter-spacing: -0.01em; }
  .w-label { font-size: 0.92em; line-height: 1.4; }
  .w-badge { display: inline-flex; align-items: center; padding: 2px 8px; border-radius: 999px; font-size: 0.78em; font-weight: 700; letter-spacing: 0.04em; width: fit-content; }
  .w-button { width: 100%; justify-content: center; padding: 7px 12px; min-height: 32px; font-weight: 600; font-size: 0.9em; transition: filter 0.12s ease; }
  .w-button:hover { filter: brightness(1.1); }

  .w-ctrl-row { display: flex; align-items: center; justify-content: space-between; gap: 10px; min-width: 0; }
  .w-ctrl-lbl { font-size: 0.9em; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .w-val-mono { font: 600 0.85em var(--mono); flex: none; }
  .w-field-stack { display: flex; flex-direction: column; gap: 5px; }

  .w-toggle {
    position: relative;
    width: 40px;
    height: 22px;
    min-height: 22px;
    padding: 0;
    border-radius: 999px;
    border: none;
    flex: none;
    transition: background 0.16s ease, box-shadow 0.16s ease;
  }

  .w-toggle-thumb {
    position: absolute;
    top: 3px;
    left: 3px;
    width: 16px;
    height: 16px;
    border-radius: 50%;
    background: #FFFFFF;
    transition: transform 0.16s ease;
  }

  .w-toggle.on .w-toggle-thumb {
    transform: translateX(18px);
  }

  .w-slider-wrap { display: flex; flex-direction: column; gap: 5px; }
  .w-slider-track-shell { position: relative; height: 20px; display: flex; align-items: center; }
  .w-slider-track { position: relative; width: 100%; height: 6px; border-radius: 999px; }
  .w-slider-fill { position: absolute; left: 0; top: 0; bottom: 0; border-radius: 999px; }
  .w-slider-knob {
    position: absolute;
    top: 50%;
    width: 14px;
    height: 14px;
    border-radius: 50%;
    background: #FFFFFF;
    border: 2.5px solid;
    transform: translate(-50%, -50%);
    pointer-events: none;
  }
  .w-slider-native {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    opacity: 0;
    cursor: pointer;
    margin: 0;
  }

  .w-segmented { display: flex; padding: 3px; gap: 3px; }
  .w-seg-opt { flex: 1; border: none; background: transparent; padding: 4px 6px; min-height: 24px; border-radius: 5px; font-size: 0.85em; font-weight: 600; justify-content: center; }
  .w-dropdown, .w-text-inp { padding: 5px 8px; min-height: 30px; font-size: 0.88em; }

  .w-color-chip { display: inline-flex; align-items: center; gap: 8px; }
  .w-color-hex { font: 0.8em var(--mono); }
  .w-swatch-box {
    position: relative;
    width: 28px;
    height: 20px;
    border-radius: 4px;
    border: 1px solid;
    overflow: hidden;
    cursor: pointer;
    background-image:
      linear-gradient(45deg, #444 25%, transparent 25%),
      linear-gradient(-45deg, #444 25%, transparent 25%),
      linear-gradient(45deg, transparent 75%, #444 75%),
      linear-gradient(-45deg, transparent 75%, #444 75%);
    background-size: 8px 8px;
    background-position: 0 0, 0 4px, 4px -4px, -4px 0;
  }
  .w-swatch-fill { position: absolute; inset: 0; }
  .w-swatch-input { position: absolute; inset: 0; opacity: 0; cursor: pointer; }

  .w-keycap {
    min-width: 56px;
    justify-content: center;
    padding: 3px 10px;
    min-height: 24px;
    border-radius: 4px;
    font: 600 0.82em var(--mono);
  }

  .w-xy-pad {
    position: relative;
    width: 100%;
    overflow: hidden;
    cursor: crosshair;
    touch-action: none;
  }
  .w-xy-axis-h { position: absolute; left: 0; right: 0; top: 50%; height: 1px; opacity: 0.5; pointer-events: none; }
  .w-xy-axis-v { position: absolute; top: 0; bottom: 0; left: 50%; width: 1px; opacity: 0.5; pointer-events: none; }
  .w-xy-cross-h { position: absolute; left: 0; right: 0; height: 1px; pointer-events: none; }
  .w-xy-cross-v { position: absolute; top: 0; bottom: 0; width: 1px; pointer-events: none; }
  .w-xy-dot {
    position: absolute;
    width: 12px;
    height: 12px;
    border-radius: 50%;
    border: 2px solid #FFFFFF;
    transform: translate(-50%, -50%);
    pointer-events: none;
  }

  .w-ring-wrap { display: flex; justify-content: center; align-items: center; }
  .w-ring-svg { display: block; overflow: visible; }

  .w-bar-track {
    position: relative;
    height: 12px;
    border-radius: 999px;
    background: rgba(255, 255, 255, 0.1);
    overflow: hidden;
  }
  .w-bar-fill { position: absolute; left: 0; top: 0; bottom: 0; border-radius: 999px; transition: width 0.14s ease; }
  .w-bar-ticks { position: absolute; inset: 0; pointer-events: none; }
  .w-bar-tick { position: absolute; top: 0; bottom: 0; width: 1px; background: rgba(0, 0, 0, 0.45); }

  .w-radial-wrap { display: flex; align-items: center; justify-content: center; flex: 1; }
  .w-radial-svg { display: block; overflow: visible; }
  .w-radial-sector { cursor: pointer; transition: opacity 0.12s ease; }

  .w-image-box {
    position: relative;
    display: flex;
    flex-direction: column;
    align-items: center;
    justify-content: center;
    gap: 4px;
    overflow: hidden;
  }
  .w-img-tag { font: 700 10px var(--mono); opacity: 0.7; letter-spacing: 0.08em; }
  .w-img-path { font-size: 10.5px; opacity: 0.65; }
  .w-ns-guide-t, .w-ns-guide-b { position: absolute; left: 0; right: 0; height: 1px; border-top: 1px dashed rgba(250, 204, 21, 0.55); pointer-events: none; }
  .w-ns-guide-l, .w-ns-guide-r { position: absolute; top: 0; bottom: 0; width: 1px; border-left: 1px dashed rgba(250, 204, 21, 0.55); pointer-events: none; }

  .w-shape-svg { display: block; overflow: visible; }

  .empty-slot {
    padding: 12px 8px;
    border: 1px dashed rgba(255, 255, 255, 0.18);
    border-radius: 4px;
    text-align: center;
    font-size: 11px;
    opacity: 0.55;
  }

  .stage-event-toast {
    position: absolute;
    bottom: 28px;
    left: 50%;
    transform: translateX(-50%);
    background: rgba(13, 16, 23, 0.92);
    border: 1px solid var(--accent);
    color: #F8FAFC;
    border-radius: 4px;
    padding: 4px 12px;
    font-size: 11.5px;
    z-index: 20;
    pointer-events: none;
  }

  .stage-hint {
    position: absolute;
    bottom: 6px;
    left: 10px;
    right: 10px;
    text-align: center;
    font-size: 11px;
    color: rgba(203, 213, 225, 0.58);
    pointer-events: none;
  }
</style>
