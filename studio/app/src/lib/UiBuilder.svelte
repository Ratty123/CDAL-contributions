<script lang="ts">
  import CopyButton from "./CopyButton.svelte";
  import Icon from "./Icon.svelte";
  import UiLayerList, { type LayerAction } from "./UiLayerList.svelte";
  import UiNewDesign from "./UiNewDesign.svelte";
  import {layoutScale,pointerTransfers} from "./ui_drag";
  import {fitPath, type VectorPath} from "./ui_vectors";
  import UiParts from "./UiParts.svelte";
  import {activePalette, paletteChanged, linkLegacyPaints} from "./ui_palette";
  import { savedParts, storeParts, library, instantiate, applyAppearance, type Part } from "./ui_components";
  import {
    translate, layerTitle, layerRect, transform, topLayers, isLocked, placeLayer,
    alignLayers, groupLayers, ungroup, freeLayout, type Place, type Axis, type Measurements,
  } from "./ui_layers";
  import { isDescendantOf, cloneNodeWithFreshIds } from "./ui_schema";
  import OverlayCanvas from "./OverlayCanvas.svelte";
  import type { OverlaySnapshotResult, PreviewFrame, PreviewHit } from "./api";
  import UiCanvasStage, { type ViewportAspect } from "./UiCanvasStage.svelte";
  import UiInspector from "./UiInspector.svelte";
  import type { UiAssetEntry, UiPanelSnapshot, UiWidgetSnapshot } from "./api";
  import { highlightJson, highlightLua } from "./highlight";
  import { generateCppGlue, generateLuaGlue, generateUiJson } from "./ui_codegen";
  import {
    buildControlTreeRows,
    parsePanelLayout,
    stripImGuiId,
    type ControlTreeRow,
    type ParsedNode,
  } from "./ui_skin";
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
    type UiSurface,
  } from "./ui_schema";
  import {
    UI_SURFACE_TEMPLATES,
    UI_THEME_PRESETS,
    applyThemePreset,
    createStarterUiDocument,
    insertTemplateSurface,
  } from "./ui_theme_presets";

  interface Props {
    embedded?: boolean;
    solo?: boolean;
    initialNode?: string;
    original?: string;
    hubRevision?:string;
    hubHistory?:{undo:number;redo:number;step:(redo:boolean)=>void};
    onHubGeometry?:(hit:PreviewHit,resize:boolean,dx:number,dy:number,scale:number,edge?:string)=>void;
    text: string;
    scriptFolder?: string;
    modOwner?: string;
    modName?: string;
    modPanels?: UiPanelSnapshot[];
    activeModPanelId?: number | null;
    assets?: UiAssetEntry[];
    assetUrls?: Record<string, string>;
    assetsBusy?: boolean;
    onSaveProject?: () => Promise<void>;
    onImportAsset?: () => Promise<UiAssetEntry | null>;
    onDeleteAsset?: (relPath: string) => Promise<void>;
    onRefreshAssets?: () => Promise<void>;
    onRequestEngineSnap: (args: PreviewFrame) => Promise<OverlaySnapshotResult>;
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
    embedded = false,
    solo = false,
    initialNode = "",
    original = "",
    hubRevision="",
    hubHistory,
    onHubGeometry,
    text,
    scriptFolder = "",
    modOwner = "",
    modName = "",
    modPanels = [],
    activeModPanelId = null,
    assets = [],
    assetUrls = {},
    assetsBusy = false,
    onSaveProject,
    onImportAsset,
    onDeleteAsset,
    onRefreshAssets,
    onRequestEngineSnap,
    liveConnected = false,
    onChange,
    onPushLive,
    onGenerateLua,
  }: Props = $props();

  let mode = $state<"design" | "preview">("design");
  let aspect = $state<ViewportAspect>("16:9");
  let sketch = $state(false);
  let testEpoch = $state(0);
  let observed = $state.raw<Record<string,unknown>>({});
  let showGrid = $state(false);
  let snapToGrid = $state(true);
  let showAnchorGuides = $state(false);

  let leftTab = $state<"tree" | "palette" | "mod_controls" | "assets" | "templates">("tree");
  let paletteFilter = $state("");
  const categories=["All","Inputs","Sliders","Basics","Icons","Shapes","Dials","Charts"];
  let paletteCategory = $state("All");
  let modControlFilter = $state("");
  let importPanelId = $state<number | null>(null);
  let assetDims = $state<Record<string, { w: number; h: number }>>({});

  let activeSurfaceId = $state<string | null>(null);
  let selection = $state<UiSelection>({ kind: "theme" });
  let initialized = false;
  $effect(()=>{
    const first=doc?.surfaces[0];
    if(initialized||!first)return;
    initialized=true;
    if(!first.children.length)leftTab="palette";
    if(initialNode && findNodeInSurface(first,initialNode)) selectIds(first.id,[initialNode]);
    else handleSelect({kind:"surface",surfaceId:first.id});
  });
  let hiddenSurfaceIds = $state<Record<string, boolean>>({});

  let previewOverrides = $state<Record<string, unknown>>({});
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

  const previewState = $derived({...(doc ? extractBindDefaults(doc) : {}), ...previewOverrides});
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

  interface PaletteEntry {
    key: string;
    kind: UiNodeKind;
    label: string;
    category: "Layout" | "Controls" | "Visuals & Rings";
    shortTag: string;
    description: string;
    configure?: (node: UiNode) => void;
  }

  const allPaletteEntries = $derived.by<PaletteEntry[]>(() => {
    const base: PaletteEntry[] = UI_PALETTE_ITEMS.map((item) => ({
      key: `kind:${item.kind}`,
      kind: item.kind,
      label: item.kind === "stack" ? "Stack (Free Layer)" : item.kind === "listbox" ? "Searchable List" : item.label,
      category: item.category,
      shortTag: item.shortTag,
      description: item.description,
    }));

    const extras: PaletteEntry[] = [
      {
        key: "preset:vertical_divider",
        kind: "divider",
        label: "Vertical Divider",
        category: "Layout",
        shortTag: "DIV",
        description: "Separate adjacent controls or columns",
        configure: n => { n.vertical = true; n.w = 8; n.h = 32; },
      },
      {
        key: "preset:vertical_slider",
        kind: "slider",
        label: "Vertical Slider",
        category: "Controls",
        shortTag: "VSL",
        description: "Vertical numeric slider bar",
        configure: (n) => {
          n.slider_vertical = true;
          n.w = 34;
          n.h = 136;
          n.label = "Level";
        },
      },
      {
        key: "preset:nine_slice_card",
        kind: "card",
        label: "9-Slice Card",
        category: "Layout",
        shortTag: "9SL",
        description: "Card framed with a 9-slice PNG border",
        configure: (n) => {
          n.title = "9-Slice Frame";
          n.style = {
            ...(n.style ?? {}),
            nine_slice: {
              image: assets[0]?.rel_path ?? "assets/frame_9slice.png",
              l: 12,
              t: 12,
              r: 12,
              b: 12,
              tint: "#FFFFFFFF",
            },
          };
        },
      },
      {
        key: "preset:crosshair_shape",
        kind: "shape",
        label: "Crosshair",
        category: "Visuals & Rings",
        shortTag: "XHR",
        description: "Crisp HUD reticle or corner bracket frame",
        configure: (n) => {
          n.shape_kind = "crosshair";
          n.radius = 22;
          n.w = 48;
          n.h = 48;
          n.stroke = "$accent";
          n.stroke_width = 2;
          n.fill = "#00000000";
        },
      },
    ];

    const out = [...base];
    const insertIdx = out.findIndex((x) => x.kind === "slider");
    if (insertIdx >= 0) out.splice(insertIdx + 1, 0, extras[0]);
    else out.push(extras[0]);
    const cardIdx = out.findIndex((x) => x.kind === "card");
    if (cardIdx >= 0) out.splice(cardIdx + 1, 0, extras[1]);
    else out.push(extras[1]);
    out.push(extras[2],
      { key:"preset:curve",kind:"shape",label:"Bézier curve",shortTag:"CRV",category:"Visuals & Rings",
        description:"Draw a smooth vector path with two editable handles",
        configure:n=>Object.assign(n,{shape_kind:"bezier",w:220,h:70,points:[[3,65],[90,65],[113,5],[217,5]],
          stroke_width:3,stroke:"$accent",filled:false}) },
      { key:"preset:line",kind:"shape",label:"Polyline",shortTag:"PTH",category:"Visuals & Rings",
        description:"Draw a line chart or an angular accent point by point",
        configure:n=>Object.assign(n,{shape_kind:"polyline",w:208,h:48,points:[[2,42],[48,19],[70,32],[130,8],[160,16],[205,3]],
          stroke_width:2,stroke:"$accent_secondary",filled:false}) },
      { key:"preset:hotspot",kind:"button",label:"Invisible hotspot",shortTag:"HIT",category:"Controls",
        description:"Add a click target over artwork in a free stack",
        configure:n=>Object.assign(n,{label:"Hotspot",hide_label:true,w:72,h:44,action:n.id,
          style:{edge:"square",bg:"#00000000",hover_bg:"#00000000",pressed_bg:"#00000000",border_width:0}}) },
      { key:"preset:cut",kind:"button",label:"Cut corner button",shortTag:"BTN",category:"Controls",
        description:"Angled edges, hover and pressed colors with an optional texture",
        configure:n=>Object.assign(n,{label:"Apply",variant:"primary",h:40,style:{edge:"cut",corners:[0,12,0,12],
          border_width:0,bg:"$accent",bg_gradient_end:"$accent_secondary"}}) },
      { key:"preset:arc",kind:"shape",label:"Gradient arc",shortTag:"ARC",category:"Visuals & Rings",
        description:"Set the arc sweep, gradient, radius and stroke",
        configure:n=>Object.assign(n,{shape_kind:"arc",w:132,h:132,radius:58,start_angle:135,end_angle:405,
          stroke_width:7,fill:"$accent_secondary",fill_gradient_end:"$accent"}) },
      { key:"preset:frame",kind:"shape",label:"Corner frame",shortTag:"FRM",category:"Visuals & Rings",
        description:"Adjust a frame with accented corners",
        configure:n=>Object.assign(n,{shape_kind:"frame",w:240,h:120,filled:false,
          stroke_width:2,fill:"$accent",stroke:"$text_muted"}) });

    out.splice(insertIdx + 1, 0,
      {key:"preset:dial",kind:"ring",label:"Rotary dial",shortTag:"DIAL",category:"Controls",
        description:"Drag around a partial arc to change a bound value",
        configure:n=>Object.assign(n,{dial:true,label:"Level",ticks:12,step:1,min:0,max:100,value:65,format:"%.0f%%",radius:60})},
      {key:"preset:meter",kind:"slider",label:"Segmented fader",shortTag:"MTR",category:"Controls",
        description:"Adjust a textured or gradient meter with discrete divisions",
        configure:n=>Object.assign(n,{thumb:"meter",track_size:18,ticks:16,min:0,max:100,default_value:50,step:1,format:"%.0f%%"})}
    );
    return out;
  });

  const filteredPalette = $derived.by(() => {
    const q = paletteFilter.trim().toLowerCase();
    return allPaletteEntries.filter((item) => {
      if (paletteCategory !== "All" && paletteCategory !== "Basics") return false;
      if (!q) return true;
      return (
        item.label.toLowerCase().includes(q) ||
        item.kind.toLowerCase().includes(q) ||
        item.description.toLowerCase().includes(q)
      );
    });
  });

  const allModControlRows = $derived.by<ControlTreeRow[]>(() => buildControlTreeRows(modPanels));

  const boundWidgetRefs = $derived.by<Set<string>>(() => {
    const refs = new Set<string>();
    if (!doc) return refs;
    function walk(nodes: UiNode[] | undefined) {
      if (!nodes) return;
      for (const n of nodes) {
        if (n.bind_widget) refs.add(n.bind_widget);
        if (n.bind_widget_x) refs.add(n.bind_widget_x);
        if (n.bind_widget_y) refs.add(n.bind_widget_y);
        if (n.action_widget) refs.add(n.action_widget);
        if (n.items) {
          for (const it of n.items) {
            if (it.action_widget) refs.add(it.action_widget);
          }
        }
        if (n.children) walk(n.children);
      }
    }
    for (const s of doc.surfaces) walk(s.children);
    return refs;
  });

  const groupedModControls = $derived.by(() => {
    const q = modControlFilter.trim().toLowerCase();
    const groups: Array<{
      panelId: number;
      panelTitle: string;
      owner: string;
      rows: Array<ControlTreeRow & { sectionTitle: string; ref: string }>;
    }> = [];
    const byId = new Map<number, (typeof groups)[number]>();
    for (const p of modPanels) {
      const g = {
        panelId: p.panel_id,
        panelTitle: stripImGuiId(p.title) || `Panel ${p.panel_id}`,
        owner: p.owner || modOwner,
        rows: [] as Array<ControlTreeRow & { sectionTitle: string; ref: string }>,
      };
      groups.push(g);
      byId.set(p.panel_id, g);
    }
    let currentSection = "";
    let lastPanelId: number | null = null;
    for (const r of allModControlRows) {
      if (r.panelId !== lastPanelId) {
        currentSection = "";
        lastPanelId = r.panelId;
      }
      if (r.widget.kind_name === "section" || r.widget.kind_name === "tab" || r.widget.kind_name === "tree") {
        currentSection = r.displayLabel;
        continue;
      }
      if (r.isContainer || r.widget.kind_name === "separator") continue;
      const g = byId.get(r.panelId);
      if (!g) continue;
      const ref = g.owner ? `${g.owner}::${r.widget.key}` : r.widget.key;
      if (
        q &&
        !r.displayLabel.toLowerCase().includes(q) &&
        !r.widget.kind_name.toLowerCase().includes(q) &&
        !r.widget.key.toLowerCase().includes(q) &&
        !currentSection.toLowerCase().includes(q) &&
        !g.panelTitle.toLowerCase().includes(q)
      ) {
        continue;
      }
      g.rows.push({ ...r, sectionTitle: currentSection, ref });
    }
    return groups.filter((g) => g.rows.length > 0);
  });

  const totalBindableControls = $derived(
    allModControlRows.filter((r) => !r.isContainer && r.widget.kind_name !== "separator").length,
  );

  const selectedImportPanel = $derived.by<UiPanelSnapshot | null>(() => {
    if (!modPanels.length) return null;
    const targetId = importPanelId ?? activeModPanelId;
    if (targetId !== null) {
      const hit = modPanels.find((p) => p.panel_id === targetId);
      if (hit) return hit;
    }
    return modPanels[0];
  });

  $effect(() => {
    if (text !== lastEmitted) {
      previewOverrides={};
      history = createUiHistory(text, 50);
      lastEmitted = text;
    }
  });

  $effect(() => {
    if (activeModPanelId !== null && modPanels.some((p) => p.panel_id === activeModPanelId)) {
      if (importPanelId === null || !modPanels.some((p) => p.panel_id === importPanelId)) {
        importPanelId = activeModPanelId;
      }
    }
  });

  $effect(() => {
    if (!doc) return;
    if (!activeSurfaceId || !findSurface(doc, activeSurfaceId)) {
      activeSurfaceId = doc.surfaces[0]?.id ?? null;
      if (activeSurfaceId && selection.kind === "surface") {
        selection = { kind: "surface", surfaceId: activeSurfaceId };
      }
    }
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
    if (paletteChanged(doc.theme,draft.theme)) linkLegacyPaints(draft);
    emitDoc(draft, recordHistory);
  }

  function doUndo() {
    if(hubHistory)return hubHistory.step(false);
    if (history.past.length === 0) return;
    history = undoUiHistory(history);
    lastEmitted = history.present;
    onChange(history.present);
  }

  function doRedo() {
    if(hubHistory)return hubHistory.step(true);
    if (history.future.length === 0) return;
    history = redoUiHistory(history);
    lastEmitted = history.present;
    onChange(history.present);
  }

  function handleSelect(sel: UiSelection) {
    alsoSelected=[];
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
        w: 360,
        h: 420,
        draggable: true,
        resizable: true,
        interactive: true,
        closable: true,
        show_title_bar: true,
        animation: { enter: "fade", duration_ms: 160 },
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
      const surf=insertTemplateSurface(d,templateId,modOwner,modPanels);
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

  function resolveInsertionParent(targetSurfaceId: string, kind: UiNodeKind): string | null {
    if (!doc) return null;
    if (selection.kind === "node" && selection.surfaceId === targetSurfaceId) {
      const surf = findSurface(doc, targetSurfaceId);
      const loc = surf ? findNodeInSurface(surf, selection.nodeId) : null;
      if (loc) {
        if (kind === "tab" && loc.node.kind === "tabs") return loc.node.id;
        if (isContainerNode(loc.node)) return loc.node.id;
        return loc.parent?.id ?? null;
      }
    }
    return null;
  }

  function insertConfiguredNode(newNode: UiNode, switchToTree = false) {
    if (!doc) return;
    let targetSurfaceId = activeSurface?.id ?? null;
    if (!targetSurfaceId) {
      addBlankSurface();
      return;
    }
    const parentId = resolveInsertionParent(targetSurfaceId, newNode.kind);
    const next = insertNode(doc, targetSurfaceId, parentId, newNode);
    emitDoc(next);
    selectIds(targetSurfaceId,[newNode.id]);
    if (switchToTree) leftTab = "tree";
  }

  // ---------- Mod Control -> Pre-Bound Custom UI Node & Panel Scaffolder ----------

  function widgetToBoundNode(w: UiWidgetSnapshot, owner: string, used: Set<string>): UiNode | null {
    const k = w.kind_name;
    const cleanLabel = stripImGuiId(w.label).trim();
    const bindRef = owner ? `${owner}::${w.key}` : w.key;
    const stem = cleanLabel || k;

    if (k === "checkbox") {
      return {
        id: uniqueUiId(`chk_${stem}`, used),
        kind: "checkbox",
        label: cleanLabel || "Option",
        bind_widget: bindRef,
        default_value: Boolean(w.bool_value),
      };
    }
    if (k === "slider" || k === "drag_float") {
      const min = w.min_value ?? 0;
      const max = w.max_value !== undefined && w.max_value > min ? w.max_value : min + 1;
      const span = Math.abs(max - min);
      const step = span >= 50 ? 1 : span >= 10 ? 0.1 : 0.01;
      return {
        id: uniqueUiId(`sld_${stem}`, used),
        kind: "slider",
        label: cleanLabel || "Value",
        bind_widget: bindRef,
        min,
        max,
        step,
        format: span >= 50 ? "%.0f" : span >= 10 ? "%.1f" : "%.2f",
        default_value: w.float_value ?? min,
      };
    }
    if (k === "combo") {
      const opts = w.items && w.items.length > 0 ? [...w.items] : ["Default"];
      const idx = typeof w.int_value === "number" && w.int_value >= 0 && w.int_value < opts.length ? w.int_value : 0;
      return {
        id: uniqueUiId(`drp_${stem}`, used),
        kind: "dropdown",
        label: cleanLabel || "Select",
        bind_widget: bindRef,
        options: opts,
        default_value: opts[idx] ?? opts[0],
      };
    }
    if (k === "listbox") {
      const opts = w.items && w.items.length > 0 ? [...w.items] : [];
      return {
        id: uniqueUiId(`lst_${stem}`, used),
        kind: "listbox",
        label: cleanLabel || "List",
        bind_widget: bindRef,
        options: opts,
        show_search: true,
        h: 168,
      };
    }
    if (k === "button") {
      return {
        id: uniqueUiId(`btn_${stem}`, used),
        kind: "button",
        label: cleanLabel || "Action",
        variant: "secondary",
        action: uniqueUiId(`act_${stem}`, new Set()),
        action_widget: bindRef,
      };
    }
    if (k === "hotkey") {
      return {
        id: uniqueUiId(`hk_${stem}`, used),
        kind: "hotkey",
        label: cleanLabel || "Hotkey",
        bind_widget: bindRef,
        default_value: w.text_value || "f8",
      };
    }
    if (k === "color") {
      return {
        id: uniqueUiId(`clr_${stem}`, used),
        kind: "color",
        label: cleanLabel || "Color",
        bind_widget: bindRef,
        default_value: w.color || "#F04B60FF",
      };
    }
    if (k === "input_text" || k === "multiline") {
      return {
        id: uniqueUiId(`inp_${stem}`, used),
        kind: "input",
        label: cleanLabel || "Input",
        bind_widget: bindRef,
        placeholder: cleanLabel || "Enter text...",
        default_value: w.text_value ?? "",
      };
    }
    if (k === "progress") {
      return {
        id: uniqueUiId(`bar_${stem}`, used),
        kind: "bar",
        label: cleanLabel || "Progress",
        bind_widget: bindRef,
        value: w.float_value ?? 0.5,
        min: 0,
        max: 1,
        show_value: true,
      };
    }
    if (k === "text" || k === "text_wrapped" || k === "colored_text") {
      const txt = cleanLabel || w.text_value || "";
      if (!txt) return null;
      return {
        id: uniqueUiId(`lbl_${stem}`, used),
        kind: "label",
        text: txt,
        bind_widget: bindRef,
        ...(k === "colored_text" && w.color ? { style: { color: w.color } } : {}),
      };
    }
    if (k === "separator_text") {
      return {
        id: uniqueUiId(`div_${stem}`, used),
        kind: "divider",
        ...(cleanLabel ? { label: cleanLabel } : {}),
      };
    }
    if (k === "separator") {
      return {
        id: uniqueUiId("div", used),
        kind: "divider",
      };
    }
    return null;
  }

  function convertParsedNodesToUiNodes(parsedNodes: ParsedNode[], owner: string, used: Set<string>): UiNode[] {
    const out: UiNode[] = [];
    for (const pn of parsedNodes) {
      if (pn.type === "leaf") {
        const n = widgetToBoundNode(pn.widget, owner, used);
        if (n) {
          if (pn.tooltip) n.tooltip = pn.tooltip;
          if (pn.nextWidth && pn.nextWidth > 0) n.w = Math.round(pn.nextWidth);
          out.push(n);
        }
      } else if (pn.type === "inline_row") {
        const children: UiNode[] = [];
        for (const item of pn.items) {
          const n = widgetToBoundNode(item.widget, owner, used);
          if (n) {
            if (item.tooltip) n.tooltip = item.tooltip;
            if (item.nextWidth && item.nextWidth > 0) n.w = Math.round(item.nextWidth);
            children.push(n);
          }
        }
        if (children.length === 1) {
          out.push(children[0]);
        } else if (children.length > 1) {
          out.push({
            id: uniqueUiId("row", used),
            kind: "row",
            spacing: 6,
            children,
          });
        }
      } else if (pn.type === "section" || pn.type === "tree") {
        const title = stripImGuiId(pn.widget.label).trim() || "Section";
        const children = convertParsedNodesToUiNodes(pn.children, owner, used);
        if (children.length > 0) {
          out.push({
            id: uniqueUiId(`sec_${title}`, used),
            kind: "section",
            title,
            collapsible: true,
            default_open: pn.defaultOpen,
            children,
          });
        }
      } else if (pn.type === "tab_bar") {
        const tabNodes: UiNode[] = [];
        for (const tab of pn.tabs) {
          const tTitle = stripImGuiId(tab.widget.label).trim() || "Tab";
          tabNodes.push({
            id: uniqueUiId(`tab_${tTitle}`, used),
            kind: "tab",
            title: tTitle,
            children: convertParsedNodesToUiNodes(tab.children, owner, used),
          });
        }
        if (tabNodes.length > 0) {
          const tid = uniqueUiId("tabs", used);
          out.push({
            id: tid,
            kind: "tabs",
            bind: `${tid}_active`,
            children: tabNodes,
          });
        }
      } else if (pn.type === "child") {
        const children = convertParsedNodesToUiNodes(pn.children, owner, used);
        if (children.length > 0) {
          out.push({
            id: uniqueUiId("scroll", used),
            kind: "scroll",
            max_height: Math.max(80, Math.round(pn.height || 160)),
            children,
          });
        }
      } else if (pn.type === "disabled") {
        out.push(...convertParsedNodesToUiNodes(pn.children, owner, used));
      } else if (pn.type === "form") {
        for (const row of pn.rows) {
          const kids = convertParsedNodesToUiNodes(row.children, owner, used);
          if (kids.length === 1 && row.label && !kids[0].label && !kids[0].text) {
            kids[0].label = row.label;
          }
          out.push(...kids);
        }
      } else if (pn.type === "table") {
        for (const tr of pn.rows) {
          const rowKids: UiNode[] = [];
          for (const cell of tr) {
            if (cell.children.length > 0) {
              rowKids.push(...convertParsedNodesToUiNodes(cell.children, owner, used));
            } else if (cell.text) {
              rowKids.push({ id: uniqueUiId("lbl", used), kind: "label", text: cell.text });
            }
          }
          if (rowKids.length === 1) out.push(rowKids[0]);
          else if (rowKids.length > 1) {
            out.push({ id: uniqueUiId("row", used), kind: "row", spacing: 6, children: rowKids });
          }
        }
      }
    }
    return out;
  }

  function addBoundModControl(row: ControlTreeRow, owner: string, at?: Place):void {
    if (!doc) return;
    const used = collectAllIds(doc);
    const node = widgetToBoundNode(row.widget, owner, used);
    if (!node) return;
    if(at) return addPart("bound",at,node);
    insertConfiguredNode(node, false);
  }

  function importActivePanelToSurface() {
    if (!doc || !selectedImportPanel) return;
    const panel = selectedImportPanel;
    const owner = panel.owner || modOwner;
    const panelTitle = stripImGuiId(panel.title).trim() || modName || owner || "Mod Panel";
    const parsedLayout = parsePanelLayout(panel.widgets);

    mutateDoc((d) => {
      const used = collectAllIds(d);
      const children = convertParsedNodesToUiNodes(parsedLayout, owner, used);
      const surf: UiSurface = {
        id: uniqueUiId(`panel_${panelTitle}`, used),
        kind: "window",
        title: panelTitle,
        anchor: "center",
        x: 0,
        y: 0,
        w: 440,
        h: 560,
        draggable: true,
        resizable: true,
        interactive: true,
        closable: true,
        show_title_bar: true,
        animation: { enter: "fade", duration_ms: 140 },
        children:
          children.length > 0
            ? children
            : [{ id: uniqueUiId("heading", used), kind: "heading", text: panelTitle, level: 2 }],
      };
      if (embedded) {
        d.surfaces[0].children.push(...surf.children);
        return;
      }
      d.surfaces.push(surf);
      activeSurfaceId = surf.id;
      selection = { kind: "surface", surfaceId: surf.id };
    });
    leftTab = "tree";
  }

  // ---------- Assets Tab Helpers ----------

  function recordAssetDim(relPath: string, img: HTMLImageElement) {
    if (img.naturalWidth > 0 && img.naturalHeight > 0) {
      assetDims = { ...assetDims, [relPath]: { w: img.naturalWidth, h: img.naturalHeight } };
    }
  }

  function formatBytes(bytes: number): string {
    if (bytes < 1024) return `${bytes} B`;
    if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
    return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  }

  function dropAssetAsImage(asset: UiAssetEntry, at?:Place) {
    if (!doc) return;
    const used = collectAllIds(doc);
    const dim = assetDims[asset.rel_path];
    const w = dim ? Math.min(320, Math.max(48, dim.w)) : 160;
    const h = dim && dim.w > 0 ? Math.min(240, Math.max(32, Math.round((w * dim.h) / dim.w))) : 96;
    const node: UiNode = {
      id: uniqueUiId(`img_${asset.name.replace(/\.[^.]+$/, "")}`, used),
      kind: "image",
      src: asset.rel_path,
      fit: "contain",
      image_fit: "contain",
      w,
      h,
    };
    if(at) return addPart("texture",at,node);
    insertConfiguredNode(node, false);
  }

  function dropAssetAsNineSliceCard(asset: UiAssetEntry) {
    if (!doc) return;
    const used = collectAllIds(doc);
    const node: UiNode = {
      id: uniqueUiId(`frame_${asset.name.replace(/\.[^.]+$/, "")}`, used),
      kind: "card",
      title: asset.name.replace(/\.[^.]+$/, ""),
      style: {
        nine_slice: {
          image: asset.rel_path,
          l: 12,
          t: 12,
          r: 12,
          b: 12,
          tint: "#FFFFFFFF",
        },
      },
      children: [],
    };
    insertConfiguredNode(node, false);
  }

  function applyAssetToSelection(asset: UiAssetEntry) {
    if (!doc) return;
    if (selection.kind === "node") {
      const sid = selection.surfaceId;
      const nid = selection.nodeId;
      mutateDoc((d) => {
        const s = findSurface(d, sid);
        const loc = s ? findNodeInSurface(s, nid) : null;
        if (!loc) return;
        if (loc.node.kind === "image") {
          loc.node.src = asset.rel_path;
        } else {
          if (!loc.node.style) loc.node.style = {};
          loc.node.style.nine_slice = {
            image: asset.rel_path,
            l: loc.node.style.nine_slice?.l ?? 12,
            t: loc.node.style.nine_slice?.t ?? 12,
            r: loc.node.style.nine_slice?.r ?? 12,
            b: loc.node.style.nine_slice?.b ?? 12,
            tint: loc.node.style.nine_slice?.tint ?? "#FFFFFFFF",
          };
        }
      });
    } else if (selection.kind === "surface") {
      const sid = selection.surfaceId;
      mutateDoc((d) => {
        const s = findSurface(d, sid);
        if (!s) return;
        if (!s.style) s.style = {};
        s.style.nine_slice = {
          image: asset.rel_path,
          l: s.style.nine_slice?.l ?? 12,
          t: s.style.nine_slice?.t ?? 12,
          r: s.style.nine_slice?.r ?? 12,
          b: s.style.nine_slice?.b ?? 12,
          tint: s.style.nine_slice?.tint ?? "#FFFFFFFF",
        };
      });
    } else {
      mutateDoc((d) => {
        d.theme.nine_slice = {
          image: asset.rel_path,
          l: d.theme.nine_slice?.l ?? 12,
          t: d.theme.nine_slice?.t ?? 12,
          r: d.theme.nine_slice?.r ?? 12,
          b: d.theme.nine_slice?.b ?? 12,
          tint: d.theme.nine_slice?.tint ?? "#FFFFFFFF",
        };
      });
    }
  }

  // ---------- Tree & Canvas Handlers ----------

  function handleDuplicateNode(surfaceId: string, nodeId: string) {
    if (!doc || (activeSurface && isLocked(activeSurface,nodeId))) return;
    const res = duplicateNode(doc, surfaceId, nodeId);
    const copy=res.newId ? findNodeInSurface(findSurface(res.doc,surfaceId)!,res.newId)?.node : undefined;
    if(copy?.style) { if(copy.x!==undefined)delete copy.style.pos_x; if(copy.y!==undefined)delete copy.style.pos_y; }
    emitDoc(res.doc);
    if (res.newId) selectIds(surfaceId,[res.newId]);
  }

  function handleDeleteNode(surfaceId: string, nodeId: string) {
    if (!doc) return;
    if(activeSurface && isLocked(activeSurface,nodeId))return;
    const next = deleteNode(doc, surfaceId, nodeId);
    emitDoc(next);
    selection = { kind: "surface", surfaceId };
  }

  function handleMoveNode(surfaceId: string, nodeId: string, dir: -1 | 1) {
    if (!doc) return;
    if(activeSurface && isLocked(activeSurface,nodeId))return;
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
      delete s.w_pct; delete s.h_pct;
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
      if (!n.style) n.style = {};
      n.style.pos_x = x;
      n.style.pos_y = y;
    });
    emitDoc(next, consumeDragRecord());
  }

  function handleResizeNode(surfaceId: string, nodeId: string, w: number, h: number) {
    if (!doc) return;
    const next = updateNode(doc, surfaceId, nodeId, (n) => {
      if (n.kind==="shape" && n.points?.length && n.w && n.h) {
        const sx=w/n.w, sy=h/n.h;
        n.points=n.points.map(p=>Array.isArray(p)?[p[0]*sx,p[1]*sy]:[p.x*sx,p.y*sy]);
      }
      n.w = w;
      n.h = h;
      if (n.style) {
        n.style.width = w;
        n.style.height = h;
      }
    });
    emitDoc(next, consumeDragRecord());
  }

  function locate(hit: PreviewHit) {
    const surf = doc && findSurface(doc,hit.parent);
    return surf ? findNodeInSurface(surf,hit.id) : null;
  }

  let alsoSelected = $state<string[]>([]);
  let measurements=$state.raw<Measurements|null>(null);
  let privateParts=$state<Part[]>(savedParts());
  let copyBuffer=$state<UiNode|null>(null);
  let savedStyle=$state<UiNode|null>(null);
  const selectedIds=$derived.by(()=>{
    if (selection.kind!=="node" || !activeSurface || activeSurface.id!==selection.surfaceId) return [];
    return [...new Set([selection.nodeId,...alsoSelected])].filter(id=>!!findNodeInSurface(activeSurface!,id));
  });
  const primary=$derived(activeSurface && selectedIds.length ? findNodeInSurface(activeSurface, selectedIds[0]) : null);
  const locked=$derived(!!primary && isLocked(primary.surface,primary.node.id));
  const allFree=$derived(!!activeSurface && activeSurface.children.every(n=>n.floating));
  function selectIds(surfaceId:string,ids:string[]) {
    const [id,...others]=ids;
    handleSelect(id ? {kind:"node",surfaceId,nodeId:id} : {kind:"surface",surfaceId});
    alsoSelected=others;
  }
  function selectLayer(surfaceId:string, id:string, add=false) {
    if (add && surfaceId===activeSurface?.id) {
      selectIds(surfaceId,selectedIds.includes(id) ? selectedIds.filter(i=>i!==id):[id,...selectedIds]);
    } else selectIds(surfaceId,[id]);
  }
  function rangeLayers(hits:PreviewHit[],add:boolean) {
    const sid=hits.at(-1)?.parent ?? activeSurface?.id;
    if (!sid) return;
    const ids=hits.filter(h=>h.parent===sid).map(h=>h.id);
    selectIds(sid,[...new Set([...(add && activeSurface?.id===sid?selectedIds:[]), ...ids])]);
  }
  function selectHit(h:PreviewHit, add=false) {
    if (h.kind==="surface") handleSelect({kind:"surface",surfaceId:h.id});
    if (h.kind==="node" || h.kind==="group") selectLayer(h.parent,h.id,add);
  }
  function canSelect(hit:PreviewHit) {
    if (hit.kind==="window") return !!onHubGeometry;
    if (hit.kind==="surface") return !embedded;
    const s=doc&&findSurface(doc,hit.parent);
    return !!s && !isLocked(s,hit.id);
  }
  function adjustable(hit:PreviewHit) {
    return canSelect(hit) && (hit.kind==="surface" || locate(hit)?.node.kind!=="tab");
  }
  function adjustItem(hit:PreviewHit,resize:boolean,dx:number,dy:number,scale:number,edge?:string) {
    if(hit.kind==="window") {onHubGeometry?.(hit,resize,dx,dy,scale,edge); return;}
    if(!doc||!adjustable(hit))return;
    emitDoc(transform(doc,hit,selectedIds,resize,dx,dy,scale,edge));
  }
  function fail(msg:string) {pushStatus={ok:false,msg};}
  function reorder(from:string,to:string,how:"above"|"inside"|"below") {
    if(!doc||!activeSurface||from===to||isLocked(activeSurface,from)||isLocked(activeSurface,to))return;
    const next=cloneDoc(doc), s=findSurface(next,activeSurface.id)!;
    const src=findNodeInSurface(s,from);
    if(!src || isDescendantOf(src.node,to))return;
    src.list.splice(src.index,1);
    const dst=findNodeInSurface(s,to);
    if(!dst)return;
    const parent=how==="inside"?dst.node:dst.parent;
    if((parent?.kind==="tabs")!==(src.node.kind==="tab"))return fail("Move tabs into a tab group and controls into a tab.");
    if(how==="inside"&&!isContainerNode(dst.node))return;
    if(parent!==src.parent){
      const base=measurements&&layerRect(measurements,s.id,parent?.id??"");
      const prev=measurements&&layerRect(measurements,s.id,from);
      if((!parent||parent.kind==="stack") && base && prev && measurements) {
        placeLayer(src.node,Math.round((prev[0]-base[0])/measurements.scale),
          Math.round((prev[1]-base[1])/measurements.scale),!parent);
        src.node.w ??= Math.round(prev[2]/measurements.scale);
      } else {
        delete src.node.floating;
        delete src.node.offset_x; delete src.node.offset_y;
      }
    }
    if(how==="inside")(dst.node.children??=[]).push(src.node);
    else dst.list.splice(dst.index+(how==="below"?1:0),0,src.node);
    emitDoc(next); selectIds(s.id,[from]);
  }
  function commitParts(next:Part[]) {
    try {storeParts(next); privateParts=next;}
    catch {fail("The local component library is full. Remove a saved part and retry.");}
  }
  function layerAction(id:string,type:LayerAction,name?:string) {
    if(!doc||!activeSurface)return;
    const sid=activeSurface.id, next=cloneDoc(doc), s=findSurface(next,sid)!;
    const loc=findNodeInSurface(s,id);
    if(!loc||(type!=="lock"&&isLocked(s,id)))return;
    const n=loc.node;
    if(type==="rename"){
      if(name)n.layer_name=name;else delete n.layer_name;
    } else if(type==="lock"){
      if(n.locked)delete n.locked;else n.locked=true;
    } else if(type==="show"){
      if(n.hidden)delete n.hidden;else n.hidden=true;
    } else if(type==="save"){
      if(n.kind==="tab")return fail("Save the complete tab group instead.");
      const title=layerTitle(n);
      commitParts([{title,group:"Saved",key:"local-"+crypto.randomUUID(),owner:modOwner||"_",node:n},...privateParts]);
      leftTab="palette";paletteFilter="";paletteCategory="All";
      return;
    } else if(type==="copy")return handleDuplicateNode(sid,id);
    else if(type==="delete")return handleDeleteNode(sid,id);
    else {
      const i=type==="top"?loc.list.length-1:type==="bottom"?0:loc.index+(type==="up"?-1:1);
      if(i<0||i>=loc.list.length)return;
      loc.list.splice(loc.index,1);
      loc.list.splice(i,0,n);
    }
    emitDoc(next);
  }
  function deleteSelection(){
    if(!doc||!activeSurface)return;
    const next=cloneDoc(doc),s=findSurface(next,activeSurface.id)!;
    const entries=topLayers(s,selectedIds);
    if(!entries.length)return;
    for(const entry of entries.reverse())entry.list.splice(entry.index,1);
    selectIds(s.id,[]);emitDoc(next);
  }
  function arrange(op:Axis|"group"|"ungroup"|"free"){
    if(!doc||!activeSurface||!measurements)return;
    const next=cloneDoc(doc), s=findSurface(next,activeSurface.id)!;
    if(op==="free"){
      if(!freeLayout(s,measurements))return fail("Show and unlock the top-level layers before switching to free layout.");
    } else if(op==="group"){
      const id=groupLayers(next,s.id,selectedIds,measurements);
      if(!id)return fail("Choose visible siblings on the surface or in a free group.");
      selectIds(s.id,[id]);
    } else if(op==="ungroup"){
      const ids=ungroup(s,selectedIds[0]);
      if(!ids.length)return fail("Ungroup a free group on the canvas or in another free group.");
      selectIds(s.id,ids);
    } else alignLayers(s,selectedIds,op,measurements);
    emitDoc(next);
  }
  function stylePaste(){
    if(!doc||!activeSurface||!savedStyle)return;
    const next=cloneDoc(doc),s=findSurface(next,activeSurface.id)!;
    for (const {node} of topLayers(s,selectedIds)){
      applyAppearance(node,savedStyle);
    }
    emitDoc(next);
  }
  function drawPath(path:VectorPath) {
    if(!doc||!path.points.length)return;
    const next=cloneDoc(doc),surface=findSurface(next,path.surface);
    if(!surface)return;
    const loc=path.id?findNodeInSurface(surface,path.id):null;
    if(path.id && (!loc || isLocked(surface,path.id)))return;
    const fill=path.kind==="polygon";
    const n:UiNode=loc?.node??{
      id:uniqueUiId(path.kind,collectAllIds(doc)),kind:"shape",filled:fill,
      stroke:doc.theme.accent,stroke_width:2,fill:doc.theme.accent.slice(0,7)+"40",
    };
    const fit=fitPath(path.points,n.stroke_width??2);
    n.shape_kind=path.kind;
    n.points=fit.points;
    delete n.sides;
    if(!fill)n.filled=false;
    n.w=fit.w;n.h=fit.h;
    if(loc)translate(loc,fit.x,fit.y);
    else {
      placeLayer(n,fit.x,fit.y,true);
      surface.children.push(n);
    }
    emitDoc(next);selectIds(surface.id,[n.id]);leftTab="tree";
  }
  function addPart(key:string,at?:Place,prepared?:UiNode):void {
    if(!doc)return;
    if(at && key.startsWith("asset:")) {
      const file=assets.find(a=>a.rel_path===key.slice(6));
      if(file)dropAssetAsImage(file,at);
      return;
    }
    if(at && key.startsWith("bind:")) {
      for(const group of groupedModControls) {
        const row=group.rows.find(r=>r.ref===key.slice(5));
        if(row)return addBoundModControl(row,group.owner,at);
      }
      return;
    }
    if(at && key.startsWith("layer:") && activeSurface && measurements) {
      const id=key.slice(6),sid=activeSurface.id,m=measurements;
      if(at.surface!==sid || isLocked(activeSurface,id))return fail("Drop onto the same unlocked surface.");
      const box=layerRect(m,sid,id),base=layerRect(m,sid,"");
      if(!box||!base)return fail("Show this layer first.");
      const dx=at.x-(box[0]-base[0]+box[2]/2)/m.scale,dy=at.y-(box[1]-base[1]+box[3]/2)/m.scale;
      const round=(n:number)=>snapToGrid?Math.round(n/4)*4:Math.round(n);
      const next=cloneDoc(doc),s=findSurface(next,sid)!;
      const ids=selectedIds.includes(id)?selectedIds:[id];
      for(const loc of topLayers(s,ids))translate(loc,round(dx),round(dy));
      emitDoc(next);selectIds(sid,ids);return;
    }
    const part=[...privateParts,...library].find(p=>p.key===key);
    const entry=allPaletteEntries.find(e=>e.key===key);
    const used=collectAllIds(doc);
    if(!prepared && !part && !entry && !(key==="paste"&&copyBuffer))return;
    const n=prepared??(part?instantiate(part,used,modOwner):entry?createDefaultNode(entry.kind,used):cloneNodeWithFreshIds(copyBuffer!,used));
    entry?.configure?.(n);
    if(n.kind==="tab"||(!at&&!part&&key!=="paste"&&!allFree))return insertConfiguredNode(n);
    const m=measurements;
    if(!m)return insertConfiguredNode(n);
    const next=cloneDoc(doc);
    const w=n.w??(n.kind==="ring"?2*((n.radius??48)+(n.thickness??6)+2):n.kind==="toggle"?180:200);
    const h=n.h??(n.kind==="ring"?w:n.kind==="stack"||n.kind==="card"?120:n.kind==="slider"?44:32);
    n.w??=w;
    const s=findSurface(next,at?.surface??activeSurface?.id??"");
    const round=(n:number)=>snapToGrid?Math.round(n/4)*4:Math.round(n);
    if(!s && at && !embedded){
      const id=uniqueUiId("panel",used);
      placeLayer(n,12,12,true);
      next.surfaces.push({id,title:layerTitle(n),kind:"card",anchor:"top_left",
        x:round(at.x-w/2-12),y:round(at.y-h/2-12),w:w+48,h:h+48,
        interactive:true,draggable:true,resizable:true,closable:false,show_title_bar:false,
        animation:{enter:"none",duration_ms:0},style:{padding:12},children:[n]});
      emitDoc(next);selectIds(id,[n.id]);return;
    }
    if(!s)return;
    const b=layerRect(m,s.id,"");
    const cw=(b?.[2]??s.w*m.scale)/m.scale;
    const ch=(b?.[3]??s.h*m.scale)/m.scale;
    const jitter=(s.children.length%6)*8;
    const x=round((at?.x??(cw/2+jitter))-w/2),y=round((at?.y??(ch/2+jitter))-h/2);
    placeLayer(n,Math.max(0,Math.min(x,Math.floor(cw-w))),Math.max(0,Math.min(y,Math.floor(ch-h))),true);
    s.children.push(n);
    emitDoc(next);
    selectIds(s.id,[n.id]);
  }
  let toolsMenu=$state<HTMLDivElement>();
  function showTools(b:HTMLButtonElement) {
    const rect=b.getBoundingClientRect();
    if(!toolsMenu)return;
    const factor=layoutScale(b,rect);
    toolsMenu.style.left=Math.max(8,Math.min(window.innerWidth/factor-226,rect.x/factor))+"px";
    toolsMenu.style.top=Math.max(8,Math.min(window.innerHeight/factor-440,rect.bottom/factor+5))+"px";
    toolsMenu.showPopover();
  }
  const ops:[Axis,string][]=[
    ["left","Align left"],["hcenter","Center horizontally"],["right","Align right"],
    ["top","Align top"],["vcenter","Center vertically"],["bottom","Align bottom"],
    ["spaceX","Distribute horizontally"],["spaceY","Distribute vertically"]
  ];

  function nativeRequest(params:PreviewFrame) {
    const visibility: Record<string,boolean> = {};
    for (const surf of doc?.surfaces ?? []) {
      if (hiddenSurfaceIds[surf.id]) visibility[surf.id] = false;
      else if (mode === "design" && surf.id === activeSurface?.id) visibility[surf.id] = true;
    }
    return onRequestEngineSnap({...params,design:{...params.design,visibility,
      ...(mode === "preview" && Object.keys(previewOverrides).length ? {state:{...doc?.state,...previewOverrides}} : {})}});
  }

  function handlePreviewStateChange(key: string, value: unknown) {
    previewOverrides = { ...previewOverrides, [key]: value };
  }

  function handlePreviewAction(surfaceId: string, nodeId: string, action: string, detail?: string) {
    const stamp = new Date().toLocaleTimeString([], { hour12: false, hour: "2-digit", minute: "2-digit", second: "2-digit" });
    const entry = `[${stamp}] ${surfaceId}.${nodeId} -> ${action}${detail ? ` (${detail})` : ""}`;
    eventLog = [entry, ...eventLog.slice(0, 14)];
  }

  function resetPreviewState() {
    if (!doc) return;
    previewOverrides = {};
    ++testEpoch;
    eventLog = [];
  }

  function chooseDesign(json:string) {
    const next = parseUiDocument(json).doc;
    if (!next?.surfaces.length) return;
    history = pushUiHistory(history, json);
    lastEmitted = json;
    onChange(json);
    mode="design";
    hiddenSurfaceIds={};
    leftTab=next.surfaces[0].children.length?"tree":"palette";
    resetPreviewState();
    handleSelect({kind:"surface",surfaceId:next.surfaces[0].id});
  }

  function resetToStarterDocument() {
    const starter = createStarterUiDocument(modOwner || "custom_ui_mod", modName || "Mod Menu", "cdal_dark");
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
      const res = await onPushLive(uiJson, {...doc.state,...previewOverrides}, targetSurf);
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
    if ((e.target as HTMLElement|null)?.closest("input,textarea,select,[contenteditable]")||e.defaultPrevented) return;
    const k=e.key.toLowerCase(), ctrl=e.ctrlKey||e.metaKey;
    if(ctrl&&(k==="z"||k==="y")) {
      e.preventDefault(); if(k==="y"||e.shiftKey)doRedo();else doUndo(); return;
    }
    if(mode!=="design"||!activeSurface)return;
    if(ctrl&&k==="a") {
      e.preventDefault();selectIds(activeSurface.id,activeSurface.children.filter(n=>!n.locked&&!n.hidden).map(n=>n.id));
    } else if(ctrl&&k==="v"&&(copyBuffer||savedStyle)) {
      e.preventDefault();if(e.shiftKey)stylePaste();else addPart("paste");
    } else if(primary&&!locked){
      if(ctrl&&k==="d"){e.preventDefault();layerAction(primary.node.id,"copy");}
      else if(ctrl&&k==="c"){
        e.preventDefault();
        if(e.shiftKey)savedStyle=cloneDoc(primary.node);
        else copyBuffer=cloneDoc(primary.node);
      } else if(ctrl&&k==="g"){
        e.preventDefault();arrange(e.shiftKey?"ungroup":"group");
      } else if(k==="delete"||k==="backspace"){
        e.preventDefault();deleteSelection();
      } else if(k==="["||k==="]"){
        e.preventDefault();layerAction(primary.node.id,k==="["?"bottom":"top");
      }
    }
  }

  function widgetKindTag(kind: string): string {
    const map: Record<string, string> = {
      button: "BTN",
      checkbox: "CHK",
      slider: "SLD",
      drag_float: "DRG",
      combo: "CMB",
      listbox: "LST",
      input_text: "INP",
      multiline: "TXT",
      hotkey: "KEY",
      color: "CLR",
      progress: "PRG",
      text: "LBL",
      text_wrapped: "WRP",
      colored_text: "COL",
      separator_text: "HDR",
    };
    return map[kind] ?? kind.slice(0, 3).toUpperCase();
  }

