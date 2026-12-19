<script lang="ts">
  import CopyButton from "./CopyButton.svelte";
  import Icon from "./Icon.svelte";
  import UiCanvasStage, { type ViewportAspect } from "./UiCanvasStage.svelte";
  import UiInspector from "./UiInspector.svelte";
  import { highlightJson, highlightLua } from "./highlight";
  import { generateCppGlue, generateLuaGlue, generateUiJson } from "./ui_codegen";
  import {
    UI_PALETTE_ITEMS,
    cloneDoc,
    collectAllIds,
    createDefaultNode,
    createUiHistory,
    deleteNode,
    duplicateNode,
    extractBindDefaults,
    findNodeInSurface,
    findSurface,
    insertNode,
    isContainerNode,
    moveNodeStep,
    parseUiDocument,
    pushUiHistory,
    redoUiHistory,
    serializeUiDocument,
    undoUiHistory,
    uniqueUiId,
    updateNode,
    updateSurface,
    type UiDocument,
    type UiHistoryStack,
    type UiNode,
    type UiNodeKind,
    type UiSelection,
  } from "./ui_schema";
  import {
    UI_SURFACE_TEMPLATES,
    UI_THEME_PRESETS,
    applyThemePreset,
    createStarterUiDocument,
    createSurfaceFromTemplate,
  } from "./ui_theme_presets";

  interface Props {
    text: string;
    scriptFolder?: string;
    liveConnected?: boolean;
    onChange: (nextJson: string) => void;
    onPushLive?: (
      uiJson: string,
      previewState: Record<string, unknown>,
      activeSurfaceId: string,
    ) => Promise<{ ok: boolean; error?: string }>;
    onGenerateLua?: (luaCode: string) => void;
  }

  let {
    text,
    scriptFolder = "",
    liveConnected = false,
    onChange,
    onPushLive,
    onGenerateLua,
  }: Props = $props();

  let mode = $state<"design" | "preview">("design");
  let aspect = $state<ViewportAspect>("16:9");
  let showGrid = $state(true);
  let snapToGrid = $state(true);
  let showAnchorGuides = $state(true);

  let leftTab = $state<"tree" | "palette" | "templates">("tree");
  let paletteFilter = $state("");
  let paletteCategory = $state<"All" | "Layout" | "Controls" | "Visuals & Rings">("All");

  let activeSurfaceId = $state<string | null>(null);
  let selection = $state<UiSelection>({ kind: "theme" });
  let hiddenSurfaceIds = $state<Record<string, boolean>>({});

  let previewState = $state<Record<string, unknown>>({});
  let eventLog = $state<string[]>([]);
  let showStateTray = $state(false);

  let codeDrawerOpen = $state(false);
  let codeTab = $state<"lua" | "cpp" | "json">("lua");

  let pushing = $state(false);
  let pushStatus = $state<{ ok: boolean; msg: string } | null>(null);

  let history = $state<UiHistoryStack>(createUiHistory("", 50));
  let lastEmitted = "";
  let dragNeedsSnapshot = false;

  const parsed = $derived.by(() => parseUiDocument(text));
  const doc = $derived<UiDocument | null>(parsed.doc);

  const activeSurface = $derived.by(() => {
    if (!doc) return null;
    if (activeSurfaceId) {
      const hit = findSurface(doc, activeSurfaceId);
      if (hit) return hit;
    }
    return doc.surfaces[0] ?? null;
  });

  const luaGlue = $derived.by(() => (doc ? generateLuaGlue(doc, "ui.json") : ""));
  const cppGlue = $derived.by(() => (doc ? generateCppGlue(doc, "ui.json") : ""));
  const formattedJson = $derived.by(() => (doc ? generateUiJson(doc) : text));

  const filteredPalette = $derived.by(() => {
    const q = paletteFilter.trim().toLowerCase();
    return UI_PALETTE_ITEMS.filter((item) => {
      if (paletteCategory !== "All" && item.category !== paletteCategory) return false;
      if (!q) return true;
      return (
        item.label.toLowerCase().includes(q) ||
        item.kind.toLowerCase().includes(q) ||
        item.description.toLowerCase().includes(q)
      );
    });
  });

  $effect(() => {
    // Sync history when the parent updates `text` externally (e.g. from raw JSON tab or file switch).
    if (text !== lastEmitted) {
      history = createUiHistory(text, 50);
      lastEmitted = text;
    }
  });

  $effect(() => {
    if (!doc) return;
    // Keep activeSurfaceId valid.
    if (!activeSurfaceId || !findSurface(doc, activeSurfaceId)) {
      activeSurfaceId = doc.surfaces[0]?.id ?? null;
      if (activeSurfaceId && selection.kind === "surface") {
        selection = { kind: "surface", surfaceId: activeSurfaceId };
      }
    }
    // Seed any newly added bind keys into previewState without clobbering user preview edits.
    const defaults = extractBindDefaults(doc);
    let changed = false;
    const merged: Record<string, unknown> = { ...previewState };
    for (const [k, v] of Object.entries(defaults)) {
      if (!(k in merged)) {
        merged[k] = v;
        changed = true;
      }
    }
    if (changed) previewState = merged;
  });

  function emitDoc(next: UiDocument, recordHistory = true) {
    const json = serializeUiDocument(next);
    if (recordHistory) {
      history = pushUiHistory(history, json);
    } else {
      history = { ...history, present: json };
    }
    lastEmitted = json;
    onChange(json);
  }

  function mutateDoc(mutator: (draft: UiDocument) => void, recordHistory = true) {
    if (!doc) return;
    const draft = cloneDoc(doc);
    mutator(draft);
    emitDoc(draft, recordHistory);
  }

  function doUndo() {
    if (history.past.length === 0) return;
    history = undoUiHistory(history);
    lastEmitted = history.present;
    onChange(history.present);
  }

  function doRedo() {
    if (history.future.length === 0) return;
    history = redoUiHistory(history);
    lastEmitted = history.present;
    onChange(history.present);
  }

  function handleSelect(sel: UiSelection) {
    selection = sel;
    if (sel.kind === "surface" || sel.kind === "node") {
      activeSurfaceId = sel.surfaceId;
    }
  }

  function handlePresetChange(presetId: string) {
    if (!doc) return;
    emitDoc(applyThemePreset(doc, presetId));
  }

  function addBlankSurface() {
    if (!doc) return;
    mutateDoc((d) => {
      const used = collectAllIds(d);
      const id = uniqueUiId("panel", used);
      d.surfaces.push({
        id,
        kind: "window",
        title: "New Panel",
        anchor: "center",
        x: 0,
        y: 0,
        w: 340,
        h: 380,
        draggable: true,
        resizable: true,
        interactive: true,
        closable: true,
        show_title_bar: true,
        animation: { enter: "fade", duration_ms: 180 },
        children: [
          {
            id: uniqueUiId("heading", used),
            kind: "heading",
            text: "New Surface",
            level: 2,
          },
        ],
      });
      activeSurfaceId = id;
      selection = { kind: "surface", surfaceId: id };
    });
  }

  function addTemplateSurface(templateId: string) {
    if (!doc) return;
    mutateDoc((d) => {
      const used = collectAllIds(d);
      const surf = createSurfaceFromTemplate(templateId, used);
      d.surfaces.push(surf);
      activeSurfaceId = surf.id;
      selection = { kind: "surface", surfaceId: surf.id };
    });
  }

  function duplicateSurface(surfaceId: string) {
    if (!doc) return;
    mutateDoc((d) => {
      const idx = d.surfaces.findIndex((s) => s.id === surfaceId);
      if (idx < 0) return;
      const used = collectAllIds(d);
      const copy = cloneDoc(d.surfaces[idx]);
      copy.id = uniqueUiId(copy.id, used);
      copy.title = `${copy.title} Copy`;
      copy.x += 24;
      copy.y += 24;
      function reidNodes(nodes: UiNode[] | undefined) {
        if (!nodes) return;
        for (const n of nodes) {
          n.id = uniqueUiId(n.id || n.kind, used);
          if (n.children) reidNodes(n.children);
        }
      }
      reidNodes(copy.children);
      d.surfaces.splice(idx + 1, 0, copy);
      activeSurfaceId = copy.id;
      selection = { kind: "surface", surfaceId: copy.id };
    });
  }

  function removeSurface(surfaceId: string) {
    if (!doc) return;
    mutateDoc((d) => {
      const idx = d.surfaces.findIndex((s) => s.id === surfaceId);
      if (idx < 0) return;
      d.surfaces.splice(idx, 1);
      const nextSurf = d.surfaces[Math.min(idx, d.surfaces.length - 1)] ?? null;
      activeSurfaceId = nextSurf?.id ?? null;
      selection = nextSurf ? { kind: "surface", surfaceId: nextSurf.id } : { kind: "theme" };
    });
  }

  function toggleSurfaceVisibility(surfaceId: string) {
    hiddenSurfaceIds = { ...hiddenSurfaceIds, [surfaceId]: !hiddenSurfaceIds[surfaceId] };
  }

  function addPaletteWidget(kind: UiNodeKind) {
    if (!doc) return;
    let targetSurfaceId = activeSurface?.id ?? null;
    if (!targetSurfaceId) {
      addBlankSurface();
      return;
    }
    const used = collectAllIds(doc);
    const newNode = createDefaultNode(kind, used);
    let parentId: string | null = null;
    if (selection.kind === "node" && selection.surfaceId === targetSurfaceId) {
      const surf = findSurface(doc, targetSurfaceId);
      const loc = surf ? findNodeInSurface(surf, selection.nodeId) : null;
      if (loc) {
        if (kind === "tab" && loc.node.kind === "tabs") {
          parentId = loc.node.id;
        } else if (isContainerNode(loc.node)) {
          parentId = loc.node.id;
        } else {
          parentId = loc.parent?.id ?? null;
        }
      }
    }
    const next = insertNode(doc, targetSurfaceId, parentId, newNode);
    emitDoc(next);
    selection = { kind: "node", surfaceId: targetSurfaceId, nodeId: newNode.id };
    leftTab = "tree";
  }

  function handleDuplicateNode(surfaceId: string, nodeId: string) {
    if (!doc) return;
    const res = duplicateNode(doc, surfaceId, nodeId);
    emitDoc(res.doc);
    if (res.newId) selection = { kind: "node", surfaceId, nodeId: res.newId };
  }

  function handleDeleteNode(surfaceId: string, nodeId: string) {
    if (!doc) return;
    const next = deleteNode(doc, surfaceId, nodeId);
    emitDoc(next);
    selection = { kind: "surface", surfaceId };
  }

  function handleMoveNode(surfaceId: string, nodeId: string, dir: -1 | 1) {
    if (!doc) return;
    emitDoc(moveNodeStep(doc, surfaceId, nodeId, dir));
  }

  function handleDragStart() {
    dragNeedsSnapshot = true;
  }

  function consumeDragRecord(): boolean {
    if (!dragNeedsSnapshot) return false;
    dragNeedsSnapshot = false;
    return true;
  }

  function handleMoveSurface(surfaceId: string, x: number, y: number) {
    if (!doc) return;
    const next = updateSurface(doc, surfaceId, (s) => {
      s.x = x;
      s.y = y;
      delete s.x_pct;
      delete s.y_pct;
    });
    emitDoc(next, consumeDragRecord());
  }

  function handleResizeSurface(surfaceId: string, w: number, h: number) {
    if (!doc) return;
    const next = updateSurface(doc, surfaceId, (s) => {
      s.w = w;
      s.h = h;
    });
    emitDoc(next, consumeDragRecord());
  }

  function handleMoveStackNode(surfaceId: string, nodeId: string, x: number, y: number) {
    if (!doc) return;
    const next = updateNode(doc, surfaceId, nodeId, (n) => {
      n.x = x;
      n.y = y;
    });
    emitDoc(next, consumeDragRecord());
  }

  function handleResizeStackNode(surfaceId: string, nodeId: string, w: number, h: number) {
    if (!doc) return;
    const next = updateNode(doc, surfaceId, nodeId, (n) => {
      n.w = w;
      n.h = h;
    });
    emitDoc(next, consumeDragRecord());
  }

  function handlePreviewStateChange(key: string, value: unknown) {
    previewState = { ...previewState, [key]: value };
  }

  function handlePreviewAction(surfaceId: string, nodeId: string, action: string, detail?: string) {
    const stamp = new Date().toLocaleTimeString([], { hour12: false, hour: "2-digit", minute: "2-digit", second: "2-digit" });
    const entry = `[${stamp}] ${surfaceId}.${nodeId} -> ${action}${detail ? ` (${detail})` : ""}`;
    eventLog = [entry, ...eventLog.slice(0, 14)];
  }

  function resetPreviewState() {
    if (!doc) return;
    previewState = extractBindDefaults(doc);
    eventLog = [];
  }

  function resetToStarterDocument() {
    const starter = createStarterUiDocument("custom_ui_mod", "Custom UI Mod", "cdal_dark");
    emitDoc(starter);
    activeSurfaceId = starter.surfaces[0]?.id ?? null;
    selection = activeSurfaceId ? { kind: "surface", surfaceId: activeSurfaceId } : { kind: "theme" };
  }

  async function pushLiveToGame() {
    if (!doc || !onPushLive || pushing) return;
    pushing = true;
    pushStatus = null;
    try {
      const uiJson = generateUiJson(doc);
      const targetSurf = activeSurface?.id ?? doc.surfaces[0]?.id ?? "";
      const res = await onPushLive(uiJson, previewState, targetSurf);
      pushStatus = res.ok
        ? { ok: true, msg: `Pushed "${doc.id}" live${targetSurf ? ` (${targetSurf})` : ""}` }
        : { ok: false, msg: res.error || "Live push failed" };
    } catch (e) {
      pushStatus = { ok: false, msg: String(e) };
    } finally {
      pushing = false;
    }
  }

  function handleKeydown(e: KeyboardEvent) {
    const tag = (e.target as HTMLElement | null)?.tagName;
    const inField = tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT";
    if ((e.ctrlKey || e.metaKey) && !inField) {
      if (e.key.toLowerCase() === "z" && !e.shiftKey) {
        e.preventDefault();
        doUndo();
      } else if (e.key.toLowerCase() === "y" || (e.key.toLowerCase() === "z" && e.shiftKey)) {
        e.preventDefault();
        doRedo();
      }
    } else if (e.key === "Delete" && !inField && mode === "design" && selection.kind === "node") {
      e.preventDefault();
      handleDeleteNode(selection.surfaceId, selection.nodeId);
    }
  }

  function nodeTag(kind: UiNodeKind): string {
    return UI_PALETTE_ITEMS.find((p) => p.kind === kind)?.shortTag ?? kind.slice(0, 3).toUpperCase();
  }

  function nodeDisplayTitle(n: UiNode): string {
    return n.title || n.label || n.text || n.id;
  }