</script>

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
        {#if !embedded}
          <UiNewDesign owner={modOwner} name={modName} panels={modPanels} {original} choose={chooseDesign}/>
          <div class="uib-divider-v"></div>
        {/if}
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
          aria-label="Theme" value={activePalette(doc.theme)}
          onchange={(e) => handlePresetChange((e.currentTarget as HTMLSelectElement).value)}
        >
          {#if !activePalette(doc.theme)}<option value="" disabled>Custom colors</option>{/if}
          {#each UI_THEME_PRESETS as p}
            <option value={p.id}>{p.name}</option>
          {/each}
        </select>

        <div class="uib-divider-v"></div>

        <button type="button" class="small" disabled={(hubHistory?.undo??history.past.length) === 0} title="Undo (Ctrl+Z)" aria-label="Undo" onclick={doUndo}>
          <Icon name="undo" size={14}/>
        </button>
        <button type="button" class="small" disabled={(hubHistory?.redo??history.future.length) === 0} title="Redo (Ctrl+Y)" aria-label="Redo" onclick={doRedo}>
          <Icon name="redo" size={14}/>
        </button>

        <div class="uib-divider-v"></div>

        {#if embedded}
          <span class="muted">First tab in Mods · Saved with skin</span>
        {:else}
        <label class="uib-replace-chk" title="Suppress this mod's default BSX ImGui menu while this Custom UI is active">
          <input
            type="checkbox"
            checked={Boolean(doc.replace_default_ui)}
            onchange={(e) =>
              mutateDoc((d) => {
                const v = (e.currentTarget as HTMLInputElement).checked;
                if (v) d.replace_default_ui = true;
                else delete d.replace_default_ui;
              })}
          />
          <span>Replace menu</span>
        </label>
        {/if}
      </div>

      <div class="uib-tb-group">
        <div class="seg">
          <button type="button" class:on={mode === "design"} onclick={() => (mode = "design")}><Icon name="select" size={13}/>Design</button>
          <button type="button" class:on={mode === "preview"} onclick={() => { if (mode !== "preview") resetPreviewState(); mode = "preview"; }}><Icon name="play" size={13}/>Preview</button>
        </div>

        {#if sketch}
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
        {/if}

        {#if mode === "design"}
          <button type="button" class="small" class:tb-on={showGrid} onclick={() => (showGrid = !showGrid)} title="Show grid" aria-label="Grid"><Icon name="grid" size={14}/></button>
          <button type="button" class="small" class:tb-on={snapToGrid} onclick={() => (snapToGrid = !snapToGrid)} title="Snap to nearby edges and the grid. Hold Alt to bypass." aria-label="Snap"><Icon name="snap" size={14}/>Snap</button>
          <button type="button" class="small" class:tb-on={showAnchorGuides} onclick={() => (showAnchorGuides = !showAnchorGuides)} title="Show the display center" aria-label="Anchors"><Icon name="target" size={14}/></button>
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
          <span>Code</span>
        </button>

        {#if onPushLive}
          <button
            type="button"
            class="small"
            disabled={!liveConnected || pushing}
            title={liveConnected
              ? `Push ${doc.id} live to running game${scriptFolder ? ` (${scriptFolder})` : ""}`
              : "Connect to running game ([Lua] DevMode=1) to push live preview"}
            onclick={() => void pushLiveToGame()}
          >
            <Icon name="play" size={12} />
            <span>{pushing ? "Pushing..." : "Push Live"}</span>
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
    <div class="uib-body" use:pointerTransfers={reorder}>
      <!-- LEFT SIDEBAR -->
      <aside class="uib-left">
        {#if embedded && activeSurface}
          <div class="uib-sec-block">
            <label class="uib-sec-head">Tab name
              <input style="width:60%" maxlength="48" value={activeSurface.title}
                oninput={(e)=>mutateDoc(d=>d.surfaces[0].title=e.currentTarget.value)}/>
            </label>
          </div>
        {:else}
        <div class="uib-sec-block">
          <div class="uib-sec-head">
            <span>Surfaces · {doc.surfaces.length}</span>
            <button type="button" class="small" title="Add blank window surface" aria-label="Add surface" onclick={addBlankSurface}><Icon name="plus" size={15}/></button>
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
                  <Icon size={14} name="layout"/>
                  <span class="surf-row-name">{s.title || s.id}</span>
                </button>
                <div class="tree-row-acts">
                  <button type="button" class="t-act" title={isHidden ? "Show in stage" : "Hide in stage"} onclick={() => toggleSurfaceVisibility(s.id)}><Icon size={13} name={isHidden?"eyeOff":"eye"}/></button>
                  <button type="button" class="t-act" title="Duplicate surface" onclick={() => duplicateSurface(s.id)}><Icon name="copy" size={13}/></button>
                  {#if doc.surfaces.length > 1}
                    <button type="button" class="t-act del" title="Delete surface" onclick={() => removeSurface(s.id)}><Icon name="x" size={13}/></button>
                  {/if}
                </div>
              </div>
            {/each}
          </div>
        </div>

        {/if}
        <div class="uib-left-tabs">
          <button type="button" class="uib-ltab" class:on={leftTab === "tree"} onclick={() => (leftTab = "tree")}>Layers</button>
          <button type="button" class="uib-ltab" class:on={leftTab === "palette"} onclick={() => (leftTab = "palette")}>Insert</button>
          <button type="button" class="uib-ltab" class:on={leftTab === "mod_controls"} onclick={() => (leftTab = "mod_controls")}>
            Mod{#if totalBindableControls > 0}<span class="mc-dot" title={`${totalBindableControls} bindings`}></span>{/if}
          </button>
          <button type="button" class="uib-ltab" class:on={leftTab === "assets"} onclick={() => (leftTab = "assets")}>
            Assets
          </button>
          {#if !embedded}<button type="button" class="uib-ltab" class:on={leftTab === "templates"} onclick={() => (leftTab = "templates")}>Pages</button>{/if}
        </div>

        {#if leftTab === "palette"}
            <div class="pal-controls">
              <input
                type="text"
                class="pal-search"
                placeholder="Search components" aria-label="Search components"
                value={paletteFilter}
                oninput={(e) => (paletteFilter = (e.currentTarget as HTMLInputElement).value)}
              />
              <div class="pal-cats">
                {#each categories as cat}
                  <button
                    type="button"
                    class="pal-cat-btn"
                    class:on={paletteCategory === cat}
                    onclick={() => (paletteCategory = cat)}
                  aria-pressed={paletteCategory===cat}>{cat}</button>
                {/each}
              </div>
            </div>
        {/if}
        <div class="uib-left-scroll" class:layers={leftTab==="tree"}>
          {#if leftTab === "tree"}
            {#if activeSurface}
              {#if activeSurface.children.length === 0}
                <div class="left-empty">Choose Insert or drag a control here from the library.</div>
              {:else}
                <UiLayerList nodes={activeSurface.children} selected={selectedIds}
                  select={(id,add)=>selectLayer(activeSurface!.id,id,add)} action={layerAction}/>
                <div class="layer-hint">Shift-click to select several layers. Double-click a name to rename it.</div>
              {/if}
            {:else}
              <div class="left-empty">Add a surface or import a mod panel to start building.</div>
            {/if}

          {:else if leftTab === "palette"}
            <UiParts theme={doc.theme} parts={privateParts} query={paletteFilter} add={addPart} category={paletteCategory}
              remove={key=>commitParts(privateParts.filter(p=>p.key!==key))}/>
            {#if filteredPalette.length}<div class="primitives">Base elements</div>{/if}
            <div class="pal-grid">
              {#each filteredPalette as item (item.key)}
                <button
                  type="button"
                  class="pal-item"
                  title={`${item.label}: ${item.description}`}
                  data-transfer={item.key} data-caption={item.label}
                  onclick={() => addPart(item.key)}
                >
                  <Icon name={({chart:"chart",shape:"square",icon:"star",slider:"slider",ring:"dial",heading:"text",label:"text",toggle:"switch",checkbox:"check",button:"action",image:"image",stack:"layers",grid:"grid",divider:"horizontal"} as Record<string,string>)[item.kind]??"layout"} size={14} stroke={1.6}/>
                  <span class="pal-name">{item.label}</span>
                </button>
              {/each}
            </div>

          {:else if leftTab === "mod_controls"}
            <div class="mc-top-box">
              {#if modPanels.length > 0}
                {#if modPanels.length > 1}
                  <select
                    class="mc-panel-sel"
                    value={String(selectedImportPanel?.panel_id ?? "")}
                    onchange={(e) => (importPanelId = Number((e.currentTarget as HTMLSelectElement).value))}
                  >
                    {#each modPanels as p (p.panel_id)}
                      <option value={String(p.panel_id)}>{stripImGuiId(p.title) || `Panel ${p.panel_id}`}</option>
                    {/each}
                  </select>
                {/if}
                <button
                  type="button"
                  class="primary small mc-import-btn"
                  onclick={importActivePanelToSurface}
                >
                  {embedded ? "Append panel controls" : "Import Active Panel into Custom UI"}
                </button>
                <div class="mc-hint">
                  Scaffolds a full editable panel pre-bound to {modName || modOwner || "this mod"}'s live controls, or click + below to drop individual bound controls.
                </div>
              {:else}
                <div class="mc-hint">
                  No inspected BSX UI panels available for this mod yet. Switch to Mod Menu and refresh to inspect its live/offline controls.
                </div>
              {/if}
            </div>

            {#if modPanels.length > 0}
              <input
                type="text"
                class="pal-search"
                placeholder="Search mod controls..."
                value={modControlFilter}
                oninput={(e) => (modControlFilter = (e.currentTarget as HTMLInputElement).value)}
              />

              {#if groupedModControls.length === 0}
                <div class="left-empty">No mod controls match "{modControlFilter}".</div>
              {:else}
                {#each groupedModControls as grp (grp.panelId)}
                  <div class="mc-panel-hdr">
                    <span>{grp.panelTitle}</span>
                    <span class="mono">{grp.rows.length}</span>
                  </div>
                  {#each grp.rows as row, ri (row.widget.key + "_" + ri)}
                    {@const prevSec = ri > 0 ? grp.rows[ri - 1].sectionTitle : ""}
                    {@const isBound = boundWidgetRefs.has(row.ref)}
                    {#if row.sectionTitle && row.sectionTitle !== prevSec}
                      <div class="mc-sec-lbl">{row.sectionTitle}</div>
                    {/if}
                    <div class="mc-row" class:bound={isBound} data-transfer={"bind:"+row.ref} data-caption={row.displayLabel}>
                      <span class="tree-tag mono">{widgetKindTag(row.widget.kind_name)}</span>
                      <span class="mc-lbl" title={row.ref}>{row.displayLabel}</span>
                      <button
                        type="button"
                        class="mc-add-btn"
                        title={`Add bound ${row.widget.kind_name} (${row.ref})`}
                        onclick={() => addBoundModControl(row, grp.owner)}
                      >
                        +
                      </button>
                    </div>
                  {/each}
                {/each}
              {/if}
            {/if}

          {:else if leftTab === "assets"}
            {#if onSaveProject && !onImportAsset}
              <div class="left-empty">
                <p>Save your design in a folder to import textures. Images go in its <code>assets/</code> folder.</p>
                <button type="button" class="primary small" onclick={()=>void onSaveProject?.()}>
                  <Icon name="folder" size={14}/>Save to folder…
                </button>
              </div>
            {:else}
              <div class="ast-top">
                <button
                  type="button"
                  class="primary small ast-imp-btn"
                  disabled={!onImportAsset || assetsBusy}
                  onclick={() => void onImportAsset?.()}
                >
                  <Icon name="plus" size={12} />
                  <span>{assetsBusy ? "Importing..." : "Import Texture..."}</span>
                </button>
                {#if onRefreshAssets}
                  <button type="button" class="small" disabled={assetsBusy} title="Refresh textures" onclick={() => void onRefreshAssets?.()}>
                    <Icon name="refresh" size={12} />
                  </button>
                {/if}
              </div>

              {#if assets.length === 0}
                <div class="left-empty">
                  No textures in <code>assets/</code> yet. Import PNG, JPG, BMP, or WebP images to place on canvas or use as 9-slice frames.
                </div>
              {:else}
                <div class="ast-grid">
                  {#each assets as asset (asset.rel_path)}
                    {@const dim = assetDims[asset.rel_path]}
                    <div class="ast-card">
                      <div class="ast-thumb-wrap" data-transfer={"asset:"+asset.rel_path} data-caption={asset.name}>
                        <img
                          class="ast-thumb" draggable="false"
                          src={asset.data_url}
                          alt={asset.name}
                          onload={(e) => recordAssetDim(asset.rel_path, e.currentTarget as HTMLImageElement)}
                        />
                        {#if onDeleteAsset}
                          <button
                            type="button"
                            class="ast-del" data-stop-drag
                            title="Delete texture"
                            onclick={() => void onDeleteAsset?.(asset.rel_path)}
                          >
                            <Icon name="x" size={11} />
                          </button>
                        {/if}
                      </div>
                      <div class="ast-name" title={asset.rel_path}>{asset.name}</div>
                      <div class="ast-meta mono">
                        {dim ? `${dim.w}x${dim.h} · ` : ""}{formatBytes(asset.size_bytes)}
                      </div>
                      <div class="ast-acts">
                        <button type="button" class="ast-act" title="Insert as Image node" onclick={() => dropAssetAsImage(asset)}>+Img</button>
                        <button type="button" class="ast-act" title="Insert as 9-Slice Card" onclick={() => dropAssetAsNineSliceCard(asset)}>+9S</button>
                        <button type="button" class="ast-act" title="Apply to selected node/surface" onclick={() => applyAssetToSelection(asset)}>Use</button>
                      </div>
                    </div>
                  {/each}
                </div>
              {/if}
            {/if}

          {:else if leftTab === "templates"}
            <div class="tpl-list">
              <div class="tpl-note">Add a surface with its own local controls. Matching mod controls stay linked.</div>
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
        {#snippet actions()}
        {#if mode==="design"&&activeSurface}
          <div class="arrange" role="toolbar" aria-label="Layer actions">
            {#if primary}
              <button class="layer-link" title="Show layers" onclick={()=>leftTab="tree"}><Icon name="layers" size={14}/><span>{selectedIds.length>1 ? `${selectedIds.length} selected` : layerTitle(primary.node)}</span></button>
              {#if !locked}
                {#snippet commands(compact:boolean)}
                <span class="sep"></span>
                {#each ops as [key,title]}
                  <button disabled={!measurements||(key.startsWith("space")&&selectedIds.length<3)} {title} aria-label={title} onclick={()=>{if(compact)toolsMenu?.hidePopover();arrange(key)}}><Icon name={key} size={15}/>{#if compact}{title}{/if}</button>
                {/each}
                <span class="sep"></span>
                {#if selectedIds.length>1}
                  <button title="Group layers (Ctrl+G)" onclick={()=>{if(compact)toolsMenu?.hidePopover();arrange("group")}}><Icon name="group" size={14}/>Group</button>
                {:else}
                  {#if primary.node.kind==="stack" && (primary.node.floating||primary.parent?.kind==="stack")}
                    <button title="Ungroup (Ctrl+Shift+G)" onclick={()=>{if(compact)toolsMenu?.hidePopover();arrange("ungroup")}}>Ungroup</button>
                  {/if}
                  <button title="Send to back" aria-label="Send to back" onclick={()=>{if(compact)toolsMenu?.hidePopover();layerAction(selectedIds[0],"bottom")}}><Icon name="up" size={14}/>{#if compact}Send to back{/if}</button>
                  <button title="Bring to front" aria-label="Bring to front" onclick={()=>{if(compact)toolsMenu?.hidePopover();layerAction(selectedIds[0],"top")}}><Icon name="down" size={14}/>{#if compact}Bring to front{/if}</button>
                  <button title="Duplicate (Ctrl+D)" aria-label="Duplicate layer" onclick={()=>{if(compact)toolsMenu?.hidePopover();layerAction(selectedIds[0],"copy")}}><Icon name="copy" size={14}/>{#if compact}Duplicate{/if}</button>
                  <button title="Save to your component library" onclick={()=>{if(compact)toolsMenu?.hidePopover();layerAction(selectedIds[0],"save")}}><Icon name="plusBox" size={14}/>Save part</button>
                {/if}
                <button title="Delete selected layers" aria-label="Delete selection" onclick={deleteSelection}><Icon name="trash" size={14}/>{#if compact}Delete{/if}</button>
                {/snippet}
                <div class="wide-tools">{@render commands(false)}</div>
                <button type="button" class="more-tools" aria-haspopup="true" onclick={e=>showTools(e.currentTarget)}><Icon name="settings" size={14}/>Arrange</button>
                <div popover="auto" bind:this={toolsMenu} class="tools-menu">
                  {@render commands(true)}
                </div>
              {:else}
                <span>Locked</span>
              {/if}
            {:else}
              <button class="insert" onclick={()=>leftTab="palette"}><Icon name="plus" size={14}/>Insert</button>
              <span class="sep"></span>
              <button title="Add a text layer" onclick={()=>addPart("kind:label")}><Icon name="text" size={14}/>Text</button>
              <button title="Add a rectangle" onclick={()=>addPart("box")}><Icon name="square" size={14}/>Panel</button>
              <button title="Add a button" onclick={()=>addPart("kind:button")}><Icon name="action" size={14}/>Button</button>
              <button title="Add a slider" onclick={()=>addPart("fine")}><Icon name="slider" size={14}/>Slider</button>
              <button class="quick-toggle" title="Add a switch" onclick={()=>addPart("switch")}><Icon name="switch" size={14}/>Switch</button>
              {#if !allFree}
                <span class="sep"></span>
                <button disabled={!measurements} title="Convert measured top-level positions to independently placed layers" onclick={()=>arrange("free")}>Make free layout</button>
              {/if}
            {/if}
          </div>
        {/if}
        {/snippet}
        {#if !sketch}
          <OverlayCanvas {actions} custom {embedded} {solo} test={mode==="preview"} grid={showGrid} snap={snapToGrid} guides={showAnchorGuides}
            context={JSON.stringify([modOwner,doc.id,testEpoch])}
            revision={JSON.stringify([text,hubRevision,hiddenSurfaceIds,mode,activeSurface?.id,modPanels,previewState,assets.map(a=>a.rel_path)])}
            request={nativeRequest}
            selected={h=>selection.kind==="surface" ? h.kind==="surface" && h.id===selection.surfaceId :
              selection.kind==="node" && selection.surfaceId===h.parent && selectedIds.includes(h.id)}
            select={selectHit} canPick={canSelect} onRange={rangeLayers} onMeasure={m=>measurements=m}
            drawPath={drawPath} drawingSurface={activeSurface?.id}
            vectorNode={selectedIds.length===1 && !locked ? primary?.node : undefined}
            onDropPart={addPart} movable={adjustable}
            resizable={h=>adjustable(h) && (h.kind==="window" || h.kind==="surface" || ["chart","icon","card","stack","button","image","ring","shape","slider","xy_pad","listbox","scroll","label","heading","toggle","checkbox","radial_menu","bar","divider"].includes(locate(h)?.node.kind ?? ""))}
            proportional={h=>{const n=locate(h)?.node;return !!n && (n.kind==="icon" || n.kind==="ring" || n.kind==="radial_menu" ||
              n.kind==="shape" && ["arc","circle","glow_ring","crosshair"].includes(n.shape_kind??""));}}
            edit={adjustItem} onFallback={()=>sketch=true} onState={s=>observed=s}
          />
        {:else}
        <button onclick={()=>sketch=false}>Sketch only · Return to native preview</button>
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
          {assetUrls}
          {modPanels}
          {modOwner}
          lastEventLog={eventLog[0] ?? ""}
          onSelect={handleSelect}
          onDragStart={handleDragStart}
          onMoveSurface={handleMoveSurface}
          onResizeSurface={handleResizeSurface}
          onMoveStackNode={handleMoveStackNode}
          onResizeStackNode={handleResizeNode}
          onResizeNode={handleResizeNode}
          onPreviewStateChange={handlePreviewStateChange}
          onPreviewAction={handlePreviewAction}
        />
        {/if}

        {#if mode === "preview" && showStateTray}
          <div class="state-tray">
            <div class="tray-head">
              <strong>Preview inputs</strong>
              <button type="button" class="small" onclick={resetPreviewState}>Reset Defaults</button>
              <button type="button" class="small ghost" onclick={() => (showStateTray = false)}>Close</button>
            </div>
            {#if !sketch}
              <div class="mono" style="overflow-wrap:anywhere">Rendered values · {JSON.stringify(observed)}</div>
            {/if}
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
                    Create Lua binding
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
      <UiInspector {embedded} {locked}
        {doc}
        {selection}
        {modOwner}
        {modPanels}
        {assets}
        {assetUrls}
        {assetsBusy}
        {onImportAsset}
        onApplyPreset={handlePresetChange}
        onUpdateDoc={(fn) => {if(!locked)mutateDoc(fn);}}
        onDuplicateNode={handleDuplicateNode}
        onDeleteNode={handleDeleteNode}
        onMoveNode={handleMoveNode}
      />
    </div>
  {/if}
</div>

<style>
  :global(.ui-drag-hint) {position:fixed;z-index:2147483647;pointer-events:none;max-width:230px;padding:7px 12px;
    background:#212530;color:#fff;border:1px solid #ec6073;border-radius:6px;box-shadow:0 6px 20px #0006;
    font:500 12px "Segoe UI",sans-serif;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
  .uib-body :global([data-transfer]) {user-select:none;touch-action:none;cursor:grab}
  .uib-wrap {
    display: flex;
    flex-direction: column;
    flex: 1;
    width: 100%;
    max-width: 100%;
    height: 100%;
    min-width: 0;
    min-height: 0;
    overflow: hidden;
    background: var(--bg);
    outline: none;
  }

  .uib-err-box {
    margin: 18px;
    padding: 16px;
    border: 1px solid var(--fail);
    border-radius: 2px;
    background: var(--surface);
    display: grid;
    gap: 10px;
    max-width: 640px;
  }

  .uib-toolbar {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    padding: 5px 10px;
    border-bottom: 1px solid var(--line);
    background: var(--side);
    flex-wrap: wrap;
    min-width: 0;
    max-width: 100%;
    overflow: hidden;
    flex: none;
  }

  .uib-tb-group {
    display: flex;
    align-items: center;
    gap: 5px;
    flex-wrap: wrap;
    min-width: 0;
  }

  .uib-tb-right {
    margin-left: auto;
  }

  .uib-divider-v {
    width: 1px;
    height: 16px;
    background: var(--line2);
  }

  .uib-preset-sel {
    width: 132px;
    min-height: 22px;
    padding: 1px 6px;
    font-size: 11.5px;
  }

  .uib-aspect-sel {
    width: 66px;
    min-height: 22px;
    padding: 1px 5px;
    font-size: 11px;
  }

  .uib-replace-chk {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    font-size: 11.5px;
    color: var(--text);
    cursor: pointer;
    white-space: nowrap;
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
    width: clamp(232px, 20vw, 284px);
    flex: none;
    display: flex;
    flex-direction: column;
    min-width: 0;
    min-height: 0;
    overflow: hidden;
    border-right: 1px solid var(--line);
    background: var(--side);
  }

  .uib-sec-block {
    padding: 7px 8px;
    border-bottom: 1px solid var(--line);
    display: grid;
    gap: 5px;
    flex: none;
    min-width: 0;
  }

  .uib-sec-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    font-size: 10.5px;
    font-weight: 700;
    text-transform: uppercase;
    letter-spacing: 0.06em;
    color: var(--muted);
  }

  .uib-surface-list {
    display: grid;
    gap: 3px;
    max-height: 112px;
    overflow: auto;
  }

  .surf-row {
    display: flex;
    align-items: center;
    gap: 4px;
    padding: 2px 4px;
    border-radius: 2px;
    border: 1px solid transparent;
    min-width: 0;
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
    gap: 5px;
    cursor: pointer;
    padding: 2px;
    font-size: 11.5px;
  }

  .surf-row-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .uib-left-tabs {
    display: flex;
    flex-wrap: nowrap;
    border-bottom: 1px solid var(--line);
    background: var(--bg);
    flex: none;
    min-width: 0;
  }

  .uib-ltab {
    flex: 1 1 auto;
    border: none;
    border-radius: 0;
    border-bottom: 2px solid transparent;
    background: transparent;
    color: var(--muted);
    justify-content: center;
    padding: 5px 4px;
    min-height: 34px;
    font-size: 11px;
    font-weight: 600;
    white-space: nowrap;
  }

  .uib-ltab:hover {
    color: var(--text);
    background: transparent;
  }

  .uib-ltab.on {
    color: var(--text);
    border-bottom-color: var(--accent);
    background: var(--side);
  }

  .mc-dot {width:4px;height:4px;background:#64cfa0;border-radius:50%;margin-left:2px}
  .layer-hint {padding:8px 12px;color:var(--muted);font-size:11.5px;line-height:1.55;border-top:1px solid var(--line)}
  .primitives {padding:14px 10px 6px;color:var(--muted);font-size:12px;font-weight:600}
  .uib-left-scroll.layers {scroll-padding-top:54px}
  .uib-left-scroll > :global(*) {flex-shrink:0}
  .uib-left-scroll {
    flex: 1;
    min-height: 0;
    min-width: 0;
    overflow-y: auto;
    overflow-x: hidden;
    padding: 6px;
    display: flex;
    flex-direction: column;
    gap: 4px;
  }

  .tree-tag {
    font-size: 9px;
    padding: 1px 4px;
    border-radius: 2px;
    background: var(--surface);
    border: 1px solid var(--line);
    color: var(--muted);
    flex: none;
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
    padding: 14px 8px;
    text-align: center;
    font-size: 11.5px;
    color: var(--muted);
    line-height: 1.42;
  }

  /* Palette */
  .pal-controls {
    display:grid;flex:none;gap:9px;padding:7px 14px 9px;background:var(--side);
    border-bottom:1px solid var(--line);
  }
  .pal-search {min-width:0;width:100%;min-height:31px;padding:5px 9px;font-size:12px;border-radius:7px}
  .pal-cats{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:4px}
  .pal-cat-btn{
    display:flex;align-items:center;justify-content:center;min-height:26px;
    min-width:0;padding:4px 2px;font-size:11.5px;border:0;border-radius:6px;
    background:transparent;color:var(--muted);
  }
  .pal-cat-btn:hover{color:var(--text);background:#fff1}
  .pal-cat-btn.on {background:var(--sel);color:var(--text)}
  .pal-grid {display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:5px;padding:0 9px 10px}
  .pal-item {
    display:flex;justify-content:flex-start;align-items:center;gap:7px;padding:7px;
    min-height:32px;background:transparent;color:var(--muted);
    border:1px solid var(--line);border-radius:7px;text-align:left;min-width:0;cursor:grab;
  }
  .pal-item:hover {color:var(--text);background:var(--surface);border-color:#555d6c}
  @container (max-width:1270px){.quick-toggle{display:none!important}}

  .pal-name {
    font-size: 11px;
    font-weight: 500;
    color: var(--text);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    max-width: 100%;
  }

  /* Mod Controls Tab */
  .mc-top-box {
    display: grid;
    gap: 6px;
    padding: 7px;
    background: var(--bg);
    border: 1px solid var(--line);
    border-radius: 2px;
  }

  .mc-panel-sel {
    min-height: 24px;
    padding: 2px 6px;
    font-size: 11.5px;
  }

  .mc-import-btn {
    justify-content: center;
    width: 100%;
    text-align: center;
  }

  .mc-hint {
    font-size: 10.5px;
    color: var(--muted);
    line-height: 1.38;
  }

  .mc-panel-hdr {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    padding: 4px 6px;
    margin-top: 4px;
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: 2px;
    font-size: 11px;
    font-weight: 600;
    color: var(--text);
  }

  .mc-sec-lbl {
    font-size: 10px;
    font-weight: 700;
    text-transform: uppercase;
    letter-spacing: 0.05em;
    color: var(--muted);
    padding: 5px 4px 1px;
  }

  .mc-row {
    display: flex;
    align-items: center;
    gap: 5px;
    padding: 2px 4px;
    border-radius: 2px;
    min-width: 0;
  }

  .mc-row:hover {
    background: var(--surface);
  }

  .mc-row.bound {
    border-left: 2px solid var(--ok);
    padding-left: 4px;
  }

  .mc-lbl {
    flex: 1;
    min-width: 0;
    font-size: 11.5px;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .mc-add-btn {
    all: unset;
    cursor: pointer;
    width: 20px;
    height: 20px;
    display: inline-grid;
    place-items: center;
    border-radius: 2px;
    border: 1px solid var(--line2);
    background: var(--bg);
    color: var(--text);
    font: 700 12px var(--mono);
    flex: none;
  }

  .mc-add-btn:hover {
    border-color: var(--accent);
    background: var(--accent);
    color: var(--on-accent);
  }

  /* Assets Tab */
  .ast-top {
    display: flex;
    align-items: center;
    gap: 4px;
    margin-bottom: 4px;
  }

  .ast-imp-btn {
    flex: 1;
    justify-content: center;
  }

  .ast-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 6px;
  }

  .ast-card {
    background: var(--bg);
    border: 1px solid var(--line);
    border-radius: 2px;
    padding: 5px;
    display: grid;
    gap: 3px;
    min-width: 0;
  }

  .ast-thumb-wrap {
    position: relative;
    height: 60px;
    border-radius: 2px;
    border: 1px solid var(--line);
    overflow: hidden;
    background: repeating-conic-gradient(#1b2029 0% 25%, #11151b 0% 50%) 50% / 10px 10px;
    display: grid;
    place-items: center;
  }

  .ast-thumb {
    max-width: 100%;
    max-height: 100%;
    object-fit: contain;
  }

  .ast-del {
    all: unset;
    position: absolute;
    top: 2px;
    right: 2px;
    width: 18px;
    height: 18px;
    border-radius: 2px;
    background: rgba(13, 16, 21, 0.85);
    color: var(--muted);
    display: inline-grid;
    place-items: center;
    cursor: pointer;
  }

  .ast-del:hover {
    color: var(--fail);
  }

  .ast-name {
    font-size: 10.5px;
    font-weight: 600;
    color: var(--text);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .ast-meta {
    font-size: 9.5px;
    color: var(--muted);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .ast-acts {
    display: flex;
    gap: 3px;
  }

  .ast-act {
    flex: 1;
    justify-content: center;
    min-height: 20px;
    padding: 1px 2px;
    font-size: 10px;
    background: var(--surface);
    border: 1px solid var(--line2);
  }

  .ast-act:hover {
    border-color: var(--accent);
    background: var(--sel);
  }

  /* Templates */
  .tpl-list {
    display: grid;
    gap: 6px;
  }

  .tpl-note {
    font-size: 11px;
    color: var(--muted);
    line-height: 1.4;
  }

  .tpl-card {
    display: grid;
    gap: 4px;
    padding: 7px 8px;
    min-height: 0;
    background: var(--bg);
    border: 1px solid var(--line);
    border-radius: 2px;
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
    font-size: 11.5px;
  }

  .tpl-desc {
    font-size: 10.5px;
    color: var(--muted);
    line-height: 1.35;
  }

  /* Center */
  .arrange {
    flex:1;display:flex;align-items:center;padding:0 6px;gap:3px;
    min-width:90px;max-width:100%;overflow-x:auto;scrollbar-width:thin;
    font-size:12px;min-height:33px;
  }
  .arrange .sep {width:1px;height:16px;margin:0 6px;background:var(--line);flex:none}
  .arrange button {background:none;border:1px solid transparent;box-shadow:none;min-height:28px;display:inline-flex;align-items:center;gap:6px;color:#c3cad4;font-size:12px;font-weight:500;flex:none;padding:5px;border-radius:6px}
  .arrange button.layer-link,.arrange button.insert {color:#ff8291;padding:5px 8px;background:#ff768913}
  .arrange button.layer-link span {white-space:nowrap;overflow:hidden;text-overflow:ellipsis;max-width:100px}
  .arrange button:hover:not(:disabled) {background:#ffffff0b;border-color:#ffffff12;color:white}
  .arrange button:disabled {opacity:.28}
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
    grid-template-columns: repeat(auto-fill, minmax(180px, 1fr));
    gap: 6px;
  }

  .tray-item {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    padding: 4px 7px;
    border: 1px solid var(--line);
    border-radius: 2px;
    background: var(--bg);
  }

  .tray-key {
    font-size: 11px;
    color: var(--muted);
    overflow: hidden;
    text-overflow: ellipsis;
  }

  .tray-inp {
    width: 80px;
    min-height: 22px;
    padding: 1px 5px;
    font-size: 11px;
  }

  .code-drawer {
    border-top: 1px solid var(--line2);
    background: var(--side);
    height: 240px;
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

  .uib-toolbar {padding:7px 13px;background:var(--side);gap:10px}
  .uib-toolbar button,.uib-toolbar select,.uib-toolbar :global(.new),.uib-sec-head button {
    display:inline-flex;align-items:center;gap:6px;border:1px solid transparent;
    border-radius:6px;background:transparent;color:var(--tool-ink,var(--text));
    font-size:12px;font-weight:500;min-height:29px;padding:4px 8px;box-shadow:none;
  }
  .uib-toolbar select {background:var(--field-bg,var(--bg));border-color:var(--line)}
  .uib-toolbar select option {color:var(--text);background:var(--side)}
  .uib-toolbar button:hover:enabled,.uib-toolbar :global(.new:hover),.uib-sec-head button:hover {background:#fff1;color:var(--text)}
  .uib-toolbar .seg {border:1px solid var(--line);background:var(--bg);border-radius:8px;display:inline-flex;padding:2px;gap:1px}
  .uib-toolbar .seg button {min-height:26px;padding:4px 11px;}
  .uib-toolbar .seg button.on {background:var(--surface2,#2c3039);color:var(--text);border-color:#ffffff09}
  .uib-toolbar button.tb-on,.uib-toolbar button.primary {color:var(--studio-active,var(--accent));background:#ee546214}
  .uib-toolbar button:disabled {opacity:.46}
  .uib-divider-v {margin:0 3px}
  .uib-tb-group {gap:3px}
  .uib-replace-chk {font-size:12px;padding:0 5px}
  .uib-sec-block {padding:9px 13px 10px;gap:3px}
  .uib-sec-head,.uib-ltab {font-size:12px;letter-spacing:0;font-weight:550;text-transform:none;color:var(--tool-ink,var(--text))}
  .uib-sec-head button {padding:4px;min-height:22px}
  .uib-left-tabs {gap:1px;padding:3px 4px 0}
  .uib-ltab {padding:10px 4px;min-width:0}
  .surf-row {border-radius:6px;min-height:32px}
  .surf-row.on {background:var(--field-bg,var(--bg));border-color:var(--line)}
  .surf-row-name {font-size:12.5px}
  .arrange button {padding:5px 7px;min-height:30px}
  .arrange button:disabled {cursor:default}
  .arrange button.layer-link,.arrange button.insert {color:var(--studio-active,var(--accent))}
  @container designer (max-width:1100px) {
    .uib-left {width:224px}
    .uib-ltab {font-size:11.5px;padding:9px 3px}
    .uib-toolbar {padding:5px 9px;gap:4px}
    .uib-toolbar button,.uib-toolbar select,.uib-toolbar :global(.new){padding:4px 5px}
  }

  .wide-tools {display:contents}
  .arrange .more-tools {display:none}
  .tools-menu {margin:0;width:210px;max-height:calc(100vh - 24px);padding:6px;overflow:auto;color:var(--text);border-radius:9px;border:1px solid var(--line);background:var(--side);box-shadow:0 12px 40px #0007}
  .tools-menu:popover-open {display:grid;gap:2px}
  .tools-menu button {justify-content:flex-start;gap:12px;min-height:26px;padding:4px 8px}
  .tools-menu .sep {margin:3px 4px;height:1px;width:calc(100% - 8px)}
  .tools-menu .sep:first-child {display:none}
  @container (max-width:945px) {
    .wide-tools {display:none}
    .arrange .more-tools {display:inline-flex}
  }
  @container (max-width:520px) {
    .arrange button.layer-link span {max-width:60px}
    .arrange button,.arrange button.layer-link {font-size:11.5px;gap:4px;padding:5px}
  }
  @container designer (max-width:1000px) {
    .uib-toolbar .uib-replace-chk span {font-size:11px}
    .uib-toolbar :global(.new),.uib-toolbar button {font-size:11.5px;gap:4px}
    .uib-toolbar .seg button {padding:3px 6px}
    .uib-toolbar .uib-divider-v {margin:0}
    .uib-toolbar .uib-preset-sel {width:98px}
  }
</style>