</script>

{#snippet treeRows(nodes: UiNode[], surfaceId: string, depth: number)}
  {#each nodes as node (node.id)}
    {@const isSel = selection.kind === "node" && selection.surfaceId === surfaceId && selection.nodeId === node.id}
    <div class="tree-row" class:on={isSel} style={`padding-left:${8 + depth * 14}px;`}>
      <button
        type="button"
        class="tree-sel-btn"
        onclick={() => handleSelect({ kind: "node", surfaceId, nodeId: node.id })}
      >
        <span class="tree-tag mono">{nodeTag(node.kind)}</span>
        <span class="tree-lbl">{nodeDisplayTitle(node)}</span>
      </button>
      <div class="tree-row-acts">
        <button type="button" class="t-act" title="Move Up" onclick={() => handleMoveNode(surfaceId, node.id, -1)}>^</button>
        <button type="button" class="t-act" title="Move Down" onclick={() => handleMoveNode(surfaceId, node.id, 1)}>v</button>
        <button type="button" class="t-act del" title="Delete" onclick={() => handleDeleteNode(surfaceId, node.id)}>x</button>
      </div>
    </div>
    {#if node.children && node.children.length > 0}
      {@render treeRows(node.children, surfaceId, depth + 1)}
    {/if}
  {/each}
{/snippet}

<!-- svelte-ignore a11y_no_static_element_interactions -->
<div class="uib-wrap" onkeydown={handleKeydown} tabindex="-1">
  {#if parsed.error || !doc}
    <div class="uib-err-box">
      <h3>Invalid ui.json</h3>
      <p class="mono">{parsed.error || "Could not parse ui.json."}</p>
      <div class="row">
        <button type="button" class="primary" onclick={resetToStarterDocument}>Reset to Starter UI</button>
      </div>
    </div>
  {:else}
    <!-- ==================== TOP TOOLBAR ==================== -->
    <div class="uib-toolbar">
      <div class="uib-tb-group">
        <button
          type="button"
          class="small"
          class:primary={selection.kind === "theme"}
          title="Edit global document and theme settings"
          onclick={() => (selection = { kind: "theme" })}
        >
          <Icon name="settings" size={13} />
          <span>Theme</span>
        </button>

        <select
          class="uib-preset-sel"
          title="Quick Theme Preset"
          value={doc.theme.preset ?? "cdal_dark"}
          onchange={(e) => handlePresetChange((e.currentTarget as HTMLSelectElement).value)}
        >
          {#each UI_THEME_PRESETS as p}
            <option value={p.id}>{p.name}</option>
          {/each}
        </select>

        <div class="uib-divider-v"></div>

        <button type="button" class="small" disabled={history.past.length === 0} title="Undo (Ctrl+Z)" onclick={doUndo}>
          Undo ({history.past.length})
        </button>
        <button type="button" class="small" disabled={history.future.length === 0} title="Redo (Ctrl+Y)" onclick={doRedo}>
          Redo
        </button>
      </div>

      <div class="uib-tb-group">
        <div class="seg">
          <button type="button" class:on={mode === "design"} onclick={() => (mode = "design")}>Design</button>
          <button type="button" class:on={mode === "preview"} onclick={() => (mode = "preview")}>Live Preview</button>
        </div>

        <select
          class="uib-aspect-sel mono"
          title="Viewport Aspect Ratio"
          value={aspect}
          onchange={(e) => (aspect = (e.currentTarget as HTMLSelectElement).value as ViewportAspect)}
        >
          <option value="16:9">16:9</option>
          <option value="21:9">21:9</option>
          <option value="16:10">16:10</option>
        </select>

        {#if mode === "design"}
          <button type="button" class="small" class:tb-on={showGrid} onclick={() => (showGrid = !showGrid)}>Grid</button>
          <button type="button" class="small" class:tb-on={snapToGrid} onclick={() => (snapToGrid = !snapToGrid)}>Snap 8px</button>
          <button type="button" class="small" class:tb-on={showAnchorGuides} onclick={() => (showAnchorGuides = !showAnchorGuides)}>Anchors</button>
        {:else}
          <button type="button" class="small" class:tb-on={showStateTray} onclick={() => (showStateTray = !showStateTray)}>State ({Object.keys(previewState).length})</button>
        {/if}
      </div>

      <div class="uib-tb-group uib-tb-right">
        <button
          type="button"
          class="small"
          class:tb-on={codeDrawerOpen}
          onclick={() => (codeDrawerOpen = !codeDrawerOpen)}
        >
          <Icon name="code" size={13} />
          <span>Lua / C++ Glue</span>
        </button>

        {#if onPushLive}
          <button
            type="button"
            class="primary small"
            disabled={!liveConnected || pushing}
            title={liveConnected
              ? `Push ${doc.id} live to running game${scriptFolder ? ` (${scriptFolder})` : ""}`
              : "Connect to running game ([Lua] DevMode=1) to push live preview"}
            onclick={() => void pushLiveToGame()}
          >
            <Icon name="play" size={12} />
            <span>{pushing ? "Pushing..." : "Push Live to Game"}</span>
          </button>
        {/if}
      </div>
    </div>

    {#if parsed.warnings.length > 0 || pushStatus}
      <div class="uib-banners">
        {#if pushStatus}
          <div class="uib-banner" class:ok={pushStatus.ok} class:fail={!pushStatus.ok}>
            <span>{pushStatus.msg}</span>
            <button type="button" class="ghost small" onclick={() => (pushStatus = null)}>x</button>
          </div>
        {/if}
        {#each parsed.warnings as w}
          <div class="uib-banner warn"><span>{w}</span></div>
        {/each}
      </div>
    {/if}

    <!-- ==================== 3-PANE WORKSPACE ==================== -->
    <div class="uib-body">
      <!-- LEFT SIDEBAR -->
      <aside class="uib-left">
        <div class="uib-sec-block">
          <div class="uib-sec-head">
            <span>Surfaces ({doc.surfaces.length})</span>
            <button type="button" class="small" title="Add blank window surface" onclick={addBlankSurface}>+ Add</button>
          </div>
          <div class="uib-surface-list">
            {#each doc.surfaces as s (s.id)}
              {@const isAct = activeSurface?.id === s.id}
              {@const isHidden = !!hiddenSurfaceIds[s.id]}
              <div class="surf-row" class:on={isAct} class:hidden-row={isHidden}>
                <button
                  type="button"
                  class="surf-row-main"
                  onclick={() => handleSelect({ kind: "surface", surfaceId: s.id })}
                >
                  <span class="tree-tag mono">{s.kind.slice(0, 3).toUpperCase()}</span>
                  <span class="surf-row-name">{s.title}</span>
                </button>
                <div class="tree-row-acts">
                  <button type="button" class="t-act" title={isHidden ? "Show in stage" : "Hide in stage"} onclick={() => toggleSurfaceVisibility(s.id)}>{isHidden ? "o" : "*"}</button>
                  <button type="button" class="t-act" title="Duplicate surface" onclick={() => duplicateSurface(s.id)}>+</button>
                  {#if doc.surfaces.length > 1}
                    <button type="button" class="t-act del" title="Delete surface" onclick={() => removeSurface(s.id)}>x</button>
                  {/if}
                </div>
              </div>
            {/each}
          </div>
        </div>

        <div class="uib-left-tabs">
          <button type="button" class="uib-ltab" class:on={leftTab === "tree"} onclick={() => (leftTab = "tree")}>Hierarchy</button>
          <button type="button" class="uib-ltab" class:on={leftTab === "palette"} onclick={() => (leftTab = "palette")}>Widgets</button>
          <button type="button" class="uib-ltab" class:on={leftTab === "templates"} onclick={() => (leftTab = "templates")}>Templates</button>
        </div>

        <div class="uib-left-scroll">
          {#if leftTab === "tree"}
            {#if activeSurface}
              <div class="tree-root-hdr">
                <button
                  type="button"
                  class="tree-root-btn"
                  class:on={selection.kind === "surface" && selection.surfaceId === activeSurface.id}
                  onclick={() => handleSelect({ kind: "surface", surfaceId: activeSurface.id })}
                >
                  <span class="mono">{activeSurface.id}</span>
                  <span class="muted">({activeSurface.children.length})</span>
                </button>
                <button type="button" class="small" onclick={() => (leftTab = "palette")}>+ Widget</button>
              </div>
              {#if activeSurface.children.length === 0}
                <div class="left-empty">No widgets in this surface yet. Switch to Widgets to add controls, rings, or radial wheels.</div>
              {:else}
                {@render treeRows(activeSurface.children, activeSurface.id, 0)}
              {/if}
            {:else}
              <div class="left-empty">Add a surface or pick a template to start building.</div>
            {/if}

          {:else if leftTab === "palette"}
            <div class="pal-controls">
              <input
                type="text"
                class="pal-search"
                placeholder="Filter widgets..."
                value={paletteFilter}
                oninput={(e) => (paletteFilter = (e.currentTarget as HTMLInputElement).value)}
              />
              <div class="pal-cats">
                {#each ["All", "Layout", "Controls", "Visuals & Rings"] as const as cat}
                  <button
                    type="button"
                    class="pal-cat-btn"
                    class:on={paletteCategory === cat}
                    onclick={() => (paletteCategory = cat)}
                  >{cat === "Visuals & Rings" ? "Visuals" : cat}</button>
                {/each}
              </div>
            </div>
            <div class="pal-grid">
              {#each filteredPalette as item (item.kind)}
                <button
                  type="button"
                  class="pal-item"
                  title={`${item.label}: ${item.description}`}
                  onclick={() => addPaletteWidget(item.kind)}
                >
                  <span class="pal-tag mono">{item.shortTag}</span>
                  <span class="pal-name">{item.label}</span>
                </button>
              {/each}
            </div>

          {:else if leftTab === "templates"}
            <div class="tpl-list">
              <div class="tpl-note">Click any starter template to add it as a new surface in this document.</div>
              {#each UI_SURFACE_TEMPLATES as tpl (tpl.id)}
                <button type="button" class="tpl-card" onclick={() => addTemplateSurface(tpl.id)}>
                  <div class="tpl-head">
                    <strong>{tpl.name}</strong>
                    <span class="kind">{tpl.kind}</span>
                  </div>
                  <span class="tpl-desc">{tpl.description}</span>
                </button>
              {/each}
            </div>
          {/if}
        </div>
      </aside>

      <!-- CENTER STAGE + OPTIONAL LIVE STATE / CODE DRAWER -->
      <main class="uib-center">
        <UiCanvasStage
          {doc}
          activeSurfaceId={activeSurface?.id ?? null}
          {hiddenSurfaceIds}
          {selection}
          {mode}
          {aspect}
          {showGrid}
          {snapToGrid}
          {showAnchorGuides}
          {previewState}
          lastEventLog={eventLog[0] ?? ""}
          onSelect={handleSelect}
          onDragStart={handleDragStart}
          onMoveSurface={handleMoveSurface}
          onResizeSurface={handleResizeSurface}
          onMoveStackNode={handleMoveStackNode}
          onResizeStackNode={handleResizeStackNode}
          onPreviewStateChange={handlePreviewStateChange}
          onPreviewAction={handlePreviewAction}
        />

        {#if mode === "preview" && showStateTray}
          <div class="state-tray">
            <div class="tray-head">
              <strong>Simulated Live State</strong>
              <button type="button" class="small" onclick={resetPreviewState}>Reset Defaults</button>
              <button type="button" class="small ghost" onclick={() => (showStateTray = false)}>Close</button>
            </div>
            <div class="tray-grid">
              {#each Object.entries(previewState) as [k, val]}
                <div class="tray-item">
                  <span class="mono tray-key">{k}</span>
                  {#if typeof val === "boolean"}
                    <input
                      type="checkbox"
                      checked={val}
                      onchange={(e) => handlePreviewStateChange(k, (e.currentTarget as HTMLInputElement).checked)}
                    />
                  {:else if typeof val === "number"}
                    <input
                      type="number"
                      step="0.05"
                      class="mono tray-inp"
                      value={val}
                      oninput={(e) => handlePreviewStateChange(k, Number((e.currentTarget as HTMLInputElement).value) || 0)}
                    />
                  {:else}
                    <input
                      type="text"
                      class="mono tray-inp"
                      value={String(val ?? "")}
                      oninput={(e) => handlePreviewStateChange(k, (e.currentTarget as HTMLInputElement).value)}
                    />
                  {/if}
                </div>
              {/each}
            </div>
          </div>
        {/if}

        {#if codeDrawerOpen}
          <div class="code-drawer">
            <div class="code-drawer-head">
              <div class="seg">
                <button type="button" class:on={codeTab === "lua"} onclick={() => (codeTab = "lua")}>main.lua (BSX Lua)</button>
                <button type="button" class:on={codeTab === "cpp"} onclick={() => (codeTab = "cpp")}>C++ (BSX.CustomUI/1)</button>
                <button type="button" class:on={codeTab === "json"} onclick={() => (codeTab = "json")}>ui.json</button>
              </div>
              <div class="row">
                {#if codeTab === "lua" && onGenerateLua}
                  <button type="button" class="primary small" onclick={() => onGenerateLua?.(luaGlue)}>
                    Apply to main.lua
                  </button>
                {/if}
                <CopyButton text={codeTab === "lua" ? luaGlue : codeTab === "cpp" ? cppGlue : formattedJson} />
                <button type="button" class="small ghost" onclick={() => (codeDrawerOpen = false)}>Close</button>
              </div>
            </div>
            <pre class="mono code-drawer-pre"><code>{#if codeTab === "lua"}{@html highlightLua(luaGlue)}{:else if codeTab === "json"}{@html highlightJson(formattedJson)}{:else}{cppGlue}{/if}</code></pre>
          </div>
        {/if}
      </main>

      <!-- RIGHT INSPECTOR -->
      <UiInspector
        {doc}
        {selection}
        onApplyPreset={handlePresetChange}
        onUpdateDoc={(fn) => mutateDoc(fn)}
        onDuplicateNode={handleDuplicateNode}
        onDeleteNode={handleDeleteNode}
        onMoveNode={handleMoveNode}
      />
    </div>
  {/if}
</div>

<style>
  .uib-wrap {
    display: flex;
    flex-direction: column;
    flex: 1;
    width: 100%;
    height: 100%;
    min-width: 0;
    min-height: 0;
    background: var(--bg);
    outline: none;
  }

  .uib-err-box {
    margin: 18px;
    padding: 16px;
    border: 1px solid var(--fail);
    border-radius: var(--radius);
    background: var(--surface);
    display: grid;
    gap: 10px;
    max-width: 640px;
  }

  .uib-toolbar {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    padding: 6px 10px;
    border-bottom: 1px solid var(--line);
    background: var(--side);
    flex-wrap: wrap;
    flex: none;
  }

  .uib-tb-group {
    display: flex;
    align-items: center;
    gap: 6px;
    flex-wrap: wrap;
  }

  .uib-tb-right {
    margin-left: auto;
  }

  .uib-divider-v {
    width: 1px;
    height: 18px;
    background: var(--line2);
  }

  .uib-preset-sel {
    width: 142px;
    min-height: 24px;
    padding: 2px 6px;
    font-size: 12px;
  }

  .uib-aspect-sel {
    width: 72px;
    min-height: 24px;
    padding: 2px 6px;
    font-size: 11.5px;
  }

  button.tb-on {
    background: var(--sel);
    border-color: var(--accent);
    color: var(--text);
  }

  .uib-banners {
    display: grid;
    gap: 4px;
    padding: 4px 10px;
    border-bottom: 1px solid var(--line);
    background: var(--surface);
    flex: none;
  }

  .uib-banner {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    font-size: 12px;
    padding: 2px 6px;
    border-left: 3px solid var(--muted);
  }

  .uib-banner.ok { border-left-color: var(--ok); color: var(--ok); }
  .uib-banner.fail { border-left-color: var(--fail); color: var(--fail); }
  .uib-banner.warn { border-left-color: var(--warn); color: var(--warn); }

  .uib-body {
    display: flex;
    flex: 1;
    min-width: 0;
    min-height: 0;
    overflow: hidden;
  }

  /* Left Sidebar */
  .uib-left {
    width: 248px;
    flex: none;
    display: flex;
    flex-direction: column;
    min-height: 0;
    border-right: 1px solid var(--line);
    background: var(--side);
  }

  .uib-sec-block {
    padding: 8px;
    border-bottom: 1px solid var(--line);
    display: grid;
    gap: 6px;
    flex: none;
  }

  .uib-sec-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    font-size: 11px;
    font-weight: 700;
    text-transform: uppercase;
    letter-spacing: 0.06em;
    color: var(--muted);
  }

  .uib-surface-list {
    display: grid;
    gap: 3px;
    max-height: 126px;
    overflow: auto;
  }

  .surf-row {
    display: flex;
    align-items: center;
    gap: 4px;
    padding: 2px 4px;
    border-radius: var(--radius-sm);
    border: 1px solid transparent;
  }

  .surf-row:hover {
    background: var(--surface);
  }

  .surf-row.on {
    background: var(--sel);
    border-color: var(--line2);
  }

  .surf-row.hidden-row {
    opacity: 0.55;
  }

  .surf-row-main {
    all: unset;
    flex: 1;
    min-width: 0;
    display: flex;
    align-items: center;
    gap: 6px;
    cursor: pointer;
    padding: 2px;
    font-size: 12px;
  }

  .surf-row-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .uib-left-tabs {
    display: flex;
    border-bottom: 1px solid var(--line);
    background: var(--bg);
    flex: none;
  }

  .uib-ltab {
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

  .uib-ltab.on {
    color: var(--text);
    border-bottom-color: var(--accent);
  }

  .uib-left-scroll {
    flex: 1;
    min-height: 0;
    overflow: auto;
    padding: 6px;
    display: flex;
    flex-direction: column;
    gap: 4px;
  }

  .tree-root-hdr {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 4px;
    padding-bottom: 4px;
    border-bottom: 1px solid var(--line);
    margin-bottom: 2px;
  }

  .tree-root-btn {
    all: unset;
    cursor: pointer;
    font-size: 11.5px;
    display: flex;
    align-items: center;
    gap: 5px;
    padding: 2px 5px;
    border-radius: var(--radius-sm);
  }

  .tree-root-btn.on {
    background: var(--sel);
    color: var(--accent);
    font-weight: 600;
  }

  .tree-row {
    display: flex;
    align-items: center;
    gap: 4px;
    padding: 2px 4px;
    border-radius: var(--radius-sm);
  }

  .tree-row:hover {
    background: var(--surface);
  }

  .tree-row.on {
    background: var(--sel);
    outline: 1px solid var(--accent);
  }

  .tree-sel-btn {
    all: unset;
    flex: 1;
    min-width: 0;
    display: flex;
    align-items: center;
    gap: 6px;
    cursor: pointer;
    padding: 2px 0;
    font-size: 12px;
  }

  .tree-tag {
    font-size: 9.5px;
    padding: 1px 4px;
    border-radius: 2px;
    background: var(--surface);
    border: 1px solid var(--line);
    color: var(--muted);
    flex: none;
  }

  .tree-lbl {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .tree-row-acts {
    display: flex;
    gap: 2px;
    flex: none;
  }

  .t-act {
    all: unset;
    cursor: pointer;
    font: 600 10px var(--mono);
    color: var(--muted);
    padding: 1px 4px;
    border-radius: 2px;
  }

  .t-act:hover {
    background: var(--line);
    color: var(--text);
  }

  .t-act.del:hover {
    color: var(--fail);
  }

  .left-empty {
    padding: 16px 10px;
    text-align: center;
    font-size: 12px;
    color: var(--muted);
    line-height: 1.45;
  }

  /* Palette */
  .pal-controls {
    display: grid;
    gap: 6px;
    margin-bottom: 4px;
  }

  .pal-search {
    min-height: 26px;
    padding: 2px 7px;
    font-size: 12px;
  }

  .pal-cats {
    display: flex;
    gap: 3px;
  }

  .pal-cat-btn {
    flex: 1;
    justify-content: center;
    padding: 2px 4px;
    min-height: 22px;
    font-size: 11px;
    background: var(--bg);
    color: var(--muted);
  }

  .pal-cat-btn.on {
    background: var(--sel);
    border-color: var(--accent);
    color: var(--text);
  }

  .pal-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 5px;
  }

  .pal-item {
    display: grid;
    gap: 3px;
    justify-items: start;
    padding: 6px 7px;
    min-height: 0;
    background: var(--bg);
    border: 1px solid var(--line);
    border-radius: var(--radius-sm);
    text-align: left;
  }

  .pal-item:hover {
    border-color: var(--accent);
    background: var(--surface);
  }

  .pal-tag {
    font-size: 9.5px;
    color: var(--accent);
    font-weight: 700;
  }

  .pal-name {
    font-size: 11.5px;
    font-weight: 500;
    color: var(--text);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    max-width: 100%;
  }

  /* Templates */
  .tpl-list {
    display: grid;
    gap: 7px;
  }

  .tpl-note {
    font-size: 11px;
    color: var(--muted);
    line-height: 1.4;
  }

  .tpl-card {
    display: grid;
    gap: 4px;
    padding: 8px 9px;
    min-height: 0;
    background: var(--bg);
    border: 1px solid var(--line);
    border-radius: var(--radius);
    text-align: left;
    justify-items: stretch;
  }

  .tpl-card:hover {
    border-color: var(--accent);
    background: var(--surface);
  }

  .tpl-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    font-size: 12px;
  }

  .tpl-desc {
    font-size: 11px;
    color: var(--muted);
    line-height: 1.38;
  }

  /* Center */
  .uib-center {
    flex: 1;
    min-width: 0;
    min-height: 0;
    display: flex;
    flex-direction: column;
    overflow: hidden;
  }

  .state-tray {
    border-top: 1px solid var(--line);
    background: var(--side);
    padding: 8px 10px;
    max-height: 170px;
    overflow: auto;
    display: grid;
    gap: 7px;
    flex: none;
  }

  .tray-head {
    display: flex;
    align-items: center;
    gap: 8px;
    font-size: 12px;
  }

  .tray-head strong {
    margin-right: auto;
  }

  .tray-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(190px, 1fr));
    gap: 6px;
  }

  .tray-item {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    padding: 4px 7px;
    border: 1px solid var(--line);
    border-radius: var(--radius-sm);
    background: var(--bg);
  }

  .tray-key {
    font-size: 11px;
    color: var(--muted);
    overflow: hidden;
    text-overflow: ellipsis;
  }

  .tray-inp {
    width: 82px;
    min-height: 22px;
    padding: 1px 5px;
    font-size: 11px;
  }

  .code-drawer {
    border-top: 1px solid var(--line2);
    background: var(--side);
    height: 250px;
    display: flex;
    flex-direction: column;
    flex: none;
  }

  .code-drawer-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    padding: 6px 10px;
    border-bottom: 1px solid var(--line);
    flex-wrap: wrap;
  }

  .code-drawer-pre {
    flex: 1;
    min-height: 0;
    overflow: auto;
    margin: 0;
    border: none;
    border-radius: 0;
    background: var(--bg);
    font-size: 11.5px;
    line-height: 1.48;
  }

  .code-drawer-pre code {
    background: transparent;
    padding: 0;
    font: inherit;
    color: inherit;
  }
</style>
