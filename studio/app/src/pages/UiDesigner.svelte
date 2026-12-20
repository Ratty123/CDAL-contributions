<script lang="ts">
  import { onDestroy, onMount } from "svelte";
  import Icon from "../lib/Icon.svelte";
  import { skinPublisher } from "../lib/ui_live";
  import OverlayCanvas, { beginDesignerDisplay } from "../lib/OverlayCanvas.svelte";
  import type { PreviewFrame, PreviewHit } from "../lib/api";
  import ModMenuPreview from "../lib/ModMenuPreview.svelte";
  import UiBuilder from "../lib/UiBuilder.svelte";
  import {
    api,
    pickFolder,
    pickImageFile,
    type InstalledScript,
    type OverlaySnapshotResult,
    type UiAssetEntry,
    type UiPanelSnapshot,
    type UiWidgetSnapshot,
  } from "../lib/api";
  import { language, t } from "../lib/i18n.svelte";
  import { store } from "../lib/store.svelte";
  import {
    UI_ANCHORS,
    collectAllIds,
    cloneDoc,
    composeHexAlpha,
    parseHexColor,
    parseUiDocument,
    uniqueUiId,
    type UiAnchor,
    type UiNode,
  } from "../lib/ui_schema";
  import { generateUiJson } from "../lib/ui_codegen";
  import { transform, isLocked } from "../lib/ui_layers";
  import UiNewDesign from "../lib/UiNewDesign.svelte";
  import { UI_THEME_PRESETS, activePalette, applyThemePreset } from "../lib/ui_palette";
  import { createModDesign, isOldStarter, createStarterUiDocument, defaultPlayerPage } from "../lib/ui_theme_presets";
  import {
    BSX_SKIN_DECORATION_KINDS,
    BSX_SKIN_FITS,
    BSX_SKIN_PRESETS,
    DEFAULT_SKIN_STYLE,
    DEFAULT_SECTION_WIDTH,
    sectionWidthFor,
    groupPanelSections,
    applySkinPreset,
    buildControlTreeRows,
    cleanSkinOwner,
    createDefaultDecoration,
    createDefaultSkin,
    parsePanelLayout,
    parseSkinJson,
    serializeSkinJson,
    stripImGuiId,
    type BsxSkinDecoration,
    type BsxSkinDecorationKind,
    type BsxSkinDecorationLayer,
    type BsxSkinFit,
    type BsxSkinNineSlice,
    type BsxSkinStyle,
    type BsxSkinWindowMode,
    type BsxUiSkin,
    type BsxWidgetSkinOverride,
    type ControlTreeRow,
    type ParsedNode,
  } from "../lib/ui_skin";

  interface ModOption {
    owner: string;
    name: string;
    folder: string | null;
    source: "installed" | "live" | "folder";
  }

  let installedScripts = $state<InstalledScript[]>([]);
  let liveOwners = $state<string[]>([]);
  let customFolder = $state<string | null>(null);
  let selectedOwner = $state<string>("");

  let designerMode = $state<"mod_menu" | "player_page" | "custom_ui">("mod_menu");
  let panelSource = $state<"live" | "offline" | "none">("none");
  let panels = $state<UiPanelSnapshot[]>([]);
  let activePanelId = $state<number | null>(null);
  let loadingPanels = $state(false);
  let openingCopy = $state(false);
  let inspectError = $state<string>("");
  let liveConnected = $state(false);

  let skin = $state<BsxUiSkin>(createDefaultSkin("mod"));
  let savedSkinJson = $state<string>("");
  let liveHotReload = $state(false);
  let sketch = $state(false);
  let undoSkins = $state.raw<BsxUiSkin[]>([]);
  let redoSkins = $state.raw<BsxUiSkin[]>([]);
  let lastEdit = 0;
  let lastControl: Element | null = null;
  let inspectorEl = $state<HTMLDivElement>();
  const sectionWidth = $derived(sectionWidthFor(skin.window));
  const isSolo = $derived(skin.enabled && skin.window.mode === "solo");
  let publishing = $state<"save" | "push" | "auto" | null>(null);
  let publishSkin = skinPublisher();
  let statusNote = $state<string>("");

  let controlFilter = $state("");
  let selectedWidgetKey = $state<string | null>(null);
  let selectedDecorationId = $state<string | null>(null);
  let showHiddenControls = $state(false);
  let inspectorTab = $state<"style" | "window" | "art" | "control">("style");

  // Asset galleries (skin scope & mod scope)
  let skinAssets = $state<UiAssetEntry[]>([]);
  let modAssets = $state<UiAssetEntry[]>([]);
  let skinAssetsBusy = $state(false);
  let modAssetsBusy = $state(false);
  let skinAssetDims = $state<Record<string, { w: number; h: number }>>({});

  // Custom UI (ui.json) state
  let uiJsonExists = $state(false);
  let uiJsonText = $state("");
  let uiJsonSaved = $state("");
  let sampleJson = $state("");
  const isSample = $derived(!!sampleJson && uiJsonText === sampleJson);
  let pageEntry = $state("");
  let mcpDialog: HTMLDialogElement;
  let mcpCommand = $state("");
  let mcpNote = $state("");
  let mcpBusy = $state(false);
  let skinFile = $state<string | null>(null);
  async function showMcp() {
    mcpNote="";
    mcpCommand=await api.bsxDesignerCli().catch(()=>null) ?? "";
    mcpDialog.showModal();
  }
  async function readDraft(file: "ui.json" | "skin.json") {
    const folder=activeMod?.folder, owner=activeMod?.owner, seq=loadSeq;
    if(!folder || !owner || mcpBusy) return;
    mcpBusy=true;
    mcpNote="";
    try {
      const raw=await api.scripterReadFile(folder,file);
      if(seq!==loadSeq) return;
      if(file==="ui.json"){
        const parsed=parseUiDocument(raw);
        if(!parsed.doc || parsed.error || parsed.warnings.length) throw Error(parsed.error || parsed.warnings.join(" ") || "Invalid UI");
        if(uiJsonDirty) throw Error("Save or undo pending edits before opening a different document.");
        sampleJson=""; uiJsonSaved=raw; uiJsonText=raw; uiJsonExists=true; designerMode="custom_ui";
      } else {
        const value=JSON.parse(raw.replace(/^\uFEFF/,""));
        if(value.schema!=="bsx.skin/1" || value.owner!==owner) throw Error("Choose a skin for "+owner);
        if(value.player_page){
          const parsed=parseUiDocument(JSON.stringify(value.player_page));
          if(!parsed.doc || parsed.warnings.length || parsed.doc.surfaces.length!==1)
            throw Error(parsed.error || parsed.warnings.join(" ") || "Player pages need one surface.");
        }
        liveHotReload=false;
        if(hotReloadTimer) clearTimeout(hotReloadTimer);
        skinFile=raw;
        changeSkin(parseSkinJson(raw,owner));
        activePanelId=null;
        designerMode="mod_menu";
      }
      mcpDialog.close();
    } catch (e) {mcpNote=String(e);}
    finally {mcpBusy=false;}
  }
  async function exportSkinDraft() {
    const folder=activeMod?.folder, seq=loadSeq;
    if(!folder || mcpBusy) return;
    mcpBusy=true;
    try {
      const content=serializeSkinJson({...skin,player_page:skin.player_page ??
        builtInPage});
      if(!JSON.parse(content).player_page) throw Error("Design a player page before exporting it.");
      await api.bsxDesignerSave(folder,"skin.json",skinFile,content);
      if(seq===loadSeq){skinFile=content;mcpNote="Saved skin.json in the mod folder.";}
    } catch(e) {mcpNote=String(e);}
    finally {mcpBusy=false;}
  }

  let uiJsonBusy = $state(false);

  let hotReloadTimer: ReturnType<typeof setTimeout> | null = null;
  let loadSeq = 0;
  beginDesignerDisplay();
  let loadedForGame = $state<string | null>(null);

  const modOptions = $derived.by<ModOption[]>(() => {
    const map = new Map<string, ModOption>();
    for (const s of installedScripts) {
      const owner = cleanSkinOwner(s.id);
      map.set(owner.toLowerCase(), {
        owner,
        name: s.name || s.id,
        folder: s.folder,
        source: "installed",
      });
    }
    for (const lo of liveOwners) {
      const owner = cleanSkinOwner(lo);
      if (!map.has(owner.toLowerCase())) {
        map.set(owner.toLowerCase(), {
          owner,
          name: owner,
          folder: null,
          source: "live",
        });
      }
    }
    if (customFolder) {
      const base = customFolder.replace(/[\\/]+$/, "").split(/[\\/]/).pop() || "mod";
      const owner = cleanSkinOwner(base);
      const existing = map.get(owner.toLowerCase());
      if (!existing || existing.folder?.toLowerCase() !== customFolder.toLowerCase()) {
        map.set(`folder:${customFolder.toLowerCase()}`, {
          owner,
          name: `${base} (folder)`,
          folder: customFolder,
          source: "folder",
        });
      }
    }
    return [...map.values()].sort((a, b) => {
      if (a.owner === "crimson_frame" && b.owner !== "crimson_frame") return -1;
      if (b.owner === "crimson_frame" && a.owner !== "crimson_frame") return 1;
      return a.name.localeCompare(b.name);
    });
  });

  const activeMod = $derived.by<ModOption | null>(() => {
    if (selectedOwner==="@standalone")return null;
    if (!selectedOwner) return modOptions[0] ?? null;
    return (
      modOptions.find((m) => m.folder && m.folder.toLowerCase() === selectedOwner.toLowerCase()) ??
      modOptions.find((m) => m.owner.toLowerCase() === selectedOwner.toLowerCase()) ??
      modOptions[0] ??
      null
    );
  });

  const installedModRows = $derived.by(() =>
    modOptions.map((m) => {
      const inst = installedScripts.find((s) => cleanSkinOwner(s.id).toLowerCase() === m.owner.toLowerCase());
      return {
        owner: m.owner,
        name: m.name,
        enabled: inst ? inst.enabled : true,
        panelCount: activeMod?.owner === m.owner ? panels.length : undefined,
      };
    }),
  );

  const skinAssetUrls = $derived.by<Record<string, string>>(() => {
    const map: Record<string, string> = {};
    for (const a of skinAssets) {
      if (a.data_url) {
        map[a.rel_path] = a.data_url;
        map[a.name] = a.data_url;
        if (activeMod?.owner) {
          map[`assets/${activeMod.owner}/${a.name}`] = a.data_url;
        }
      }
    }
    return map;
  });

  const modAssetUrls = $derived.by<Record<string, string>>(() => {
    const map: Record<string, string> = {};
    for (const a of modAssets) {
      if (a.data_url) {
        map[a.rel_path] = a.data_url;
        map[a.name] = a.data_url;
      }
    }
    return map;
  });

  const currentSkinJson = $derived(serializeSkinJson(skin));
  const builtInPage = $derived(activeMod ? defaultPlayerPage(activeMod.owner,panels) : undefined);
  const playerPage = $derived(skin.player_page ?? builtInPage);
  const hasPage = $derived(skin.enabled && !skin.window.replace_default_ui && !!playerPage);
  const pageText = $derived(skin.player_page ? generateUiJson(skin.player_page) :
    builtInPage ? generateUiJson(builtInPage) : "");
  const mcpConfig = $derived(JSON.stringify({mcpServers:{"cdal-designer":{
    command:mcpCommand || "cdal-studio", args:activeMod?.folder ? ["mcp","--ui-root",activeMod.folder] : ["mcp"]
  }}},null,2));

  const skinDirty = $derived(currentSkinJson !== savedSkinJson);
  const uiJsonDirty = $derived(uiJsonExists && !isSample && uiJsonText !== uiJsonSaved);

  const allControlRows = $derived.by<ControlTreeRow[]>(() => buildControlTreeRows(panels));

  const filteredControlRows = $derived.by<ControlTreeRow[]>(() => {
    const q = controlFilter.trim().toLowerCase();
    if (!q) return allControlRows;
    return allControlRows.filter(
      (r) =>
        r.displayLabel.toLowerCase().includes(q) ||
        r.widget.kind_name.toLowerCase().includes(q) ||
        r.widget.key.toLowerCase().includes(q) ||
        r.panelTitle.toLowerCase().includes(q),
    );
  });

  const groupedControls = $derived.by(() => {
    const groups: Array<{ panelId: number; panelTitle: string; rows: ControlTreeRow[] }> = [];
    const byId = new Map<number, { panelId: number; panelTitle: string; rows: ControlTreeRow[] }>();
    for (const p of panels) {
      const g = { panelId: p.panel_id, panelTitle: stripImGuiId(p.title) || `Panel ${p.panel_id}`, rows: [] as ControlTreeRow[] };
      groups.push(g);
      byId.set(p.panel_id, g);
    }
    for (const row of filteredControlRows) {
      const g = byId.get(row.panelId);
      if (g) g.rows.push(row);
    }
    return groups.filter((g) => g.rows.length > 0 || !controlFilter.trim());
  });

  const hiddenCount = $derived(
    Object.values(skin.widgets).filter((ov) => ov && ov.hidden).length,
  );

  const selectedControlRow = $derived.by<ControlTreeRow | null>(() => {
    if (!selectedWidgetKey) return null;
    return allControlRows.find((r) => r.panelId === activePanelId && r.widget.key === selectedWidgetKey)
      ?? allControlRows.find((r) => r.widget.key === selectedWidgetKey) ?? null;
  });

  const selectedWidgetOverride = $derived.by<BsxWidgetSkinOverride>(() => {
    if (!selectedWidgetKey) return {};
    return skin.widgets[selectedWidgetKey] ?? {};
  });

  const activeWidgetOverrideEntries = $derived(Object.entries(skin.widgets));

  const decorations = $derived<BsxSkinDecoration[]>(skin.decorations ?? []);

  const selectedDecoration = $derived.by<BsxSkinDecoration | null>(() => {
    if (!selectedDecorationId) return null;
    return decorations.find((d) => d.id === selectedDecorationId) ?? null;
  });

  function kindShortTag(kind: string): string {
    const map: Record<string, string> = {
      section: "SEC",
      begin_tab_bar: "TBR",
      tab: "TAB",
      tree: "TRE",
      begin_child: "CHD",
      begin_table: "TBL",
      begin_form: "FRM",
      form_row: "ROW",
      begin_disabled: "DIS",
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
      separator: "SEP",
      separator_text: "HDR",
      table_cell: "CEL",
    };
    return map[kind] ?? kind.slice(0, 3).toUpperCase();
  }

  function decoKindTag(kind: BsxSkinDecorationKind): string {
    const map: Record<BsxSkinDecorationKind, string> = {
      image: "IMG",
      nine_slice: "9SL",
      rect: "RCT",
      line: "LIN",
      circle: "CIR",
      arc: "ARC",
      crosshair: "XHR",
      text: "TXT",
    };
    return map[kind] ?? "ART";
  }

  function decoLayerShort(layer: BsxSkinDecorationLayer): string {
    if (layer === "hud") return "HUD";
    if (layer === "menu_bg") return "BG";
    return "FG";
  }

  function anchorShort(a: UiAnchor): string {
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

  function hasWidgetCustomization(key: string): boolean {
    const ov = skin.widgets[key];
    return Boolean(ov && (ov.hidden || ov.label || ov.accent || ov.width || ov.height));
  }

  function isWidgetHidden(key: string): boolean {
    return Boolean(skin.widgets[key]?.hidden);
  }

  function mutateSkin(fn: (draft: BsxUiSkin) => void) {
    const next: BsxUiSkin = {
      ...skin,
      window: {
        ...skin.window,
        ...(skin.window.nine_slice ? { nine_slice: { ...skin.window.nine_slice } } : {}),
      },
      style: { ...skin.style },
      widgets: Object.fromEntries(
        Object.entries(skin.widgets).map(([k, v]) => [k, { ...v }]),
      ),
      decorations: (skin.decorations ?? []).map((dec) => ({
        ...dec,
        ...(dec.nine_slice ? { nine_slice: { ...dec.nine_slice } } : {}),
      })),
    };
    fn(next);
    changeSkin(next);
  }

  function changeSkin(next: BsxUiSkin) {
    const field = document.activeElement;
    const coalesce = field instanceof HTMLInputElement && field === lastControl &&
      !["checkbox","radio"].includes(field.type) && performance.now()-lastEdit < 600;
    if (!coalesce) undoSkins = [...undoSkins.slice(-49), skin];
    lastControl = field;
    lastEdit = performance.now();
    redoSkins = [];
    skin = next;
    scheduleHotReload();
  }

  function historyStep(redo: boolean) {
    const stack = redo ? redoSkins : undoSkins;
    if (!stack.length || loadingPanels) return;
    if (redo) {
      undoSkins = [...undoSkins, skin];
      redoSkins = stack.slice(0,-1);
    } else {
      redoSkins = [...redoSkins, skin];
      undoSkins = stack.slice(0,-1);
    }
    lastControl = null;
    skin = stack[stack.length-1];
    scheduleHotReload();
  }

  function menuKeys(e: KeyboardEvent) {
    if (designerMode !== "mod_menu" || !(e.ctrlKey || e.metaKey)) return;
    if ((e.target as HTMLElement)?.closest("input,textarea,select,[contenteditable]")) return;
    const k=e.key.toLowerCase();
    if (k === "z" || k === "y") {
      e.preventDefault();
      historyStep(k==="y" || e.shiftKey);
    }
  }

  function setPageTheme(id:string) {
    if (!playerPage || !hasPage) return;
    const next = applyThemePreset(playerPage,id);
    if (new TextEncoder().encode(serializeSkinJson({...skin,player_page:next})).length>65536) {
      store.toast("This change exceeds the 64 KiB skin limit.", "error");
      return;
    }
    mutateSkin(d=>d.player_page=next);
    activePanelId=null;
    selectedWidgetKey=null;
  }

  function editPlayerPage(id = "") {
    pageEntry = id;
    if (!activeMod || loadingPanels) return;
    if (!hasPage || skin.window.replace_default_ui) {
      mutateSkin(next => {
        next.enabled = true;
        next.window.replace_default_ui = false;
        if (next.player_page) return;
        if (builtInPage) {
          delete next.player_page;
          return;
        }
        const doc = createStarterUiDocument(next.owner, activeMod?.name);
        const first = doc.surfaces[0];
        first.title = "My controls";
        first.children = [];
        delete first.hotkey;
        first.interactive = true;
        const panel = panels.find(p => p.panel_id === activePanelId) ?? panels[0];
        if (panel) {
          first.children = convertParsedToNodes(parsePanelLayout(panel.widgets), next.owner, new Set([first.id]));
          if (new TextEncoder().encode(serializeSkinJson({...next,player_page:doc})).length>65536) {
            first.children = [];
            store.toast("This panel exceeds the skin limit. Pick individual controls from Mod to build your page.", "error");
          }
        }
        next.player_page = doc;
      });
    }
    designerMode = "player_page";
    activePanelId = null;
  }

  function canOffset(key:string) {
    return /^(text|colored_text|text_wrapped|button|checkbox|slider|combo|drag_float|hotkey|color|color_picker|input_text|multiline|progress|listbox|separator_text):/.test(key);
  }

  function addPlayerLayer(row:ControlTreeRow) {
    const doc=skin.player_page ? cloneDoc(skin.player_page)
      : hasPage && builtInPage ? cloneDoc(builtInPage)
      : createStarterUiDocument(skin.owner,"My controls");
    const layer=scaffoldWidgetToNode(row.widget,skin.owner,collectAllIds(doc));
    if(!layer || !doc.surfaces.length) return;
    if(layer.kind==="checkbox") layer.kind="toggle";
    const surface=doc.surfaces[0];
    const ov=skin.widgets[row.widget.key];
    if(ov?.label) {
      if(layer.kind==="label") layer.text=ov.label; else layer.label=ov.label;
    }
    if(ov?.width && ov.width>0) layer.w=ov.width;
    if(ov?.height) layer.h=ov.height;
    if(ov?.accent) layer.style={accent:ov.accent};
    surface.children.push(layer);
    if(new TextEncoder().encode(serializeSkinJson({...skin,player_page:doc})).length>65536){
      store.toast("Not enough space in this skin. Remove a layer or start a Custom UI.", "error");return;
    }
    mutateSkin(d=>{d.enabled=true;d.window.replace_default_ui=false;d.player_page=doc});
    editPlayerPage(layer.id);
  }

  function selectMenuItem(hit: PreviewHit) {
    if (hit.kind === "node" || hit.kind === "group") {
      editPlayerPage(hit.id);
      return;
    }
    if (hit.kind === "widget") handleSelectWidget(hit.id, Number(hit.parent));
    else {
      selectedWidgetKey = null;
      selectedDecorationId = hit.kind === "art" ? hit.id : null;
      inspectorTab = hit.kind === "art" ? "art" : "window";
    }
    if (inspectorEl) inspectorEl.scrollTop=0;
  }

  function adjustMenuItem(hit: PreviewHit, resize: boolean, dx: number, dy: number, scale: number, edge="se") {
    if ((hit.kind === "node" || hit.kind === "group") && pageText) {
      const next = transform(JSON.parse(pageText), hit, [hit.id], resize, dx, dy, scale, edge);
      mutateSkin(d => { d.enabled = true; d.player_page = next; });
      editPlayerPage(hit.id);
      return;
    }
    const [x,y,w,h] = hit.rect;
    const clamp = (v:number,lo:number,hi:number) => Math.round(Math.max(lo,Math.min(hi,v)));
    if (hit.kind === "widget" && !resize && canOffset(hit.id)) {
      setWidgetOverride(hit.id, ov=>{
        ov.offset_x=clamp((ov.offset_x??0)+dx/scale,-16384,16384);
        ov.offset_y=clamp((ov.offset_y??0)+dy/scale,-16384,16384);
      });
    } else if (hit.kind === "widget" && resize) {
      setWidgetOverride(hit.id, (ov) => {
        if (dx) ov.width = clamp((ov.width && ov.width > 0 ? ov.width : w) + dx,24,2048);
        if (dy) ov.height = clamp((ov.height ?? h)+dy,16,600);
      });
    } else if (hit.kind === "art") {
      updateDecoration(hit.id,d => {
        if (resize) {
          d.w=clamp(d.w+dx/scale,8,4096); d.h=clamp(d.h+dy/scale,8,4096);
        } else {
          d.x=Math.round(d.x+dx/scale); d.y=Math.round(d.y+dy/scale);
        }
      });
    } else if (hit.kind === "window") {
      mutateSkin(d => {
        d.enabled=true;
        if (!isSolo) d.window.place_hub=true;
        if (d.window.placement_scale !== 0) d.window.placement_scale = scale;
        d.window.w=clamp(w+(resize?dx:0),220,7680);
        d.window.h=clamp(h+(resize?dy:0),160,4320);
        d.window.x=clamp(x+(resize?(edge.includes("w")? w-d.window.w:0):dx),0,16384);
        d.window.y=clamp(y+(resize?(edge.includes("n")? h-d.window.h:0):dy),0,16384);
      });
    }
  }

  function setStyleField<K extends keyof BsxSkinStyle>(key: K, value: BsxSkinStyle[K]) {
    mutateSkin((d) => {
      d.enabled = true;
      d.style[key] = value;
    });
  }

  function setWindowMode(mode: BsxSkinWindowMode) {
    mutateSkin((d) => {
      d.enabled = true;
      d.window.mode = mode;
    });
  }

  function setWindowNineSlice(next: BsxSkinNineSlice | undefined) {
    mutateSkin((d) => {
      d.enabled = true;
      if (next && next.image.trim()) d.window.nine_slice = next;
      else delete d.window.nine_slice;
    });
  }

  function setWidgetOverride(key: string, fn: (ov: BsxWidgetSkinOverride) => void) {
    mutateSkin((d) => {
      d.enabled = true;
      const cur = d.widgets[key] ? { ...d.widgets[key] } : {};
      fn(cur);
      if (!cur.hidden && !cur.label && !cur.accent && !cur.width && !cur.height && !cur.offset_x && !cur.offset_y) {
        delete d.widgets[key];
      } else {
        d.widgets[key] = cur;
      }
    });
  }

  function toggleWidgetHidden(key: string, e?: MouseEvent) {
    e?.stopPropagation();
    setWidgetOverride(key, (ov) => {
      ov.hidden = !ov.hidden;
      if (!ov.hidden) delete ov.hidden;
    });
  }

  function clearWidgetOverride(key: string) {
    mutateSkin((d) => {
      delete d.widgets[key];
    });
  }

  function handleSelectWidget(key: string, panelId?: number) {
    selectedWidgetKey = key;
    selectedDecorationId = null;
    inspectorTab = "control";
    if (panelId !== undefined) {
      activePanelId = panelId;
      return;
    }
    const row = allControlRows.find((r) => r.widget.key === key);
    if (row && row.panelId !== activePanelId) {
      activePanelId = row.panelId;
    }
  }

  // ---------- Decoration Layer Operations ----------

  function addDecoration(kind: BsxSkinDecorationKind, imageRel?: string) {
    if (decorations.length >= 32) {
      store.toast("Maximum of 32 Art & HUD layers per skin reached.", "error");
      return;
    }
    const existing = new Set(decorations.map((d) => d.id));
    const fresh = createDefaultDecoration(kind, existing);
    if (imageRel) {
      if (kind === "image") {
        fresh.image = imageRel;
      } else if (kind === "nine_slice") {
        fresh.nine_slice = { image: imageRel, l: 12, t: 12, r: 12, b: 12, tint: "#FFFFFFFF" };
      }
    } else if (kind === "image" && skinAssets[0]) {
      fresh.image = skinAssets[0].rel_path;
    } else if (kind === "nine_slice" && skinAssets[0]) {
      fresh.nine_slice = { image: skinAssets[0].rel_path, l: 12, t: 12, r: 12, b: 12, tint: "#FFFFFFFF" };
    }
    mutateSkin((d) => {
      d.enabled = true;
      d.decorations.push(fresh);
    });
    selectedDecorationId = fresh.id;
    selectedWidgetKey = null;
    inspectorTab = "art";
  }

  function updateDecoration(id: string, fn: (dec: BsxSkinDecoration) => void) {
    mutateSkin((d) => {
      d.enabled = true;
      const target = d.decorations.find((item) => item.id === id);
      if (target) fn(target);
    });
  }

  function duplicateDecoration(id: string) {
    if (decorations.length >= 32) {
      store.toast("Maximum of 32 Art & HUD layers per skin reached.", "error");
      return;
    }
    let createdId: string | null = null;
    mutateSkin((d) => {
      const idx = d.decorations.findIndex((item) => item.id === id);
      if (idx < 0) return;
      const existing = new Set(d.decorations.map((item) => item.id));
      const orig = d.decorations[idx];
      const copy: BsxSkinDecoration = {
        ...orig,
        id: uniqueUiId(orig.id, existing),
        x: orig.x + 16,
        y: orig.y + 16,
        ...(orig.nine_slice ? { nine_slice: { ...orig.nine_slice } } : {}),
      };
      d.decorations.splice(idx + 1, 0, copy);
      createdId = copy.id;
    });
    if (createdId) selectedDecorationId = createdId;
  }

  function moveDecorationOrder(id: string, dir: -1 | 1) {
    mutateSkin((d) => {
      const idx = d.decorations.findIndex((item) => item.id === id);
      const nextIdx = idx + dir;
      if (idx < 0 || nextIdx < 0 || nextIdx >= d.decorations.length) return;
      const [item] = d.decorations.splice(idx, 1);
      d.decorations.splice(nextIdx, 0, item);
    });
  }

  function removeDecoration(id: string) {
    mutateSkin((d) => {
      const idx = d.decorations.findIndex((item) => item.id === id);
      if (idx >= 0) d.decorations.splice(idx, 1);
    });
    if (selectedDecorationId === id) {
      selectedDecorationId = null;
    }
  }

  // ---------- Texture Asset Galleries (skin & mod scopes) ----------

  function formatBytes(bytes: number): string {
    if (bytes < 1024) return `${bytes} B`;
    if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
    return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  }

  function recordSkinAssetDim(relPath: string, img: HTMLImageElement) {
    if (img.naturalWidth > 0 && img.naturalHeight > 0) {
      skinAssetDims = { ...skinAssetDims, [relPath]: { w: img.naturalWidth, h: img.naturalHeight } };
    }
  }

  function resolveSkinThumb(path: string | undefined): string | null {
    if (!path) return null;
    if (skinAssetUrls[path]) return skinAssetUrls[path];
    const base = path.split(/[\\/]/).pop() ?? "";
    if (base && skinAssetUrls[base]) return skinAssetUrls[base];
    return null;
  }

  async function refreshSkinAssets(ownerOverride?: string) {
    const owner = ownerOverride ?? activeMod?.owner;
    if (!store.game || !owner) {
      skinAssets = [];
      return;
    }
    skinAssetsBusy = true;
    try {
      skinAssets = await api.bsxUiAssetList({
        scope: "skin",
        gameDir: store.game,
        owner,
      });
    } catch {
      skinAssets = [];
    } finally {
      skinAssetsBusy = false;
    }
  }

  async function importSkinAsset(onImported?: (entry: UiAssetEntry) => void): Promise<UiAssetEntry | null> {
    const mod = activeMod;
    if (!store.game || !mod) {
      store.toast("Select a game folder first to store skin textures.", "error");
      return null;
    }
    const sourceFile = await pickImageFile("Import Texture");
    if (!sourceFile) return null;
    skinAssetsBusy = true;
    try {
      const entry = await api.bsxUiAssetImport({
        scope: "skin",
        gameDir: store.game,
        owner: mod.owner,
        sourceFile,
      });
      await refreshSkinAssets(mod.owner);
      onImported?.(entry);
      store.toast(`Imported ${entry.name}`);
      return entry;
    } catch (e) {
      store.toast(String(e), "error");
      return null;
    } finally {
      skinAssetsBusy = false;
    }
  }

  async function deleteSkinAsset(relPath: string) {
    const mod = activeMod;
    if (!store.game || !mod) return;
    skinAssetsBusy = true;
    try {
      await api.bsxUiAssetDelete({
        scope: "skin",
        gameDir: store.game,
        owner: mod.owner,
        relPath,
      });
      await refreshSkinAssets(mod.owner);
      store.toast(`Deleted ${relPath}`);
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      skinAssetsBusy = false;
    }
  }

  async function refreshModAssets(folderOverride?: string | null) {
    const folder = folderOverride ?? activeMod?.folder;
    if (!folder) {
      modAssets = [];
      return;
    }
    modAssetsBusy = true;
    try {
      modAssets = await api.bsxUiAssetList({
        scope: "mod",
        modDir: folder,
      });
    } catch {
      modAssets = [];
    } finally {
      modAssetsBusy = false;
    }
  }

  async function importModAsset(): Promise<UiAssetEntry | null> {
    const mod = activeMod;
    if (!mod?.folder) {
      store.toast("Open a mod folder first to import Custom UI textures.", "error");
      return null;
    }
    const sourceFile = await pickImageFile("Import Mod Texture", mod.folder);
    if (!sourceFile) return null;
    modAssetsBusy = true;
    try {
      const entry = await api.bsxUiAssetImport({
        scope: "mod",
        modDir: mod.folder,
        sourceFile,
      });
      await refreshModAssets(mod.folder);
      store.toast(`Imported ${entry.rel_path}`);
      return entry;
    } catch (e) {
      store.toast(String(e), "error");
      return null;
    } finally {
      modAssetsBusy = false;
    }
  }

  async function deleteModAsset(relPath: string) {
    const mod = activeMod;
    if (!mod?.folder) return;
    modAssetsBusy = true;
    try {
      await api.bsxUiAssetDelete({
        scope: "mod",
        modDir: mod.folder,
        relPath,
      });
      await refreshModAssets(mod.folder);
      store.toast(`Deleted ${relPath}`);
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      modAssetsBusy = false;
    }
  }

  // Native previews render a copy of the active owner and never submit game actions.

  async function requestModMenuEngineSnap(args: {
    mode: "hub" | "solo";
    width: number;
    height: number;
    activePanelId: number | null;
  } & Partial<PreviewFrame>): Promise<OverlaySnapshotResult> {
    const mod = activeMod;
    if (!mod) {
      return {
        ok: false,
        width: 0,
        height: 0,
        window_rect: [0, 0, 0, 0],
        png_data_url: "",
        error: "No mod selected.",
      };
    }
    try {
      return await api.bsxOverlayRenderSnapshot({
        owner: mod.owner,
        mode: args.mode,
        panels_json: JSON.stringify({ ok: true, panels }),
        skin_json: serializeSkinJson(skin),
        active_panel_id: args.activePanelId,
        game_dir: store.game ?? null,
        mod_dir: mod.folder ?? null,
        sdk_dir: store.settings.sdk ?? null,
        theme: args.theme ?? "crimson_dark",
        ui_scale: args.ui_scale ?? 0,
        design: args.design ? { ...args.design, name: mod.name,
          mods: modOptions.slice(0,128).map(m => ({owner:m.owner,name:m.name})) } : undefined,
        width: args.width,
        height: args.height,
      });
    } catch (e) {
      return {
        ok: false,
        width: 0,
        height: 0,
        window_rect: [0, 0, 0, 0],
        png_data_url: "",
        error: String(e),
      };
    }
  }

  async function requestCustomUiEngineSnap(args: PreviewFrame): Promise<OverlaySnapshotResult> {
    const mod = activeMod ?? {owner: "custom_ui", name: "Standalone design", folder: null};
    try {
      return await api.bsxOverlayRenderSnapshot({
        owner: mod.owner,
        mode: "custom",
        panels_json: JSON.stringify({ ok: true, panels }),
        skin_json: activeMod ? serializeSkinJson(skin) : undefined,
        custom_ui_json: uiJsonText,
        active_panel_id: activePanelId,
        game_dir: store.game ?? null,
        mod_dir: mod.folder ?? null,
        sdk_dir: store.settings.sdk ?? null,
        theme: args.theme ?? "crimson_dark",
        ui_scale: args.ui_scale ?? 0,
        design: args.design ? { ...args.design, name: mod.name } : undefined,
        width: args.width,
        height: args.height,
      });
    } catch (e) {
      return {
        ok: false,
        width: 0,
        height: 0,
        window_rect: [0, 0, 0, 0],
        png_data_url: "",
        error: String(e),
      };
    }
  }

  // ---------- Hot-Reload / Save / Push / Reset ----------

  function scheduleHotReload() {
    if (!liveHotReload || !activeMod || loadingPanels) return;
    if (hotReloadTimer) clearTimeout(hotReloadTimer);
    hotReloadTimer = setTimeout(() => {
      hotReloadTimer = null;
      void sendSkin("auto");
    }, 150);
  }

  async function sendSkin(mode: "save" | "push" | "auto") {
    const mod = activeMod;
    const automatic = mode === "auto";
    if (!mod || loadingPanels || skin.owner !== mod.owner || (automatic && !liveHotReload)) return;
    if (publishing) {
      if (automatic) scheduleHotReload();
      return;
    }
    if (hotReloadTimer) clearTimeout(hotReloadTimer);
    hotReloadTimer = null;
    publishing = mode;
    const seq = loadSeq, owner = mod.owner, game = store.game;
    const json = serializeSkinJson(skin);
    const current = () => seq === loadSeq && game === store.game &&
      owner === activeMod?.owner && json === serializeSkinJson(skin);
    try {
      const result = await publishSkin(game,
        folder => api.bsxUiSkinSaveDisk(folder, owner, json),
        () => api.bsxUiSkinPush(owner, json, true), current);
      if (result.via === "stale" || !current()) return;
      savedSkinJson = json;
      if (result.via === "bridge") {
        liveConnected = true;
        statusNote = "Saved and pushed live to " + mod.name;
      } else if (result.via === "file") {
        statusNote = "Saved " + mod.name + ". BSX Overlay reloads the file while open.";
      } else {
        statusNote = "Saved BSX/ui_skins/" + owner + ".json";
        if (mode === "push") {
          store.toast(statusNote + ". Live push failed. " + result.error, "error");
          return;
        }
      }
      if (!automatic) store.toast(statusNote);
    } catch (e) {
      if (!current()) return;
      statusNote = e instanceof Error ? e.message : String(e);
      if (!automatic) store.toast(statusNote, "error");
    } finally {
      publishing = null;
    }
  }

  async function resetSkinToDefault() {
    const mod = activeMod;
    if (!mod) return;
    if (hotReloadTimer) {
      clearTimeout(hotReloadTimer);
      hotReloadTimer = null;
    }
    const fresh = createDefaultSkin(mod.owner);
    changeSkin(fresh);
    selectedDecorationId = null;
    statusNote = "Reset to the mod’s original style. Undo to restore your design.";
  }

  // ---------- Mod Discovery & Inspection ----------

  async function loadModList(preferTarget?: string | null) {
    // A restart or Refresh may have connected a different Lua host.
    publishSkin = skinPublisher();
    loadedForGame = store.game;
    if (store.game) {
      try {
        installedScripts = await api.scripterListScripts(store.game);
      } catch {
        installedScripts = [];
      }
    } else {
      installedScripts = [];
    }

    try {
      const liveAll = await api.bsxUiPanels(null);
      if (liveAll.ok) {
        liveConnected = true;
        const owners = new Set<string>();
        for (const p of liveAll.panels ?? []) {
          if (p.owner) owners.add(p.owner);
        }
        liveOwners = [...owners];
      }
    } catch {
      liveConnected = false;
      liveOwners = [];
    }

    if (preferTarget==="@standalone") {
      selectedOwner=preferTarget;
    } else if (preferTarget) {
      const byFolder = installedScripts.find(
        (s) => s.folder.toLowerCase() === preferTarget.toLowerCase(),
      );
      if (byFolder) {
        selectedOwner = cleanSkinOwner(byFolder.id);
      } else {
        const byId = installedScripts.find(
          (s) => cleanSkinOwner(s.id).toLowerCase() === cleanSkinOwner(preferTarget).toLowerCase(),
        );
        if (byId && !/[\\/]/.test(preferTarget)) {
          selectedOwner = cleanSkinOwner(byId.id);
        } else if (/[\\/]/.test(preferTarget)) {
          customFolder = preferTarget;
          selectedOwner = preferTarget;
        } else {
          selectedOwner = cleanSkinOwner(preferTarget);
        }
      }
    } else if (!selectedOwner) {
      const first = modOptions.find(m=>m.owner==="crimson_frame") ?? modOptions[0];
      if (first) selectedOwner = first.folder ?? first.owner;
    }

    await inspectActiveMod();
  }

  // Refreshes and mod switches must not silently discard unsaved work, or move
  // a draft from one script folder to another with the same owner.
  const drafts = new Map<string, {skin?:string, ui?:string, base?:string, skinFile:string|null}>();
  let loadedKey = "";
  async function inspectActiveMod(savedCopy?:string) {
    openingCopy=savedCopy!==undefined;
    if (loadedKey) {
      if (skinDirty || uiJsonDirty) drafts.set(loadedKey, {
        skin: skinDirty ? currentSkinJson : undefined, ui: uiJsonDirty ? uiJsonText : undefined,
        base:uiJsonDirty ? uiJsonSaved : undefined, skinFile,
      });
      else drafts.delete(loadedKey);
      loadedKey = "";
    }
    const mod = activeMod;
    const key = mod ? JSON.stringify([store.game,mod.owner,mod.folder]) : "@standalone";
    const draft = drafts.get(key);
    skinFile=draft?.skinFile??null;
    if (hotReloadTimer) clearTimeout(hotReloadTimer);
    hotReloadTimer = null;
    undoSkins = [];
    redoSkins = [];
    lastControl = null;
    sketch = false;
    if (designerMode === "player_page") designerMode = "mod_menu";
    const mySeq = ++loadSeq;
    sampleJson = "";
    inspectError = "";
    statusNote = "";
    selectedWidgetKey = null;
    selectedDecorationId = null;

    if (!mod) {
      panels = [];
      panelSource = "none";
      activePanelId = null;
      skinAssets = [];
      modAssets = [];
      sampleJson=draft?.ui===undefined ? generateUiJson(createModDesign("photo","photo",[])) : "";
      uiJsonText=draft?.ui??sampleJson;
      uiJsonExists=true;
      designerMode="custom_ui";
      uiJsonSaved = "";
      loadingPanels = false;
      loadedKey = key;
      return;
    }

    loadingPanels = true;
    try {
      let loadedSkin: BsxUiSkin | null = null;
      if (store.game) {
        try {
          const rawDisk = await api.bsxUiSkinLoadDisk(store.game, mod.owner);
          if (rawDisk) loadedSkin = parseSkinJson(rawDisk, mod.owner);
        } catch {
          // ignore disk read miss
        }
      }

      let gotPanels: UiPanelSnapshot[] = [];
      let src: "live" | "offline" | "none" = "none";
      let errMsg = "";
      try {
        const liveRes = await api.bsxUiPanels(mod.owner);
        if (liveRes.ok) {
          liveConnected = true;
          gotPanels = liveRes.panels ?? [];
          if (gotPanels.length > 0) src = "live";
        }
        if (!loadedSkin) {
          try {
            const liveSkinRes = await api.bsxUiSkinGet(mod.owner);
            if (liveSkinRes.ok && liveSkinRes.found && liveSkinRes.skin) {
              const raw = typeof liveSkinRes.skin === "string"
                ? liveSkinRes.skin
                : JSON.stringify(liveSkinRes.skin);
              loadedSkin = parseSkinJson(raw, mod.owner);
            }
          } catch {
            // ignore
          }
        }
      } catch {
        liveConnected = false;
      }

      // Choosing a location for textures should not execute a script from
      // that directory. Explicit Open or Refresh can inspect its panels.
      if (savedCopy===undefined && gotPanels.length === 0 && mod.folder) {
        try {
          const offRes = await api.bsxInspectModUiOffline(
            mod.folder,
            store.settings.sdk ?? null,
            language(),
          );
          if (offRes.ok && (offRes.panels?.length ?? 0) > 0) {
            gotPanels = offRes.panels;
            src = "offline";
          } else if (offRes.error) {
            errMsg = offRes.error;
          }
        } catch (e) {
          errMsg = String(e);
        }
      }

      let hasUi = savedCopy!==undefined;
      let uiRaw = savedCopy??"";
      if (!hasUi && mod.folder) {
        try {
          const flist = await api.scripterListFiles(mod.folder);
          const uiRel = flist.find((f) => f.toLowerCase() === "ui.json");
          if (uiRel) {
            uiRaw = await api.scripterReadFile(mod.folder, uiRel);
            hasUi = true;
          }
        } catch {
          // ignore
        }
      }

      const [nextSkinAssets, nextModAssets] = await Promise.all([
        store.game
          ? api.bsxUiAssetList({ scope: "skin", gameDir: store.game, owner: mod.owner }).catch(() => [] as UiAssetEntry[])
          : Promise.resolve([] as UiAssetEntry[]),
        mod.folder
          ? api.bsxUiAssetList({ scope: "mod", modDir: mod.folder }).catch(() => [] as UiAssetEntry[])
          : Promise.resolve([] as UiAssetEntry[]),
      ]);

      const starterPage=defaultPlayerPage(mod.owner,gotPanels);
      const showExample = savedCopy===undefined && draft?.ui===undefined && !!starterPage && (!hasUi || await isOldStarter(uiRaw));
      if (mySeq !== loadSeq) return;

      panels = gotPanels;
      panelSource = gotPanels.length > 0 ? src : "none";
      activePanelId = gotPanels[0]?.panel_id ?? null;
      inspectError = gotPanels.length === 0 ? errMsg : "";

      const finalSkin = loadedSkin ?? createDefaultSkin(mod.owner);
      skin = draft?.skin ? parseSkinJson(draft.skin, mod.owner) : finalSkin;
      savedSkinJson = serializeSkinJson(finalSkin);
      if (hasPage) activePanelId = null;

      skinAssets = nextSkinAssets;
      modAssets = nextModAssets;

      // An example is a view-only starting point until the first edit. Keep
      // the actual file as the expected contents for the save conflict check.
      sampleJson = showExample && starterPage ? generateUiJson(mod.owner==="crimson_frame"
        ? createModDesign("photo",mod.owner,gotPanels) : starterPage) : "";
      uiJsonExists = hasUi || draft?.ui !== undefined || showExample;
      // Keep the mounted canvas (selection, history, zoom and Assets tab)
      // while associating a standalone design with its first folder.
      if (savedCopy===undefined) uiJsonText = draft?.ui ?? (sampleJson || uiRaw);
      uiJsonSaved = savedCopy ?? draft?.base ?? uiRaw;
      loadedKey = key;
    } finally {
      if (mySeq === loadSeq) { loadingPanels = false; openingCopy=false; }
    }
  }

  async function pickCustomModFolder() {
    const dir = await pickFolder(t("Open folder"), activeMod?.folder ?? store.game);
    if (!dir) return;
    customFolder = dir;
    selectedOwner = dir;
    await inspectActiveMod();
  }

  function handleModSelectChange(val: string) {
    selectedOwner = val;
    void inspectActiveMod();
  }

  function handleSelectModFromHub(owner: string) {
    const hit = modOptions.find((m) => m.owner.toLowerCase() === owner.toLowerCase());
    if (hit) handleModSelectChange(hit.folder ?? hit.owner);
  }

  // ---------- Custom UI (ui.json) Mode Handlers ----------

  function scaffoldWidgetToNode(w: UiWidgetSnapshot, owner: string, used: Set<string>): UiNode | null {
    const k = w.kind_name;
    const cleanLabel = stripImGuiId(w.label).trim();
    const bindRef = owner ? `${owner}::${w.key}` : w.key;
    const stem = cleanLabel || k;
    if (k === "checkbox") {
      return { id: uniqueUiId(`chk_${stem}`, used), kind: "checkbox", label: cleanLabel || "Option", bind_widget: bindRef, default_value: Boolean(w.bool_value) };
    }
    if (k === "slider" || k === "drag_float") {
      const min = w.min_value ?? 0;
      const max = w.max_value !== undefined && w.max_value > min ? w.max_value : min + 1;
      const span = Math.abs(max - min);
      return {
        id: uniqueUiId(`sld_${stem}`, used),
        kind: "slider",
        label: cleanLabel || "Value",
        bind_widget: bindRef,
        min,
        max,
        step: span >= 50 ? 1 : span >= 10 ? 0.1 : 0.01,
        format: span >= 50 ? "%.0f" : span >= 10 ? "%.1f" : "%.2f",
        default_value: w.float_value ?? min,
      };
    }
    if (k === "combo") {
      const opts = w.items && w.items.length > 0 ? [...w.items] : ["Default"];
      const idx = typeof w.int_value === "number" && w.int_value >= 0 && w.int_value < opts.length ? w.int_value : 0;
      return { id: uniqueUiId(`drp_${stem}`, used), kind: "dropdown", label: cleanLabel || "Select", bind_widget: bindRef, options: opts, default_value: opts[idx] ?? opts[0] };
    }
    if (k === "listbox") {
      return { id: uniqueUiId(`lst_${stem}`, used), kind: "listbox", label: cleanLabel || "List", bind_widget: bindRef, options: w.items ? [...w.items] : [], show_search: true, h: 168 };
    }
    if (k === "button") {
      return { id: uniqueUiId(`btn_${stem}`, used), kind: "button", label: cleanLabel || "Action", variant: "secondary", action: uniqueUiId(`act_${stem}`, new Set()), action_widget: bindRef };
    }
    if (k === "hotkey") {
      return { id: uniqueUiId(`hk_${stem}`, used), kind: "hotkey", label: cleanLabel || "Hotkey", bind_widget: bindRef, default_value: w.text_value || "f8" };
    }
    if (k === "color") {
      return { id: uniqueUiId(`clr_${stem}`, used), kind: "color", label: cleanLabel || "Color", bind_widget: bindRef, default_value: w.color || "#F04B60FF" };
    }
    if (k === "input_text" || k === "multiline") {
      return { id: uniqueUiId(`inp_${stem}`, used), kind: "input", label: cleanLabel || "Input", bind_widget: bindRef, placeholder: cleanLabel || "Enter text...", default_value: w.text_value ?? "" };
    }
    if (k === "text" || k === "text_wrapped" || k === "colored_text") {
      const txt = cleanLabel || w.text_value || "";
      return txt ? { id: uniqueUiId(`lbl_${stem}`, used), kind: "label", text: txt, bind_widget: bindRef } : null;
    }
    if (k === "separator_text") {
      return { id: uniqueUiId(`div_${stem}`, used), kind: "divider", ...(cleanLabel ? { label: cleanLabel } : {}) };
    }
    return null;
  }

  function convertParsedToNodes(nodes: ParsedNode[], owner: string, used: Set<string>): UiNode[] {
    const out: UiNode[] = [];
    const control = (leaf: {widget: UiWidgetSnapshot; tooltip?: string}) => {
      const node = scaffoldWidgetToNode(leaf.widget, owner, used);
      if (node && leaf.tooltip) node.tooltip = leaf.tooltip;
      return node;
    };
    for (const pn of nodes) {
      if (pn.type === "leaf") {
        const n = control(pn);
        if (n) out.push(n);
      } else if (pn.type === "inline_row") {
        const kids = pn.items.map(control).filter((x): x is UiNode => x !== null);
        if (kids.length === 1) out.push(kids[0]);
        else if (kids.length > 1) out.push({ id: uniqueUiId("row", used), kind: "row", spacing: 6, min_column_width: sectionWidth ? 150 : 0, children: kids });
      } else if (pn.type === "section" || pn.type === "tree") {
        const title = stripImGuiId(pn.widget.label).trim() || "Section";
        const kids = convertParsedToNodes(pn.children, owner, used);
        if (kids.length > 0) {
          out.push({ id: uniqueUiId(`sec_${title}`, used), kind: "section", title, collapsible: true, default_open: pn.defaultOpen, children: kids });
        }
      } else if (pn.type === "tab_bar") {
        const tabs = pn.tabs.map((tb) => ({
          id: uniqueUiId(`tab_${stripImGuiId(tb.widget.label) || "tab"}`, used),
          kind: "tab" as const,
          title: stripImGuiId(tb.widget.label).trim() || "Tab",
          children: convertParsedToNodes(tb.children, owner, used),
        }));
        if (tabs.length > 0) {
          const tid = uniqueUiId("tabs", used);
          out.push({ id: tid, kind: "tabs", bind: `${tid}_active`, children: tabs });
        }
      } else if (pn.type === "child") {
        const kids = convertParsedToNodes(pn.children, owner, used);
        if (kids.length > 0) out.push({ id: uniqueUiId("scroll", used), kind: "scroll", max_height: Math.max(80, Math.round(pn.height || 160)), children: kids });
      } else if (pn.type === "disabled") {
        out.push(...convertParsedToNodes(pn.children, owner, used));
      } else if (pn.type === "form") {
        for (const r of pn.rows) out.push(...convertParsedToNodes(r.children, owner, used));
      }
    }
    return groupPanelSections(out, used, sectionWidth);
  }

  function startCustomDesign(raw:string) {
    if (loadingPanels || uiJsonBusy) return;
    if (!uiJsonExists) {
      uiJsonText = raw;
      uiJsonSaved = "";
      uiJsonExists = true;
    }
    designerMode = "custom_ui";
  }

  async function createStarterCustomUi(importActivePanel = false) {
    const mod = activeMod;
    if (!mod?.folder) {
      store.toast("Open a mod folder first to create ui.json.", "error");
      return;
    }
    uiJsonBusy = true;
    try {
      const doc = createStarterUiDocument(mod.owner, mod.name, "cdal_dark");
      if (importActivePanel && panels.length > 0) {
        const panel = panels.find((p) => p.panel_id === activePanelId) ?? panels[0];
        const used = new Set<string>();
        const title = stripImGuiId(panel.title).trim() || mod.name;
        const nodes = convertParsedToNodes(parsePanelLayout(panel.widgets), panel.owner || mod.owner, used);
        doc.replace_default_ui = true;
        doc.surfaces = [
          {
            id: uniqueUiId(`panel_${title}`, used),
            kind: "window",
            title,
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
            children: nodes.length > 0 ? nodes : [{ id: uniqueUiId("heading", used), kind: "heading", text: title, level: 2 }],
          },
        ];
      }
      const starter = generateUiJson(doc);
      uiJsonExists = true;
      uiJsonText = starter;
      uiJsonSaved = "";
      sampleJson = "";
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      uiJsonBusy = false;
    }
  }

  async function saveCopy() {
    if (uiJsonBusy || loadingPanels) return;
    const seq=loadSeq;
    const standalone=!activeMod;
    uiJsonBusy=true;
    try {
      const dir=await pickFolder(standalone ? "Save and open a new ui.json in this folder"
        : "Save a new ui.json in this folder", activeMod?.folder ?? store.game);
      if (!dir || seq!==loadSeq) return;
      const json=uiJsonText;
      await api.bsxDesignerSave(dir,"ui.json",null,json);
      if (standalone && seq===loadSeq) {
        uiJsonSaved=json;
        sampleJson="";
        customFolder=dir;
        selectedOwner=dir;
        await inspectActiveMod(json);
      }
      store.toast(`Saved ${dir}/ui.json`);
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      uiJsonBusy=false;
    }
  }

  async function saveUiJsonFile() {
    const mod = activeMod;
    if (!mod?.folder || !uiJsonExists || uiJsonBusy) return;
    uiJsonBusy = true;
    try {
      const json = uiJsonText;
      const seq = loadSeq;
      await api.bsxDesignerSave(mod.folder, "ui.json", uiJsonSaved || null, json);
      if (seq !== loadSeq) return;
      uiJsonSaved = json;
      sampleJson = "";
      store.toast(`Saved ${mod.owner}/ui.json`);
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      uiJsonBusy = false;
    }
  }

  async function pushCustomUiLive(
    uiJson: string,
    previewState: Record<string, unknown>,
    activeSurfaceId: string,
  ): Promise<{ ok: boolean; error?: string }> {
    const mod = activeMod;
    try {
      const parsed = parseUiDocument(uiJson);
      const docId = cleanSkinOwner(parsed.doc?.id || mod?.owner || "main");
      const showSurface = activeSurfaceId?.trim() || parsed.doc?.surfaces?.[0]?.id || null;
      const res = await api.bsxCustomUiPush({
        owner: mod?.owner ?? null,
        docId,
        uiJson,
        state: previewState && Object.keys(previewState).length ? previewState : null,
        showSurface,
      });
      if (!res.connected || !res.ok) {
        const err = res.error ?? "Live UI push failed (check [Lua] DevMode=1 and [Overlay] Enabled=1).";
        store.toast(err, "error");
        return { ok: false, error: err };
      }
      liveConnected = true;
      store.toast(`Pushed live UI "${res.doc_id}" to game`);
      return { ok: true };
    } catch (e) {
      const err = String(e);
      store.toast(err, "error");
      return { ok: false, error: err };
    }
  }

  async function handleGenerateCustomUiLua(luaCode: string) {
    const mod = activeMod;
    if (!mod?.folder) return;
    try {
      const file = await api.bsxDesignerCreateBinding(mod.folder, luaCode);
      store.toast(file === "main.lua"
        ? "Binding ready in main.lua. Save ui.json alongside it."
        : 'Binding ready in ui_binding.lua. Add require("ui_binding") in main.lua to load it.');
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  function optNum(raw: string): number | undefined {
    if (!raw.trim()) return undefined;
    const n = Number(raw);
    return Number.isFinite(n) ? n : undefined;
  }

  function numOr(raw: string, fallback: number): number {
    if (!raw.trim()) return fallback;
    const n = Number(raw);
    return Number.isFinite(n) ? n : fallback;
  }

  onMount(() => {
    const pending = store.pendingUiDesignerMod;
    store.pendingUiDesignerMod = null;
    void loadModList(pending);
  });

  $effect(() => {
    const pending = store.pendingUiDesignerMod;
    if (!pending) return;
    store.pendingUiDesignerMod = null;
    void loadModList(pending);
  });

  $effect(() => {
    const g = store.game;
    if (g && g !== loadedForGame) {
      void loadModList(activeMod?.folder ?? activeMod?.owner);
    }
  });

  onDestroy(() => {
    ++loadSeq;
    if (hotReloadTimer) {
      clearTimeout(hotReloadTimer);
      hotReloadTimer = null;
    }
  });
</script>

{#snippet skinColorRow(label: string, key: keyof BsxSkinStyle, fallback: string)}
  {@const raw = typeof skin.style[key] === "string" ? (skin.style[key] as string) : fallback}
  {@const parsed = parseHexColor(raw, fallback)}
  <div class="ud-col-row">
    <span class="ud-lbl">{label}</span>
    <div class="ud-col-ctrls">
      <input
        type="color"
        class="ud-color-pick"
        value={parsed.hex6}
        oninput={(e) => setStyleField(key, composeHexAlpha((e.currentTarget as HTMLInputElement).value, parsed.alpha))}
      />
      <input
        type="text"
        class="mono ud-hex-inp"
        value={raw}
        onchange={(e) => {
          const v = (e.currentTarget as HTMLInputElement).value.trim();
          if (v) setStyleField(key, v);
        }}
      />
      <input
        type="range"
        class="ud-alpha-rng"
        min="0"
        max="1"
        step="0.02"
        title={`Alpha: ${Math.round(parsed.alpha * 100)}%`}
        value={parsed.alpha}
        oninput={(e) => setStyleField(key, composeHexAlpha(parsed.hex6, Number((e.currentTarget as HTMLInputElement).value)))}
      />
      <span class="mono ud-alpha-pct">{Math.round(parsed.alpha * 100)}%</span>
    </div>
  </div>
{/snippet}

{#snippet anyColorRow(label: string, value: string | undefined, fallback: string, onSet: (hex: string) => void, onClear?: () => void)}
  {@const parsed = parseHexColor(value, fallback)}
  <div class="ud-col-row">
    <div class="ud-row-between">
      <span class="ud-lbl">{label}</span>
      {#if value && onClear}
        <button type="button" class="link-mini" onclick={onClear}>clear</button>
      {/if}
    </div>
    <div class="ud-col-ctrls">
      <input
        type="color"
        class="ud-color-pick"
        value={parsed.hex6}
        oninput={(e) => onSet(composeHexAlpha((e.currentTarget as HTMLInputElement).value, parsed.alpha))}
      />
      <input
        type="text"
        class="mono ud-hex-inp"
        value={value ?? ""}
        placeholder={fallback}
        onchange={(e) => {
          const v = (e.currentTarget as HTMLInputElement).value.trim();
          if (!v && onClear) onClear();
          else if (v) onSet(v);
        }}
      />
      <input
        type="range"
        class="ud-alpha-rng"
        min="0"
        max="1"
        step="0.02"
        title={`Alpha: ${Math.round(parsed.alpha * 100)}%`}
        value={parsed.alpha}
        oninput={(e) => onSet(composeHexAlpha(parsed.hex6, Number((e.currentTarget as HTMLInputElement).value)))}
      />
      <span class="mono ud-alpha-pct">{Math.round(parsed.alpha * 100)}%</span>
    </div>
  </div>
{/snippet}

{#snippet skinAssetSelect(label: string, value: string | undefined, onAssign: (rel: string) => void, onClear: () => void)}
  {@const thumb = resolveSkinThumb(value)}
  <div class="ud-asset-pick">
    <div class="ud-row-between">
      <span class="ud-lbl">{label}</span>
      <div class="ud-inline-acts">
        <button
          type="button"
          class="small"
          disabled={!store.game || !activeMod || skinAssetsBusy}
          onclick={() => void importSkinAsset((entry) => onAssign(entry.rel_path))}
        >
          Import
        </button>
        {#if value}
          <button type="button" class="link-mini" onclick={onClear}>clear</button>
        {/if}
      </div>
    </div>
    <div class="ud-asset-row">
      {#if thumb}
        <img class="ud-asset-mini" src={thumb} alt={value ?? ""} />
      {:else}
        <div class="ud-asset-mini empty mono">IMG</div>
      {/if}
      <select
        class="ud-asset-sel mono"
        value={value ?? ""}
        onchange={(e) => {
          const v = (e.currentTarget as HTMLSelectElement).value;
          if (v) onAssign(v);
          else onClear();
        }}
      >
        <option value="">(none)</option>
        {#if value && !skinAssets.some((a) => a.rel_path === value)}
          <option value={value}>{value}</option>
        {/if}
        {#each skinAssets as a (a.rel_path)}
          <option value={a.rel_path}>{a.name}</option>
        {/each}
      </select>
    </div>
  </div>
{/snippet}

<svelte:window onkeydown={menuKeys}/>
<div class="ud-page">
  <div class="ud-topbar">
    <div class="ud-tb-group">
      <button class="ud-workspace-toggle" type="button" aria-pressed={store.designerWorkspace}
        aria-label={store.designerWorkspace ? "Show Companion navigation" : "Hide Companion navigation"}
        title={store.designerWorkspace ? "Show Companion navigation" : "Hide Companion navigation"}
        onclick={()=>store.designerWorkspace=!store.designerWorkspace}>
        <Icon name="layout" size={16}/>
        {#if store.designerWorkspace}<span>{t("UI Designer")}</span>{/if}
      </button>
      <select
        class="ud-mod-select"
        aria-label={t("UI Designer")}
        value={activeMod ? (activeMod.folder ?? activeMod.owner) : "@standalone"}
        onchange={(e) => handleModSelectChange((e.currentTarget as HTMLSelectElement).value)}
      >
        <option value="@standalone">Standalone design</option>
        {#if modOptions.length}
          {#each modOptions as m (m.folder ?? m.owner)}
            <option value={m.folder ?? m.owner} title={m.owner}>{m.name}</option>
          {/each}
        {/if}
      </select>

      <button type="button" class="small" onclick={() => void pickCustomModFolder()} title={t("Open folder")}>
        <Icon name="folder" size={13} />
        <span class="ud-hide-narrow">{t("Open folder")}</span>
      </button>

      <button type="button" class="small" disabled={loadingPanels} onclick={() => void loadModList(activeMod?.folder ?? activeMod?.owner)} title={t("Refresh")}>
        <Icon name="refresh" size={13} />
      </button>

      <button type="button" class="small" title="Designer MCP server and local drafts" onclick={showMcp}>MCP</button>
      <div class="ud-sep-v"></div>

      <div class="seg">
        <button type="button" class:on={designerMode === "mod_menu"} onclick={() => (designerMode = "mod_menu")}>
          Mod Menu
        </button>
        {#if activeMod}
          <button type="button" class:on={designerMode === "player_page"} disabled={loadingPanels}
            title="Edit the first tab in the hub or the standalone window. Original panels remain available." onclick={()=>editPlayerPage()}>
            Player page
          </button>
        {/if}
        <button type="button" class:on={designerMode === "custom_ui"} onclick={() => (designerMode = "custom_ui")}>
          Custom UI
        </button>
      </div>

      {#if designerMode === "mod_menu"}
        {#if loadingPanels}
          <span class="pill plain"><span class="spin"></span> Loading</span>
        {:else if panelSource === "live"}
          <span class="pill ok" title="Connected live via BSX DevBridge">Live</span>
        {:else if panelSource === "offline"}
          <span class="pill plain" title="Inspected offline via bsx-lua-run">Offline</span>
        {:else}
          <span class="pill warn" title="No active BSX UI panels detected">No panels</span>
        {/if}
      {/if}
    </div>

    <div class="ud-tb-group ud-tb-right">
      {#if designerMode !== "custom_ui"}
        {#if designerMode === "mod_menu"}
        <div class="seg">
          <button type="button" disabled={!undoSkins.length} title="Undo (Ctrl+Z)" onclick={() => historyStep(false)}>Undo</button>
          <button type="button" disabled={!redoSkins.length} title="Redo (Ctrl+Y)" onclick={() => historyStep(true)}>Redo</button>
        </div>
        {:else}
          <button type="button" class="small" onclick={() => {
            mutateSkin(d => d.player_page = false);
            activePanelId = panels[0]?.panel_id ?? null;
            designerMode = "mod_menu";
          }}>Use original panels</button>
        {/if}
        <label class="ud-hot-toggle" title="Auto-save BSX/ui_skins/<owner>.json and push live on every edit (~150ms debounce)">
          <input type="checkbox" bind:checked={liveHotReload} />
          <span>Live Hot-Reload</span>
        </label>

        <button
          type="button"
          class="small"
          class:primary={skinDirty}
          disabled={!activeMod || !!publishing || loadingPanels}
          onclick={() => void sendSkin("save")}
        >
          <span>{publishing === "save" ? "Saving..." : skinDirty ? "Save skin •" : "Save skin"}</span>
        </button>

        <button
          type="button"
          class="small"
          disabled={!activeMod || !!publishing || loadingPanels}
          title="Save the skin and update BSX Overlay. Older Lua hosts use the overlay’s file reload."
          onclick={() => void sendSkin("push")}
        >
          <Icon name="play" size={12} />
          <span>{publishing === "push" ? "Pushing..." : "Push Live"}</span>
        </button>

        <button
          type="button"
          class="small"
          disabled={!activeMod}
          title="Reset to the mod’s original style"
          onclick={() => { designerMode="mod_menu"; activePanelId=null; void resetSkinToDefault(); }}
        >
          <span>{t("Reset")}</span>
        </button>
      {:else if uiJsonExists && !activeMod?.folder}
        <button type="button" class="small" onclick={async () => {
          try { await navigator.clipboard.writeText(uiJsonText); store.toast("Copied ui.json"); }
          catch { store.toast("Open Code to copy the JSON.", "error"); }
        }}>Copy ui.json</button>
        <button type="button" class="primary" disabled={uiJsonBusy}
          title="Save the design in a folder and enable texture imports" onclick={()=>void saveCopy()}>Save as…</button>
      {:else if uiJsonExists}
        {#if isSample}
          <span class="sample-note">Unsaved example</span>
          {#if uiJsonSaved}
            <button type="button" class="small" title="Open the previous starter, still on disk"
              onclick={()=>{uiJsonText=uiJsonSaved; sampleJson="";}}>Original</button>
          {/if}
        {/if}
        <button type="button" class="small" title="Save a copy in another folder" onclick={()=>void saveCopy()}>Save as…</button>
        <button
          type="button"
          class="small"
          class:primary={uiJsonDirty || isSample}
          disabled={(!uiJsonDirty && !isSample) || uiJsonBusy}
          onclick={() => void saveUiJsonFile()}
        >
          <span>{uiJsonBusy ? "Saving..." : uiJsonDirty ? `${t("Save")} ui.json *` : `${t("Save")} ui.json`}</span>
        </button>
      {/if}
    </div>
  </div>

  <dialog class="mcp" bind:this={mcpDialog} aria-labelledby="mcp-title">
    <div class="mcp-head"><h2 id="mcp-title">Designer MCP</h2><button type="button" onclick={()=>mcpDialog.close()}>Close</button></div>
    <p>Copy this stdio configuration into your MCP client. Start with <code>ui_catalog</code> or <code>ui_open</code>. Use <code>ui_render</code> to inspect the native result.</p>
    <textarea readonly rows="10" aria-label="MCP configuration" class="mono" value={mcpConfig} onfocus={e=>e.currentTarget.select()}></textarea>
    <div class="mcp-head">
      <button type="button" class="primary" onclick={async()=>{
        try{await navigator.clipboard.writeText(mcpConfig);mcpNote="Configuration copied.";}
        catch{mcpNote="Select the configuration and press Ctrl+C.";}
      }}>Copy configuration</button>
      <small>{mcpCommand?"Bundled server":"Use cdal-studio from PATH"}</small>
    </div>
    {#if activeMod?.folder}
      <h3>Local drafts</h3>
      <p>Each session has its own undo history. Use <code>ui_save</code> before opening the file here. Loading a skin pauses Live Hot-Reload.</p>
      <div class="mcp-files">
        <button type="button" disabled={uiJsonDirty || loadingPanels || mcpBusy} onclick={()=>readDraft("ui.json")}>Load ui.json</button>
        <button type="button" disabled={loadingPanels || mcpBusy} onclick={()=>readDraft("skin.json")}>Load skin.json</button>
        <button type="button" disabled={loadingPanels || mcpBusy} onclick={exportSkinDraft}>Export skin.json</button>
      </div>
      {#if uiJsonDirty}<p>Save or undo your UI changes before loading another ui.json.</p>{/if}
    {:else}
      <p>Open a mod folder to enable file access. This configuration keeps edits in memory.</p>
    {/if}
    {#if mcpNote}<p role="status">{mcpNote}</p>{/if}
  </dialog>
  <!-- ==================== WORKSPACE ==================== -->
  {#if designerMode === "mod_menu"}
    <div class="ud-workspace">
      <!-- LEFT PANE: MOD CONTROLS -->
      <aside class="ud-left">
        <div class="ud-pane-head">
          <span>Mod {t("Controls")}</span>
          <span class="mono ud-head-meta">
            {allControlRows.length}{hiddenCount > 0 ? ` (${hiddenCount} hidden)` : ""}
          </span>
        </div>

        <div class="ud-search-box">
          <input
            type="text"
            class="ud-search-inp"
            placeholder={`${t("Search")}...`}
            bind:value={controlFilter}
          />
        </div>

        {#if hasPage}
          <button class="show-page" class:on={activePanelId===null}
            onclick={()=>{activePanelId=null;selectedWidgetKey=null;}}>
            <Icon name="layout" size={15}/>Player controls
          </button>
        {/if}
        <div class="ud-tree-scroll">
          {#if loadingPanels}
            <div class="ud-empty-pane">Inspecting mod UI...</div>
          {:else if groupedControls.length === 0}
            <div class="ud-empty-pane">
              {panels.length === 0
                ? "No retained BSX UI panels found for this mod."
                : "No controls match your filter."}
            </div>
          {:else}
            {#each groupedControls as group (group.panelId)}
              <button
                type="button"
                class="ud-panel-hdr"
                class:on={activePanelId === group.panelId}
                onclick={() => (activePanelId = group.panelId)}
              >
                <span class="ud-panel-name">{group.panelTitle}</span>
                <span class="mono ud-panel-cnt">{group.rows.length}</span>
              </button>

              {#each group.rows as row (row.widget.key)}
                {@const hidden = isWidgetHidden(row.widget.key)}
                {@const customized = hasWidgetCustomization(row.widget.key)}
                {@const isSel = selectedWidgetKey === row.widget.key}
                {@const effectiveLbl = skin.widgets[row.widget.key]?.label || row.displayLabel}
                <div
                  class="ud-ctrl-row"
                  class:on={isSel}
                  class:is-hidden={hidden}
                  style={`padding-left:${6 + row.depth * 10}px;`}
                >
                  <button
                    type="button"
                    class="ud-ctrl-sel"
                    title={row.widget.key}
                    onclick={() => handleSelectWidget(row.widget.key, row.panelId)}
                  >
                    <span class="ud-tag mono" class:is-container={row.isContainer}>
                      {kindShortTag(row.widget.kind_name)}
                    </span>
                    <span class="ud-ctrl-name">{effectiveLbl}</span>
                    {#if customized}
                      <span class="ud-mod-dot" title="Customized"></span>
                    {/if}
                  </button>
                  <button
                    type="button"
                    class="ud-eye-btn"
                    class:off={hidden}
                    title={hidden ? "Show control" : t("Hide")}
                    onclick={(e) => toggleWidgetHidden(row.widget.key, e)}
                  >
                    <Icon name={hidden ? "eyeOff" : "eye"} size={13} />
                  </button>
                </div>
              {/each}
            {/each}
          {/if}
        </div>

        <div class="ud-left-foot">
          <label class="ud-inline-chk">
            <input type="checkbox" bind:checked={showHiddenControls} />
            <span>Show hidden on canvas</span>
          </label>
        </div>
      </aside>

      <!-- CENTER CANVAS: 1:1 BSX OVERLAY PREVIEW + 100% NATIVE ENGINE SNAPSHOT -->
      <main class="ud-center">
        {#if inspectError && panels.length === 0}
          <div class="ud-info-strip warn">
            <span class="ud-info-txt">{inspectError}</span>
            {#if uiJsonExists}
              <button type="button" class="small" onclick={() => (designerMode = "custom_ui")}>
                Open Custom UI (ui.json)
              </button>
            {/if}
          </div>
        {:else if statusNote}
          <div class="ud-info-strip">
            <span class="mono ud-info-txt">{statusNote}</span>
          </div>
        {/if}

        {#if !activeMod}
          <div class="ud-intro">
            <h2>Design a mod menu</h2>
            <p>Open a BSX script folder to inspect its controls and design a player view.</p>
            <button type="button" class="primary" onclick={() => void pickCustomModFolder()}>Open folder</button>
            <button type="button" onclick={()=>designerMode="custom_ui"}>Custom UI</button>
          </div>
        {:else if loadingPanels}
          <div class="ud-intro">Reading mod panels…</div>
        {:else if !sketch}
          <OverlayCanvas
            context={JSON.stringify([activeMod.owner,activePanelId,isSolo])}
            revision={JSON.stringify([currentSkinJson,panels,skinAssets.map(a=>a.rel_path)])}
            solo={isSolo}
            request={(params) => requestModMenuEngineSnap({...params,mode:isSolo?"solo":"hub",activePanelId})}
            selected={(h)=> h.kind==="widget" ? h.id===selectedWidgetKey && h.parent===String(activePanelId)
              : h.kind==="art" ? h.id===selectedDecorationId : h.kind==="window" && inspectorTab==="window"}
            select={selectMenuItem}
            deferPick={(h)=>h.kind==="node" || h.kind==="group"}
            canPick={h=>!(h.kind==="node" || h.kind==="group") || !skin.player_page || !skin.player_page.surfaces[0] || !isLocked(skin.player_page.surfaces[0],h.id)}
            movable={(h)=>(h.kind==="widget" && canOffset(h.id)) || h.kind==="art" || h.kind==="window" || h.kind==="node" || h.kind==="group"}
            resizable={(h)=>h.kind==="art" || h.kind==="window" || (h.kind==="widget" && /^(button|hotkey|slider|combo|drag_float|input_text|multiline|progress|color_picker):/.test(h.id))}
            edit={adjustMenuItem}
            onFallback={()=>sketch=true}
          />
        {:else}
        <button onclick={()=>sketch=false}>Sketch only · Return to native preview</button>
        <ModMenuPreview
          owner={activeMod?.owner ?? ""}
          modTitle={activeMod?.name ?? ""}
          {panels}
          {skin}
          {activePanelId}
          {selectedWidgetKey}
          {showHiddenControls}
          installedMods={installedModRows}
          onSelectMod={handleSelectModFromHub}
          assetUrls={skinAssetUrls}
          {selectedDecorationId}
          onSelectDecoration={(id) => {
            selectedDecorationId = id;
            if (id) {
              selectedWidgetKey = null;
              inspectorTab = "art";
            }
          }}
          onMoveDecoration={(id, x, y) =>
            updateDecoration(id, (dec) => {
              dec.x = Math.round(x);
              dec.y = Math.round(y);
            })}
          onResizeDecoration={(id, w, h) =>
            updateDecoration(id, (dec) => {
              dec.w = Math.max(8, Math.round(w));
              dec.h = Math.max(8, Math.round(h));
            })}
          onResizeWindow={(w, h) =>
            mutateSkin((d) => {
              d.enabled = true;
              d.window.w = Math.max(220, Math.min(7680, Math.round(w)));
              d.window.h = Math.max(160, Math.min(4320, Math.round(h)));
            })}
          onMoveWindow={(x, y) =>
            mutateSkin((d) => {
              d.enabled = true;
              d.window.x = Math.max(0, Math.round(x));
              d.window.y = Math.max(0, Math.round(y));
            })}
          onSelectPanel={(id) => (activePanelId = id)}
          onSelectWidget={handleSelectWidget}
          onRequestEngineSnap={requestModMenuEngineSnap}
        />
        {/if}
      </main>

      <!-- RIGHT PANE: STYLE, WINDOW, ART & HUD, CONTROL INSPECTOR -->
      <aside class="ud-right">
        <div class="ud-ins-tabs">
          <button type="button" class="ud-ins-tab" class:on={inspectorTab === "style"} onclick={() => (inspectorTab = "style")}>
            Style
          </button>
          <button type="button" class="ud-ins-tab" class:on={inspectorTab === "window"} onclick={() => (inspectorTab = "window")}>
            Window
          </button>
          <button type="button" class="ud-ins-tab" class:on={inspectorTab === "art"} onclick={() => (inspectorTab = "art")}>
            Art &amp; HUD
          </button>
          <button type="button" class="ud-ins-tab" class:on={inspectorTab === "control"} onclick={() => (inspectorTab = "control")}>
            Control
          </button>
        </div>

        <div class="ud-ins-body" bind:this={inspectorEl}>
          {#if inspectorTab === "style"}
            <div class="ud-box">
              <label class="ud-inline-chk">
                <input
                  type="checkbox"
                  checked={skin.enabled}
                  onchange={(e) =>
                    mutateSkin((d) => {
                      d.enabled = (e.currentTarget as HTMLInputElement).checked;
                    })}
                />
                <span>Enable custom styling</span>
              </label>
            </div>

            <div class="ud-box">
              <span class="ud-sec-title">Hub header</span>
              {#each [{key:"show_hub_title", label:"Window title"}, {key:"show_brand", label:"Logo and wordmark"}, {key:"show_banner",label:"Mod banner"}] as row}
                {@const key = row.key as "show_hub_title" | "show_brand" | "show_banner"}
                <label class="ud-check"><input type="checkbox" checked={skin.window[key] ?? (key === "show_hub_title")}
                  onchange={(e)=>mutateSkin(d=>{d.enabled=true;d.window[key]=e.currentTarget.checked;})} />{row.label}</label>
                {#if key==="show_hub_title" && skin.window.show_hub_title!==false}
                  <input aria-label="Window title text" maxlength="64" placeholder="CDAL / BSX" value={skin.window.hub_title ?? ""}
                    oninput={(e)=>mutateSkin(d=>{d.enabled=true;d.window.hub_title=e.currentTarget.value.replaceAll("##","");})}/>
                {:else if key==="show_brand" && skin.window.show_brand===true}
                  <input aria-label="Wordmark text" maxlength="64" placeholder="cdal / bsx" value={skin.window.wordmark ?? ""}
                    oninput={(e)=>mutateSkin(d=>{d.enabled=true;d.window.wordmark=e.currentTarget.value;})}/>
                {/if}
              {/each}
              {#if skin.window.show_hub_title===false}<small>Use Esc to close. Drag empty space to move the hub.</small>{/if}
            </div>
            {#if skin.window.show_banner}
            <div class="ud-box">
              <span class="ud-sec-title">Mod banner</span>
              <label class="ud-field">Title
                <input maxlength="64" value={skin.window.heading ?? ""} placeholder={activeMod?.name ?? "Mod name"}
                  oninput={(e)=>mutateSkin(d=>{d.enabled=true;d.window.heading=e.currentTarget.value;})} />
              </label>
              <label class="ud-field">Subtitle
                <input maxlength="128" value={skin.window.subtitle ?? ""} placeholder="Optional description"
                  oninput={(e)=>mutateSkin(d=>{d.enabled=true;d.window.subtitle=e.currentTarget.value;})} />
              </label>
              <label class="ud-field">Emblem
                <select value={skin.window.emblem ?? "sliders"}
                  onchange={(e)=>mutateSkin(d=>{d.enabled=true;d.window.emblem=e.currentTarget.value as typeof d.window.emblem;})}>
                  <option value="sliders">Sliders</option><option value="camera">Camera</option>
                  <option value="compass">Compass</option><option value="spark">Spark</option>
                </select>
              </label>
            </div>
            {/if}
            <div class="ud-box">
              {#if hasPage && playerPage}
                {@const selected=activePalette(playerPage.theme)}
                <label class="ud-field">Player page theme
                  <select value={selected} onchange={e=>setPageTheme(e.currentTarget.value)}>
                    {#if !selected}<option value="" disabled>Custom colors</option>{/if}
                    {#each UI_THEME_PRESETS as preset (preset.id)}
                      <option value={preset.id}>{preset.name}</option>
                    {/each}
                  </select>
                </label>
              {/if}
              <span class="ud-sec-title">Original panel presets</span>
              <div class="ud-preset-grid">
                {#each BSX_SKIN_PRESETS as preset (preset.id)}
                  <button
                    type="button"
                    class="ud-preset-btn"
                    title={preset.tagline}
                    onclick={() => {
                      changeSkin(applySkinPreset(skin, preset.id));
                      if (activePanelId===null && panels.length) activePanelId=panels[0].panel_id;
                    }}
                  >
                    <div class="ud-swatches">
                      {#each preset.swatches as sw}
                        <span class="ud-swatch" style={`background:${sw};`}></span>
                      {/each}
                    </div>
                    <span class="ud-preset-name">{preset.name}</span>
                  </button>
                {/each}
              </div>
            </div>

            <div class="ud-box">
              <span class="ud-sec-title">Original panel colors</span>
              {@render skinColorRow("Window Bg", "window_bg", DEFAULT_SKIN_STYLE.window_bg)}
              {@render skinColorRow("Child Bg", "child_bg", DEFAULT_SKIN_STYLE.child_bg)}
              {@render skinColorRow("Frame Bg", "frame_bg", DEFAULT_SKIN_STYLE.frame_bg)}
              {@render skinColorRow("Header Bg", "header", DEFAULT_SKIN_STYLE.header)}
              {@render skinColorRow("Title Bar", "title_bg", DEFAULT_SKIN_STYLE.title_bg)}
              {@render skinColorRow("Border", "border", DEFAULT_SKIN_STYLE.border)}
              {@render skinColorRow("Text", "text", DEFAULT_SKIN_STYLE.text)}
              {@render skinColorRow("Muted Text", "text_muted", DEFAULT_SKIN_STYLE.text_muted)}
              {@render skinColorRow("Accent", "accent", DEFAULT_SKIN_STYLE.accent)}
              {@render skinColorRow("Check Mark", "check_mark", DEFAULT_SKIN_STYLE.check_mark)}
              {@render skinColorRow("Slider Grab", "slider_grab", DEFAULT_SKIN_STYLE.slider_grab)}
              {@render skinColorRow("Tab Bg", "tab", DEFAULT_SKIN_STYLE.tab)}
            </div>

            <div class="ud-box">
              <span class="ud-sec-title">Corners, Borders &amp; Spacing</span>

              <label class="ud-slider-field">
                <span class="ud-row-between">
                  <span class="ud-lbl">Row dividers</span>
                  <span class="mono ud-val">{skin.style.row_divider_opacity === 0 ? "Off" : Math.round((skin.style.row_divider_opacity ?? DEFAULT_SKIN_STYLE.row_divider_opacity) * 100) + "%"}</span>
                </span>
                <input type="range" min="0" max="1" step="0.05"
                  value={skin.style.row_divider_opacity ?? DEFAULT_SKIN_STYLE.row_divider_opacity}
                  oninput={(e) => setStyleField("row_divider_opacity", Number(e.currentTarget.value))} />
              </label>

              <div class="ud-slider-field">
                <div class="ud-row-between">
                  <span class="ud-lbl">Corner Radius</span>
                  <span class="mono ud-val">{skin.style.radius ?? DEFAULT_SKIN_STYLE.radius}px</span>
                </div>
                <input
                  type="range"
                  min="0"
                  max="16"
                  step="1"
                  value={skin.style.radius ?? DEFAULT_SKIN_STYLE.radius}
                  oninput={(e) => setStyleField("radius", Number((e.currentTarget as HTMLInputElement).value))}
                />
              </div>

              <div class="ud-slider-field">
                <div class="ud-row-between">
                  <span class="ud-lbl">Font Scale</span>
                  <span class="mono ud-val">{Math.round((skin.style.font_scale ?? 1.0) * 100)}%</span>
                </div>
                <input
                  type="range"
                  min="0.75"
                  max="1.5"
                  step="0.05"
                  value={skin.style.font_scale ?? 1.0}
                  oninput={(e) => setStyleField("font_scale", Number((e.currentTarget as HTMLInputElement).value))}
                />
              </div>

              <div class="ud-grid-2">
                <label class="ud-field">
                  <span>Border Width</span>
                  <input
                    type="number"
                    min="0"
                    max="4"
                    step="1"
                    value={skin.style.border_width ?? DEFAULT_SKIN_STYLE.border_width}
                    oninput={(e) =>
                      setStyleField("border_width", Math.max(0, Math.min(4, numOr((e.currentTarget as HTMLInputElement).value, 1))))}
                  />
                </label>
                <label class="ud-field">
                  <span>Padding X</span>
                  <input
                    type="number"
                    min="0"
                    max="32"
                    value={skin.style.padding_x ?? DEFAULT_SKIN_STYLE.padding_x}
                    oninput={(e) =>
                      setStyleField("padding_x", Math.max(0, Math.min(32, numOr((e.currentTarget as HTMLInputElement).value, 14))))}
                  />
                </label>
                <label class="ud-field">
                  <span>Padding Y</span>
                  <input
                    type="number"
                    min="0"
                    max="32"
                    value={skin.style.padding_y ?? DEFAULT_SKIN_STYLE.padding_y}
                    oninput={(e) =>
                      setStyleField("padding_y", Math.max(0, Math.min(32, numOr((e.currentTarget as HTMLInputElement).value, 12))))}
                  />
                </label>
                <label class="ud-field">
                  <span>Spacing X</span>
                  <input
                    type="number"
                    min="0"
                    max="24"
                    value={skin.style.spacing_x ?? DEFAULT_SKIN_STYLE.spacing_x}
                    oninput={(e) =>
                      setStyleField("spacing_x", Math.max(0, Math.min(24, numOr((e.currentTarget as HTMLInputElement).value, 8))))}
                  />
                </label>
                <label class="ud-field">
                  <span>Spacing Y</span>
                  <input
                    type="number"
                    min="0"
                    max="24"
                    value={skin.style.spacing_y ?? DEFAULT_SKIN_STYLE.spacing_y}
                    oninput={(e) =>
                      setStyleField("spacing_y", Math.max(0, Math.min(24, numOr((e.currentTarget as HTMLInputElement).value, 6))))}
                  />
                </label>
                <label class="ud-field">
                  <span>Frame Pad X</span>
                  <input
                    type="number"
                    min="0"
                    max="20"
                    value={skin.style.frame_padding_x ?? DEFAULT_SKIN_STYLE.frame_padding_x}
                    oninput={(e) =>
                      setStyleField("frame_padding_x", Math.max(0, Math.min(20, numOr((e.currentTarget as HTMLInputElement).value, 8))))}
                  />
                </label>
                <label class="ud-field">
                  <span>Frame Pad Y</span>
                  <input
                    type="number"
                    min="0"
                    max="16"
                    value={skin.style.frame_padding_y ?? DEFAULT_SKIN_STYLE.frame_padding_y}
                    oninput={(e) =>
                      setStyleField("frame_padding_y", Math.max(0, Math.min(16, numOr((e.currentTarget as HTMLInputElement).value, 5))))}
                  />
                </label>
              </div>
            </div>

          {:else if inspectorTab === "window"}
            <div class="ud-box">
              <span class="ud-sec-title">Window Placement</span>
              <div class="seg ud-full-seg">
                <button type="button" class:on={skin.window.mode === "inherit"} onclick={() => setWindowMode("inherit")}>
                  Inherit
                </button>
                <button type="button" class:on={skin.window.mode === "hub"} onclick={() => setWindowMode("hub")}>
                  In Hub
                </button>
                <button type="button" class:on={skin.window.mode === "solo"} onclick={() => setWindowMode("solo")}>
                  Standalone
                </button>
              </div>
              <div class="ud-hint">
                Standalone keeps every tab in one window. Players can override this default in Mods.
              </div>
            </div>

            <div class="ud-box">
              <span class="ud-sec-title">Mod sections</span>
              <label class="ud-inline-chk">
                <input type="checkbox" checked={sectionWidth > 0}
                  onchange={e=>mutateSkin(d=>{d.enabled=true;d.window.section_min_width=e.currentTarget.checked ? DEFAULT_SECTION_WIDTH : 0;})} />
                <span>Arrange sections in columns</span>
              </label>
              {#if sectionWidth > 0}
                <label class="ud-field">
                  <span>Min column width (px)</span>
                  <input type="number" min="300" max="4096" step="1" value={sectionWidth}
                    onchange={e=>mutateSkin(d=>{
                      d.enabled=true;
                      d.window.section_min_width=Math.round(Math.max(300,Math.min(4096,numOr(e.currentTarget.value,DEFAULT_SECTION_WIDTH))));
                    })} />
                </label>
                <div class="ud-hint">Original tabs automatically fit up to three columns. Narrow windows stack the groups. Custom pages keep their own layout.</div>
              {/if}
            </div>

            <div class="ud-box">
              <span class="ud-sec-title">Size and position</span>
              {#if !isSolo}
                <label class="ud-inline-chk">
                  <input type="checkbox" checked={!!skin.window.place_hub}
                    onchange={e=>mutateSkin(d=>{d.enabled=true;d.window.place_hub=e.currentTarget.checked;})}/>
                  <span>Position hub for this mod</span>
                </label>
                <div class="ud-hint">Move UI sets this position. Other mods keep the shared layout.</div>
              {/if}
              <label class="ud-field">
                <span>Size and position measured at</span>
                <select value={skin.window.placement_scale ?? (isSolo ? 0 : 1)}
                  onchange={e=>mutateSkin(d=>{d.enabled=true;d.window.placement_scale=Number(e.currentTarget.value);})}>
                  <option value={0}>Fixed pixels</option>
                  {#each [...new Set([0.85, 1, 1.25, 1.5, 1.75, 2, skin.window.placement_scale ?? 1])].filter(s=>s>0).sort((a,b)=>a-b) as s}
                    <option value={s}>{Math.round(s*100)}% BSX scale</option>
                  {/each}
                </select>
              </label>
              <div class="ud-grid-2">
                <label class="ud-field">
                  <span>Width (px)</span>
                  <input
                    type="number"
                    min="220"
                    max="7680"
                    placeholder="auto"
                    value={skin.window.w ?? ""}
                    oninput={(e) =>
                      mutateSkin((d) => {
                        d.enabled = true;
                        if (!isSolo) d.window.place_hub=true;
                        const v = optNum((e.currentTarget as HTMLInputElement).value);
                        if (v === undefined || v <= 0) delete d.window.w;
                        else d.window.w = Math.max(220, Math.min(7680, v));
                      })}
                  />
                </label>
                <label class="ud-field">
                  <span>Height (px)</span>
                  <input
                    type="number"
                    min="160"
                    max="4320"
                    placeholder="auto"
                    value={skin.window.h ?? ""}
                    oninput={(e) =>
                      mutateSkin((d) => {
                        d.enabled = true;
                        if (!isSolo) d.window.place_hub=true;
                        const v = optNum((e.currentTarget as HTMLInputElement).value);
                        if (v === undefined || v <= 0) delete d.window.h;
                        else d.window.h = Math.max(160, Math.min(4320, v));
                      })}
                  />
                </label>
                <label class="ud-field">
                  <span>X Offset (px)</span>
                  <input
                    type="number"
                    min="-1"
                    max="16384"
                    placeholder="auto"
                    value={skin.window.x ?? ""}
                    oninput={(e) =>
                      mutateSkin((d) => {
                        d.enabled = true;
                        if (!isSolo) d.window.place_hub=true;
                        const v = optNum((e.currentTarget as HTMLInputElement).value);
                        if (v === undefined) delete d.window.x;
                        else d.window.x = Math.max(-1, Math.min(16384, v));
                      })}
                  />
                </label>
                <label class="ud-field">
                  <span>Y Offset (px)</span>
                  <input
                    type="number"
                    min="-1"
                    max="16384"
                    placeholder="auto"
                    value={skin.window.y ?? ""}
                    oninput={(e) =>
                      mutateSkin((d) => {
                        d.enabled = true;
                        if (!isSolo) d.window.place_hub=true;
                        const v = optNum((e.currentTarget as HTMLInputElement).value);
                        if (v === undefined) delete d.window.y;
                        else d.window.y = Math.max(-1, Math.min(16384, v));
                      })}
                  />
                </label>
              </div>
            </div>

            <div class="ud-box">
              <span class="ud-sec-title">Chrome &amp; Opacity</span>
              <div class="ud-slider-field">
                <div class="ud-row-between">
                  <span class="ud-lbl">Opacity</span>
                  <span class="mono ud-val">{Math.round((skin.window.alpha ?? 0.96) * 100)}%</span>
                </div>
                <input
                  type="range"
                  min="0.2"
                  max="1"
                  step="0.02"
                  value={skin.window.alpha ?? 0.96}
                  oninput={(e) =>
                    mutateSkin((d) => {
                      d.enabled = true;
                      d.window.alpha = Number((e.currentTarget as HTMLInputElement).value);
                    })}
                />
              </div>

              <label class="ud-inline-chk">
                <input
                  type="checkbox"
                  checked={Boolean(skin.window.no_title_bar)}
                  onchange={(e) =>
                    mutateSkin((d) => {
                      d.enabled = true;
                      d.window.no_title_bar = (e.currentTarget as HTMLInputElement).checked;
                    })}
                />
                <span>No title bar</span>
              </label>

              <label class="ud-inline-chk">
                <input
                  type="checkbox"
                  checked={skin.window.resizable !== false}
                  onchange={(e) =>
                    mutateSkin((d) => {
                      d.enabled = true;
                      d.window.resizable = (e.currentTarget as HTMLInputElement).checked;
                    })}
                />
                <span>Resizable</span>
              </label>

              <label class="ud-inline-chk">
                <input
                  type="checkbox"
                  checked={Boolean(skin.window.replace_default_ui)}
                  onchange={(e) =>
                    mutateSkin((d) => {
                      d.enabled = true;
                      const v = (e.currentTarget as HTMLInputElement).checked;
                      if (v) d.window.replace_default_ui = true;
                      else delete d.window.replace_default_ui;
                    })}
                />
                <span>Replace default mod menu (use Custom UI)</span>
              </label>
              <div class="ud-hint">
                Hides the stock ImGui window for this mod so your Custom UI (ui.json) replaces it seamlessly.
              </div>
            </div>

          {:else if inspectorTab === "art"}
            <!-- ==================== ART & HUD TAB ==================== -->
            <div class="ud-box">
              <div class="ud-row-between">
                <span class="ud-sec-title">Texture Library ({skinAssets.length})</span>
                <div class="ud-inline-acts">
                  <button
                    type="button"
                    class="primary small"
                    disabled={!store.game || !activeMod || skinAssetsBusy}
                    onclick={() => void importSkinAsset()}
                  >
                    <Icon name="plus" size={11} />
                    <span>{skinAssetsBusy ? "..." : "Import Texture..."}</span>
                  </button>
                  <button
                    type="button"
                    class="small"
                    disabled={!store.game || !activeMod || skinAssetsBusy}
                    title="Refresh texture list"
                    onclick={() => void refreshSkinAssets()}
                  >
                    <Icon name="refresh" size={11} />
                  </button>
                </div>
              </div>

              {#if !store.game}
                <div class="ud-hint">Configure your game folder in Setup to import textures into <code>BSX/ui_skins/assets/</code>.</div>
              {:else if skinAssets.length === 0}
                <div class="ud-hint">Import PNG, JPG, BMP, or WebP textures for window backgrounds, 9-slice frames, banners, or HUD overlays.</div>
              {:else}
                <div class="ud-tex-grid">
                  {#each skinAssets as asset (asset.rel_path)}
                    {@const dim = skinAssetDims[asset.rel_path]}
                    <div class="ud-tex-card">
                      <div class="ud-tex-thumb-box">
                        <img
                          class="ud-tex-thumb"
                          src={asset.data_url}
                          alt={asset.name}
                          onload={(e) => recordSkinAssetDim(asset.rel_path, e.currentTarget as HTMLImageElement)}
                        />
                        <button
                          type="button"
                          class="ud-tex-del"
                          title="Delete texture"
                          onclick={() => void deleteSkinAsset(asset.rel_path)}
                        >
                          <Icon name="x" size={11} />
                        </button>
                      </div>
                      <div class="ud-tex-name" title={asset.rel_path}>{asset.name}</div>
                      <div class="ud-tex-meta mono">
                        {dim ? `${dim.w}x${dim.h} · ` : ""}{formatBytes(asset.size_bytes)}
                      </div>
                      <div class="ud-tex-acts">
                        <button
                          type="button"
                          class="ud-tex-act"
                          title="Set as Window Background Texture"
                          onclick={() =>
                            mutateSkin((d) => {
                              d.enabled = true;
                              d.window.bg_image = asset.rel_path;
                              d.window.bg_fit = d.window.bg_fit ?? "cover";
                              d.window.bg_opacity = d.window.bg_opacity ?? 0.85;
                            })}
                        >Bg</button>
                        <button
                          type="button"
                          class="ud-tex-act"
                          title="Set as 9-Slice Border Frame"
                          onclick={() =>
                            setWindowNineSlice({
                              image: asset.rel_path,
                              l: skin.window.nine_slice?.l ?? 12,
                              t: skin.window.nine_slice?.t ?? 12,
                              r: skin.window.nine_slice?.r ?? 12,
                              b: skin.window.nine_slice?.b ?? 12,
                              tint: skin.window.nine_slice?.tint ?? "#FFFFFFFF",
                            })}
                        >9S</button>
                        <button
                          type="button"
                          class="ud-tex-act"
                          title="Set as Header Banner Art"
                          onclick={() =>
                            mutateSkin((d) => {
                              d.enabled = true;
                              d.window.header_image = asset.rel_path;
                              d.window.header_height = d.window.header_height ?? 64;
                            })}
                        >Hdr</button>
                        <button
                          type="button"
                          class="ud-tex-act"
                          title="Add as Art / HUD Image Layer"
                          onclick={() => addDecoration("image", asset.rel_path)}
                        >+Art</button>
                      </div>
                    </div>
                  {/each}
                </div>
              {/if}
            </div>

            <!-- Window Background Texture -->
            <div class="ud-box">
              <span class="ud-sec-title">Window Background Texture</span>
              {@render skinAssetSelect(
                "Background Image",
                skin.window.bg_image,
                (rel) =>
                  mutateSkin((d) => {
                    d.enabled = true;
                    d.window.bg_image = rel;
                    d.window.bg_fit = d.window.bg_fit ?? "cover";
                    d.window.bg_opacity = d.window.bg_opacity ?? 0.85;
                  }),
                () =>
                  mutateSkin((d) => {
                    delete d.window.bg_image;
                  }),
              )}

              {#if skin.window.bg_image}
                <label class="ud-field">
                  <span>Fit Mode</span>
                  <select
                    value={skin.window.bg_fit ?? "cover"}
                    onchange={(e) =>
                      mutateSkin((d) => {
                        d.enabled = true;
                        d.window.bg_fit = (e.currentTarget as HTMLSelectElement).value as BsxSkinFit;
                      })}
                  >
                    {#each BSX_SKIN_FITS as fit}<option value={fit}>{fit}</option>{/each}
                  </select>
                </label>

                <div class="ud-slider-field">
                  <div class="ud-row-between">
                    <span class="ud-lbl">Background Opacity</span>
                    <span class="mono ud-val">{Math.round((skin.window.bg_opacity ?? 1) * 100)}%</span>
                  </div>
                  <input
                    type="range"
                    min="0"
                    max="1"
                    step="0.02"
                    value={skin.window.bg_opacity ?? 1}
                    oninput={(e) =>
                      mutateSkin((d) => {
                        d.enabled = true;
                        d.window.bg_opacity = Number((e.currentTarget as HTMLInputElement).value);
                      })}
                  />
                </div>

                {@render anyColorRow(
                  "Background Tint",
                  skin.window.bg_tint,
                  "#FFFFFFFF",
                  (hex) =>
                    mutateSkin((d) => {
                      d.enabled = true;
                      d.window.bg_tint = hex;
                    }),
                  () =>
                    mutateSkin((d) => {
                      delete d.window.bg_tint;
                    }),
                )}
              {/if}
            </div>

            <!-- 9-Slice Border Frame -->
            <div class="ud-box">
              <span class="ud-sec-title">9-Slice Border Frame</span>
              {@render skinAssetSelect(
                "Frame Image",
                skin.window.nine_slice?.image,
                (rel) =>
                  setWindowNineSlice({
                    image: rel,
                    l: skin.window.nine_slice?.l ?? 12,
                    t: skin.window.nine_slice?.t ?? 12,
                    r: skin.window.nine_slice?.r ?? 12,
                    b: skin.window.nine_slice?.b ?? 12,
                    tint: skin.window.nine_slice?.tint ?? "#FFFFFFFF",
                  }),
                () => setWindowNineSlice(undefined),
              )}

              {#if skin.window.nine_slice}
                {@const ns = skin.window.nine_slice}
                <div class="ud-grid-4">
                  <label class="ud-field">
                    <span>L</span>
                    <input type="number" min="0" value={ns.l} oninput={(e) => setWindowNineSlice({ ...ns, l: Math.max(0, numOr((e.currentTarget as HTMLInputElement).value, 12)) })} />
                  </label>
                  <label class="ud-field">
                    <span>T</span>
                    <input type="number" min="0" value={ns.t} oninput={(e) => setWindowNineSlice({ ...ns, t: Math.max(0, numOr((e.currentTarget as HTMLInputElement).value, 12)) })} />
                  </label>
                  <label class="ud-field">
                    <span>R</span>
                    <input type="number" min="0" value={ns.r} oninput={(e) => setWindowNineSlice({ ...ns, r: Math.max(0, numOr((e.currentTarget as HTMLInputElement).value, 12)) })} />
                  </label>
                  <label class="ud-field">
                    <span>B</span>
                    <input type="number" min="0" value={ns.b} oninput={(e) => setWindowNineSlice({ ...ns, b: Math.max(0, numOr((e.currentTarget as HTMLInputElement).value, 12)) })} />
                  </label>
                </div>

                {@render anyColorRow(
                  "Frame Tint",
                  ns.tint,
                  "#FFFFFFFF",
                  (hex) => setWindowNineSlice({ ...ns, tint: hex }),
                  () => {
                    const next = { ...ns };
                    delete next.tint;
                    setWindowNineSlice(next);
                  },
                )}
              {/if}
            </div>

            <!-- Header Banner Art -->
            <div class="ud-box">
              <span class="ud-sec-title">Header Banner Art</span>
              {@render skinAssetSelect(
                "Banner Image",
                skin.window.header_image,
                (rel) =>
                  mutateSkin((d) => {
                    d.enabled = true;
                    d.window.header_image = rel;
                    d.window.header_height = d.window.header_height ?? 64;
                  }),
                () =>
                  mutateSkin((d) => {
                    delete d.window.header_image;
                  }),
              )}

              {#if skin.window.header_image}
                <div class="ud-slider-field">
                  <div class="ud-row-between">
                    <span class="ud-lbl">Header Height</span>
                    <span class="mono ud-val">{Math.round(skin.window.header_height ?? 64)}px</span>
                  </div>
                  <input
                    type="range"
                    min="16"
                    max="160"
                    step="2"
                    value={skin.window.header_height ?? 64}
                    oninput={(e) =>
                      mutateSkin((d) => {
                        d.enabled = true;
                        d.window.header_height = Number((e.currentTarget as HTMLInputElement).value);
                      })}
                  />
                </div>
              {/if}
            </div>

            <!-- Art & HUD Layers (skin.decorations[]) -->
            <div class="ud-box">
              <div class="ud-row-between">
                <span class="ud-sec-title">Art &amp; HUD Layers ({decorations.length}/32)</span>
              </div>
              <div class="ud-add-deco-row">
                <button type="button" class="small" disabled={decorations.length >= 32} onclick={() => addDecoration("image")}>+ Image</button>
                <button type="button" class="small" disabled={decorations.length >= 32} onclick={() => addDecoration("nine_slice")}>+ 9-Slice</button>
                <button type="button" class="small" disabled={decorations.length >= 32} onclick={() => addDecoration("rect")}>+ Shape</button>
                <button type="button" class="small" disabled={decorations.length >= 32} onclick={() => addDecoration("text")}>+ Text</button>
              </div>

              {#if decorations.length === 0}
                <div class="ud-hint">Add free-positioned images, 9-slice frames, shapes (crosshair/circle/line/arc/rect), or text on HUD or menu layers.</div>
              {:else}
                <div class="ud-deco-list">
                  {#each decorations as dec (dec.id)}
                    {@const isSel = selectedDecorationId === dec.id}
                    <div class="ud-deco-row" class:on={isSel}>
                      <button
                        type="button"
                        class="ud-deco-sel"
                        onclick={() => (selectedDecorationId = dec.id)}
                      >
                        <span class="ud-tag mono">{decoKindTag(dec.kind)}</span>
                        <span class="ud-layer-pill mono">{decoLayerShort(dec.layer)}</span>
                        <span class="ud-deco-name">{dec.text || dec.image || dec.nine_slice?.image || dec.id}</span>
                      </button>
                      <div class="ud-deco-acts">
                        <button type="button" class="ud-mini-act" title="Move Up" onclick={() => moveDecorationOrder(dec.id, -1)}>^</button>
                        <button type="button" class="ud-mini-act" title="Move Down" onclick={() => moveDecorationOrder(dec.id, 1)}>v</button>
                        <button type="button" class="ud-mini-act" title="Duplicate" onclick={() => duplicateDecoration(dec.id)}>+</button>
                        <button type="button" class="ud-mini-act del" title="Delete" onclick={() => removeDecoration(dec.id)}>x</button>
                      </div>
                    </div>
                  {/each}
                </div>
              {/if}
            </div>

            {#if selectedDecoration}
              {@const dec = selectedDecoration}
              <div class="ud-box">
                <div class="ud-row-between">
                  <span class="ud-sec-title">Edit Layer: {dec.id}</span>
                  <span class="kind">{dec.kind}</span>
                </div>

                <div class="ud-grid-2">
                  <label class="ud-field">
                    <span>Layer</span>
                    <select
                      value={dec.layer}
                      onchange={(e) =>
                        updateDecoration(dec.id, (d) => {
                          d.layer = (e.currentTarget as HTMLSelectElement).value as BsxSkinDecorationLayer;
                        })}
                    >
                      <option value="hud">HUD Overlay</option>
                      <option value="menu_bg">Menu Background</option>
                      <option value="menu_fg">Menu Foreground</option>
                    </select>
                  </label>
                  <label class="ud-field">
                    <span>Kind</span>
                    <select
                      value={dec.kind}
                      onchange={(e) =>
                        updateDecoration(dec.id, (d) => {
                          const nextKind = (e.currentTarget as HTMLSelectElement).value as BsxSkinDecorationKind;
                          d.kind = nextKind;
                          if (nextKind === "nine_slice" && !d.nine_slice) {
                            const img = d.image || skinAssets[0]?.rel_path || "";
                            if (img) {
                              d.nine_slice = { image: img, l: 12, t: 12, r: 12, b: 12, tint: d.color ?? "#FFFFFFFF" };
                            }
                          } else if (nextKind === "text" && !d.text) {
                            d.text = "HUD Label";
                            d.font_size = d.font_size ?? 15;
                          }
                        })}
                    >
                      {#each BSX_SKIN_DECORATION_KINDS as k}<option value={k}>{k}</option>{/each}
                    </select>
                  </label>
                </div>

                <div class="ud-field">
                  <span>Anchor</span>
                  <div class="ud-anchor-grid">
                    {#each UI_ANCHORS as anc}
                      <button
                        type="button"
                        class="ud-anchor-cell mono"
                        class:on={dec.anchor === anc}
                        title={anc}
                        onclick={() => updateDecoration(dec.id, (d) => { d.anchor = anc; })}
                      >
                        {anchorShort(anc)}
                      </button>
                    {/each}
                  </div>
                </div>

                <div class="ud-grid-2">
                  <label class="ud-field">
                    <span>X (px)</span>
                    <input type="number" value={dec.x} oninput={(e) => updateDecoration(dec.id, (d) => { d.x = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                  </label>
                  <label class="ud-field">
                    <span>Y (px)</span>
                    <input type="number" value={dec.y} oninput={(e) => updateDecoration(dec.id, (d) => { d.y = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                  </label>
                  <label class="ud-field">
                    <span>W (px)</span>
                    <input type="number" min="4" value={dec.w} oninput={(e) => updateDecoration(dec.id, (d) => { d.w = Math.max(4, numOr((e.currentTarget as HTMLInputElement).value, 64)); })} />
                  </label>
                  <label class="ud-field">
                    <span>H (px)</span>
                    <input type="number" min="4" value={dec.h} oninput={(e) => updateDecoration(dec.id, (d) => { d.h = Math.max(4, numOr((e.currentTarget as HTMLInputElement).value, 64)); })} />
                  </label>
                </div>

                <div class="ud-slider-field">
                  <div class="ud-row-between">
                    <span class="ud-lbl">Opacity</span>
                    <span class="mono ud-val">{Math.round((dec.opacity ?? 1) * 100)}%</span>
                  </div>
                  <input
                    type="range"
                    min="0"
                    max="1"
                    step="0.02"
                    value={dec.opacity ?? 1}
                    oninput={(e) => updateDecoration(dec.id, (d) => { d.opacity = Number((e.currentTarget as HTMLInputElement).value); })}
                  />
                </div>

                {#if dec.kind === "image"}
                  {@render skinAssetSelect(
                    "Layer Image",
                    dec.image,
                    (rel) => updateDecoration(dec.id, (d) => { d.image = rel; }),
                    () => updateDecoration(dec.id, (d) => { delete d.image; }),
                  )}
                  <label class="ud-field">
                    <span>Fit</span>
                    <select value={dec.fit ?? "contain"} onchange={(e) => updateDecoration(dec.id, (d) => { d.fit = (e.currentTarget as HTMLSelectElement).value as BsxSkinFit; })}>
                      {#each BSX_SKIN_FITS as f}<option value={f}>{f}</option>{/each}
                    </select>
                  </label>
                {:else if dec.kind === "nine_slice"}
                  {@render skinAssetSelect(
                    "9-Slice Image",
                    dec.nine_slice?.image ?? dec.image,
                    (rel) =>
                      updateDecoration(dec.id, (d) => {
                        d.image = rel;
                        d.nine_slice = {
                          image: rel,
                          l: d.nine_slice?.l ?? 12,
                          t: d.nine_slice?.t ?? 12,
                          r: d.nine_slice?.r ?? 12,
                          b: d.nine_slice?.b ?? 12,
                          tint: d.nine_slice?.tint ?? "#FFFFFFFF",
                        };
                      }),
                    () =>
                      updateDecoration(dec.id, (d) => {
                        delete d.nine_slice;
                        delete d.image;
                      }),
                  )}
                  {#if dec.nine_slice}
                    <div class="ud-grid-4">
                      <label class="ud-field"><span>L</span><input type="number" min="0" value={dec.nine_slice.l} oninput={(e) => updateDecoration(dec.id, (d) => { if (d.nine_slice) d.nine_slice.l = Math.max(0, numOr((e.currentTarget as HTMLInputElement).value, 12)); })} /></label>
                      <label class="ud-field"><span>T</span><input type="number" min="0" value={dec.nine_slice.t} oninput={(e) => updateDecoration(dec.id, (d) => { if (d.nine_slice) d.nine_slice.t = Math.max(0, numOr((e.currentTarget as HTMLInputElement).value, 12)); })} /></label>
                      <label class="ud-field"><span>R</span><input type="number" min="0" value={dec.nine_slice.r} oninput={(e) => updateDecoration(dec.id, (d) => { if (d.nine_slice) d.nine_slice.r = Math.max(0, numOr((e.currentTarget as HTMLInputElement).value, 12)); })} /></label>
                      <label class="ud-field"><span>B</span><input type="number" min="0" value={dec.nine_slice.b} oninput={(e) => updateDecoration(dec.id, (d) => { if (d.nine_slice) d.nine_slice.b = Math.max(0, numOr((e.currentTarget as HTMLInputElement).value, 12)); })} /></label>
                    </div>
                  {/if}
                {:else if dec.kind === "text"}
                  <label class="ud-field">
                    <span>Text</span>
                    <input value={dec.text ?? ""} oninput={(e) => updateDecoration(dec.id, (d) => { d.text = (e.currentTarget as HTMLInputElement).value; })} />
                  </label>
                  <label class="ud-field">
                    <span>Font Size (px)</span>
                    <input type="number" min="8" max="72" value={dec.font_size ?? 15} oninput={(e) => updateDecoration(dec.id, (d) => { d.font_size = Math.max(8, Math.min(72, numOr((e.currentTarget as HTMLInputElement).value, 15))); })} />
                  </label>
                {/if}

                {@render anyColorRow(
                  dec.kind === "image" || dec.kind === "nine_slice" ? "Tint Color" : "Color",
                  dec.kind === "nine_slice" ? (dec.nine_slice?.tint ?? dec.color) : dec.color,
                  dec.kind === "image" || dec.kind === "nine_slice" ? "#FFFFFFFF" : "#F04B60FF",
                  (hex) =>
                    updateDecoration(dec.id, (d) => {
                      d.color = hex;
                      if (d.kind === "nine_slice" && d.nine_slice) d.nine_slice.tint = hex;
                    }),
                  () =>
                    updateDecoration(dec.id, (d) => {
                      delete d.color;
                      if (d.nine_slice) delete d.nine_slice.tint;
                    }),
                )}

                {#if dec.kind !== "text"}
                  {@render anyColorRow(
                    "Border Color",
                    dec.border_color,
                    "#2A2F38FF",
                    (hex) => updateDecoration(dec.id, (d) => { d.border_color = hex; }),
                    () => updateDecoration(dec.id, (d) => { delete d.border_color; }),
                  )}
                  <div class="ud-grid-2">
                    <label class="ud-field">
                      <span>Border W</span>
                      <input type="number" min="0" max="12" value={dec.border_width ?? 1} oninput={(e) => updateDecoration(dec.id, (d) => { d.border_width = Math.max(0, Math.min(12, numOr((e.currentTarget as HTMLInputElement).value, 1))); })} />
                    </label>
                    <label class="ud-field">
                      <span>Radius</span>
                      <input type="number" min="0" max="64" value={dec.radius ?? 0} oninput={(e) => updateDecoration(dec.id, (d) => { d.radius = Math.max(0, Math.min(64, numOr((e.currentTarget as HTMLInputElement).value, 0))); })} />
                    </label>
                  </div>
                {/if}

                <div class="ud-grid-2">
                  <label class="ud-inline-chk">
                    <input
                      type="checkbox"
                      checked={dec.visible_in_gameplay !== false}
                      onchange={(e) => updateDecoration(dec.id, (d) => { d.visible_in_gameplay = (e.currentTarget as HTMLInputElement).checked; })}
                    />
                    <span>Visible in Gameplay</span>
                  </label>
                  <label class="ud-inline-chk">
                    <input
                      type="checkbox"
                      checked={dec.visible_in_menu !== false}
                      onchange={(e) => updateDecoration(dec.id, (d) => { d.visible_in_menu = (e.currentTarget as HTMLInputElement).checked; })}
                    />
                    <span>Visible in Menu</span>
                  </label>
                </div>
              </div>
            {/if}

          {:else}
            <!-- CONTROL TAB -->
            {#if selectedWidgetKey}
              {@const origLabel = selectedControlRow ? stripImGuiId(selectedControlRow.widget.label) : ""}
              {@const curAcc = selectedWidgetOverride.accent}
              {@const accParsed = parseHexColor(curAcc, skin.style.accent ?? DEFAULT_SKIN_STYLE.accent)}
              <div class="ud-box">
                <div class="ud-row-between">
                  <span class="ud-sec-title">Selected Control</span>
                  {#if selectedControlRow}
                    <span class="kind">{selectedControlRow.widget.kind_name}</span>
                  {/if}
                </div>
                <div class="mono ud-key-pill" title={selectedWidgetKey}>{selectedWidgetKey}</div>

                <label class="ud-inline-chk">
                  <input
                    type="checkbox"
                    checked={Boolean(selectedWidgetOverride.hidden)}
                    onchange={(e) =>
                      setWidgetOverride(selectedWidgetKey!, (ov) => {
                        const h = (e.currentTarget as HTMLInputElement).checked;
                        if (h) ov.hidden = true;
                        else delete ov.hidden;
                      })}
                  />
                  <span>Hide control</span>
                </label>

                {#if selectedControlRow && canOffset(selectedWidgetKey)}
                  <div class="ud-grid-2">
                    {#each ["offset_x","offset_y"] as const as axis}
                      <label class="ud-field">Offset {axis==="offset_x"?"X":"Y"}
                        <input type="number" step="1" min="-16384" max="16384" value={selectedWidgetOverride[axis]??0}
                          oninput={e=>setWidgetOverride(selectedWidgetKey!,ov=>ov[axis]=Math.round(Math.max(-16384,Math.min(16384,Number(e.currentTarget.value)))))}/>
                      </label>
                    {/each}
                  </div>
                  {#if selectedWidgetOverride.offset_x || selectedWidgetOverride.offset_y}
                    <button class="small" onclick={()=>setWidgetOverride(selectedWidgetKey!,ov=>{delete ov.offset_x;delete ov.offset_y})}>Reset position</button>
                  {/if}
                  {#if !skin.window.replace_default_ui && scaffoldWidgetToNode(selectedControlRow.widget,skin.owner,new Set())}
                    <button title="Keep this control and add a bound copy to the first tab"
                      onclick={()=>addPlayerLayer(selectedControlRow!)}><Icon name="layers" size={14}/>Add to player page</button>
                  {/if}
                {/if}
                {#if selectedControlRow?.isContainer}
                  <div class="ud-hint">
                    Hiding a section, tab, or tree hides all controls inside it.
                  </div>
                {/if}

                <label class="ud-field">
                  <span>Label Override</span>
                  <input
                    type="text"
                    placeholder={origLabel || "Keep original label"}
                    value={selectedWidgetOverride.label ?? ""}
                    oninput={(e) =>
                      setWidgetOverride(selectedWidgetKey!, (ov) => {
                        const v = (e.currentTarget as HTMLInputElement).value;
                        if (v.length > 0) ov.label = v;
                        else delete ov.label;
                      })}
                  />
                </label>

                <div class="ud-grid-2">
                  <label class="ud-field">
                    <span>Width (px)</span>
                    <input
                      type="number"
                      min="24"
                      max="900"
                      placeholder="auto"
                      value={selectedWidgetOverride.width ?? ""}
                      oninput={(e) =>
                        setWidgetOverride(selectedWidgetKey!, (ov) => {
                          const v = optNum((e.currentTarget as HTMLInputElement).value);
                          if (v === undefined || v <= 0) delete ov.width;
                          else ov.width = Math.max(24, Math.min(900, v));
                        })}
                    />
                  </label>
                  <label class="ud-field">
                    <span>Height (px)</span>
                    <input
                      type="number"
                      min="16"
                      max="600"
                      placeholder="auto"
                      value={selectedWidgetOverride.height ?? ""}
                      oninput={(e) =>
                        setWidgetOverride(selectedWidgetKey!, (ov) => {
                          const v = optNum((e.currentTarget as HTMLInputElement).value);
                          if (v === undefined || v <= 0) delete ov.height;
                          else ov.height = Math.max(16, Math.min(600, v));
                        })}
                    />
                  </label>
                </div>

                <div class="ud-col-row">
                  <div class="ud-row-between">
                    <span class="ud-lbl">Accent Color</span>
                    {#if curAcc}
                      <button
                        type="button"
                        class="link-mini"
                        onclick={() =>
                          setWidgetOverride(selectedWidgetKey!, (ov) => {
                            delete ov.accent;
                          })}
                      >{t("Reset")}</button>
                    {/if}
                  </div>
                  <div class="ud-col-ctrls">
                    <input
                      type="color"
                      class="ud-color-pick"
                      value={accParsed.hex6}
                      oninput={(e) =>
                        setWidgetOverride(selectedWidgetKey!, (ov) => {
                          ov.accent = composeHexAlpha((e.currentTarget as HTMLInputElement).value, accParsed.alpha);
                        })}
                    />
                    <input
                      type="text"
                      class="mono ud-hex-inp"
                      placeholder="inherit"
                      value={curAcc ?? ""}
                      onchange={(e) =>
                        setWidgetOverride(selectedWidgetKey!, (ov) => {
                          const v = (e.currentTarget as HTMLInputElement).value.trim();
                          if (v) ov.accent = v;
                          else delete ov.accent;
                        })}
                    />
                  </div>
                </div>

                {#if hasWidgetCustomization(selectedWidgetKey)}
                  <button type="button" class="small" onclick={() => clearWidgetOverride(selectedWidgetKey!)}>
                    Clear Control Override
                  </button>
                {/if}
              </div>
            {:else}
              <div class="ud-box">
                <span class="ud-sec-title">Control Inspector</span>
                <div class="ud-hint">
                  Click any control in the left list or directly on the preview canvas to hide, rename, resize (width/height), or recolor it.
                </div>
              </div>
            {/if}

            {#if activeWidgetOverrideEntries.length > 0}
              <div class="ud-box">
                <span class="ud-sec-title">Customized Controls ({activeWidgetOverrideEntries.length})</span>
                <div class="ud-ov-list">
                  {#each activeWidgetOverrideEntries as [key, ov] (key)}
                    <div class="ud-ov-row">
                      <button type="button" class="ud-ov-sel mono" title={key} onclick={() => handleSelectWidget(key)}>
                        <span>{ov.label || key}</span>
                        {#if ov.hidden}<span class="ud-ov-flag">HIDDEN</span>{/if}
                      </button>
                      <button type="button" class="ud-eye-btn" title="Clear override" onclick={() => clearWidgetOverride(key)}>
                        <Icon name="x" size={12} />
                      </button>
                    </div>
                  {/each}
                </div>
              </div>
            {/if}
          {/if}
        </div>
      </aside>
    </div>
  {:else}
    <!-- One integrated tab uses the same builder, skin asset store and native mod window as the game. -->
    {#if designerMode === "player_page" && activeMod}
      <div class="ud-custom-wrap">
        <UiBuilder embedded solo={isSolo} hubHistory={{undo:undoSkins.length,redo:redoSkins.length,step:(redo)=>{
            historyStep(redo);
            if(!hasPage)designerMode="mod_menu";
          }}} hubRevision={currentSkinJson} onHubGeometry={adjustMenuItem} initialNode={pageEntry} text={pageText} modOwner={activeMod.owner} modName={activeMod.name}
          modPanels={panels} assets={skinAssets} assetUrls={skinAssetUrls} assetsBusy={skinAssetsBusy}
          onImportAsset={() => importSkinAsset()} onDeleteAsset={deleteSkinAsset} onRefreshAssets={() => refreshSkinAssets()}
          onRequestEngineSnap={(args)=>requestModMenuEngineSnap({...args, mode:isSolo?"solo":"hub", activePanelId:null,
            design: args.design ? {...args.design,advanced:false} : undefined})}
          onChange={(json)=>mutateSkin(d=>d.player_page=JSON.parse(json))} />
      </div>
    {:else}
    <!-- ==================== CUSTOM UI (ui.json) MODE ==================== -->
    <div class="ud-custom-wrap" inert={openingCopy}>
      {#if loadingPanels && !openingCopy}
        <div class="ud-custom-empty">Reading mod panels…</div>
      {:else if !uiJsonExists}
        <section class="getting-started">
          <div class="welcome-content">
            <div class="welcome-line">
              <h2>{activeMod?.name ? `Design for ${activeMod.name}` : "New design"}</h2>
              {#if activeMod && panels.length}
                <button class="primary" type="button" disabled={uiJsonBusy} onclick={()=>void createStarterCustomUi(true)}>
                  Import panel
                </button>
              {:else if !activeMod}
                <button onclick={()=>void pickCustomModFolder()}><Icon name="folder" size={14}/>Open folder</button>
              {/if}
            </div>
            <p>Choose a starting point. Saving creates the file.</p>
            <UiNewDesign inline owner={activeMod?.owner??"lens"} name={activeMod?.name??"Panel"} {panels}
              original="" choose={startCustomDesign}/>
          </div>
        </section>
      {:else}
        <UiBuilder
          text={uiJsonText}
          original={uiJsonSaved}
          scriptFolder={activeMod?.owner ?? "custom_ui"}
          modOwner={activeMod?.owner ?? "custom_ui"}
          modName={activeMod?.name ?? "Untitled"}
          modPanels={panels}
          activeModPanelId={activePanelId}
          assets={modAssets}
          assetUrls={modAssetUrls}
          assetsBusy={modAssetsBusy}
          onSaveProject={activeMod ? undefined : saveCopy}
          onImportAsset={activeMod?.folder ? importModAsset : undefined}
          onDeleteAsset={activeMod?.folder ? deleteModAsset : undefined}
          onRefreshAssets={activeMod?.folder ? () => refreshModAssets() : undefined}
          onRequestEngineSnap={requestCustomUiEngineSnap}
          {liveConnected}
          onChange={(next) => (uiJsonText = next)}
          onPushLive={activeMod?.folder ? pushCustomUiLive : undefined}
          onGenerateLua={activeMod?.folder ? handleGenerateCustomUiLua : undefined}
        />
      {/if}
    </div>
    {/if}
  {/if}
</div>

<style>
  .sample-note {color:var(--muted); font-size:12px;}
  .ud-intro { margin:auto; max-width:32ch; text-align:center; font-size:13px; }
  .ud-intro p { color:var(--muted); line-height:1.55; margin:12px auto; }
  .ud-page {
    container:designer / inline-size;
    --tool-ink:color-mix(in srgb,var(--text) 75%,var(--muted));
    --field-bg:color-mix(in srgb,var(--side) 95%,var(--text));
    --studio-active:color-mix(in srgb,var(--accent) 70%,var(--text));
    --line:color-mix(in srgb,var(--side) 89%,var(--text));
    accent-color:var(--accent);
    display: flex;
    flex-direction: column;
    width: 100%;
    max-width: 100%;
    height: 100%;
    min-height: 0;
    min-width: 0;
    overflow: hidden;
    background: var(--bg);
  }

  .mcp {width:min(540px,90vw);max-height:88vh;overflow:auto;box-sizing:border-box;padding:20px;border:1px solid var(--line);border-radius:8px;background:var(--side);color:inherit}
  .mcp::backdrop{background:#0009}
  .mcp-head,.mcp-files{display:flex;align-items:center;gap:8px;flex-wrap:wrap}
  .mcp-head{justify-content:space-between}
  .mcp h2{margin:0;font-size:17px}
  .mcp h3{margin:18px 0 0;font-size:14px}
  .mcp p{font-size:13px;color:var(--muted);line-height:1.55;overflow-wrap:anywhere}
  .mcp code,.mcp [role=status]{color:var(--text)}
  .mcp textarea{display:block;width:100%;font-size:12px;padding:10px;box-sizing:border-box;margin-bottom:12px;line-height:1.4;resize:vertical;min-height:120px}
  .ud-check{display:flex;align-items:center;gap:6px}
  .ud-workspace-toggle {display:flex;gap:8px;align-items:center;background:transparent;
    border:0;padding:5px 8px;font-size:13px;font-weight:600;white-space:nowrap;color:var(--text)}
  .ud-workspace-toggle :global(svg) {color:var(--accent)}
  .ud-workspace-toggle:hover {background:var(--hover)}
  .ud-topbar {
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

  .ud-tb-group {
    display: flex;
    align-items: center;
    gap: 5px;
    flex-wrap: wrap;
    min-width: 0;
  }

  .ud-tb-right {
    margin-left: auto;
  }

  .ud-mod-select {
    width: clamp(132px, 15vw, 204px);
    min-width: 112px;
    flex: 0 1 196px;
    min-height: 24px;
    padding: 2px 6px;
    font-size: 12px;
  }

  .ud-sep-v {
    width: 1px;
    height: 16px;
    background: var(--line2);
    flex: none;
  }

  .ud-hot-toggle {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    font-size: 11.5px;
    color: var(--text);
    cursor: pointer;
    padding: 0 2px;
    white-space: nowrap;
  }

  @media (max-width: 1320px) {
    .ud-hide-narrow {
      display: none;
    }
  }

  .ud-workspace {
    display: flex;
    flex: 1;
    min-height: 0;
    min-width: 0;
    overflow: hidden;
  }

  /* Left Pane: Mod Controls */
  .ud-left {
    width: clamp(192px, 18vw, 252px);
    flex: none;
    display: flex;
    flex-direction: column;
    min-width: 0;
    min-height: 0;
    overflow: hidden;
    background: var(--side);
    border-right: 1px solid var(--line);
  }

  .ud-pane-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    padding: 7px 9px;
    border-bottom: 1px solid var(--line);
    font-size: 10.5px;
    font-weight: 700;
    text-transform: uppercase;
    letter-spacing: 0.06em;
    color: var(--muted);
  }

  .ud-head-meta {
    font-size: 10px;
    font-weight: 500;
    text-transform: none;
  }

  .ud-search-box {
    padding: 5px 7px;
    border-bottom: 1px solid var(--line);
  }

  .ud-search-inp {
    min-height: 24px;
    padding: 2px 7px;
    font-size: 11.5px;
  }

  .ud-tree-scroll {
    flex: 1;
    min-height: 0;
    min-width: 0;
    overflow-y: auto;
    overflow-x: hidden;
    padding: 4px 5px 8px;
    display: flex;
    flex-direction: column;
    gap: 2px;
  }

  .ud-empty-pane {
    padding: 16px 10px;
    text-align: center;
    font-size: 11.5px;
    color: var(--muted);
    line-height: 1.45;
  }

  .ud-panel-hdr {
    all: unset;
    cursor: pointer;
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    padding: 5px 7px;
    margin-top: 4px;
    font-size: 11px;
    font-weight: 600;
    color: var(--muted);
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: 2px;
  }

  .ud-panel-hdr.on {
    color: var(--text);
    border-color: var(--accent);
    background: var(--sel);
  }

  .ud-panel-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .ud-panel-cnt {
    font-size: 10px;
    opacity: 0.75;
    flex: none;
  }

  .ud-ctrl-row {
    display: flex;
    align-items: center;
    gap: 4px;
    padding: 2px 4px;
    border-radius: 2px;
    min-width: 0;
  }

  .ud-ctrl-row:hover {
    background: var(--surface);
  }

  .ud-ctrl-row.on {
    background: var(--sel);
    outline: 1px solid var(--accent);
  }

  .ud-ctrl-row.is-hidden .ud-ctrl-name {
    text-decoration: line-through;
    opacity: 0.5;
  }

  .ud-ctrl-sel {
    all: unset;
    flex: 1;
    min-width: 0;
    display: flex;
    align-items: center;
    gap: 5px;
    cursor: pointer;
    padding: 2px 0;
    font-size: 11.5px;
  }

  .ud-tag {
    font-size: 9px;
    padding: 1px 4px;
    border-radius: 2px;
    background: var(--bg);
    border: 1px solid var(--line);
    color: var(--muted);
    flex: none;
  }

  .ud-tag.is-container {
    color: var(--accent);
    border-color: var(--line2);
  }

  .ud-ctrl-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .ud-mod-dot {
    width: 5px;
    height: 5px;
    background: var(--accent);
    border-radius: 1px;
    flex: none;
  }

  .ud-eye-btn {
    all: unset;
    cursor: pointer;
    display: inline-grid;
    place-items: center;
    padding: 2px;
    border-radius: 2px;
    color: var(--muted);
    flex: none;
  }

  .ud-eye-btn:hover {
    background: var(--line);
    color: var(--text);
  }

  .ud-eye-btn.off {
    color: var(--accent);
  }

  .ud-left-foot {
    padding: 6px 9px;
    border-top: 1px solid var(--line);
    flex: none;
  }

  /* Center Pane */
  .ud-center {
    flex: 1;
    min-width: 0;
    min-height: 0;
    display: flex;
    flex-direction: column;
    overflow: hidden;
  }

  .ud-info-strip {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    padding: 4px 10px;
    border-bottom: 1px solid var(--line);
    background: var(--side);
    font-size: 11px;
    color: var(--muted);
    flex: none;
    min-width: 0;
  }

  .ud-info-strip.warn {
    border-left: 3px solid var(--warn);
    color: var(--warn);
  }

  .ud-info-txt {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  /* Right Pane: Inspector (zero right-edge clipping) */
  .ud-right {
    width: clamp(256px, 23vw, 314px);
    flex: none;
    display: flex;
    flex-direction: column;
    min-width: 0;
    min-height: 0;
    overflow: hidden;
    background: var(--side);
    border-left: 1px solid var(--line);
  }

  .ud-ins-tabs {
    display: grid;
    grid-template-columns: repeat(4, minmax(0, 1fr));
    border-bottom: 1px solid var(--line);
    background: var(--bg);
    flex: none;
    min-width: 0;
  }

  .ud-ins-tab {
    min-width: 0;
    border: none;
    border-radius: 0;
    border-bottom: 2px solid transparent;
    background: transparent;
    color: var(--muted);
    justify-content: center;
    padding: 7px 2px;
    min-height: 30px;
    font-size: 11px;
    font-weight: 600;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }

  .ud-ins-tab:hover {
    color: var(--text);
    background: transparent;
  }

  .ud-ins-tab.on {
    color: var(--text);
    border-bottom-color: var(--accent);
  }

  .ud-ins-body {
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

  .ud-box {
    background: var(--bg);
    border: 1px solid var(--line);
    border-radius: 2px;
    padding: 8px 9px;
    display: grid;
    gap: 7px;
    min-width: 0;
    overflow: hidden;
  }

  .ud-sec-title {
    font-size: 10px;
    font-weight: 700;
    text-transform: uppercase;
    letter-spacing: 0.06em;
    color: var(--muted);
  }

  .ud-inline-acts {
    display: inline-flex;
    align-items: center;
    gap: 5px;
    flex: none;
  }

  .ud-preset-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 5px;
  }

  .ud-preset-btn {
    display: grid;
    gap: 4px;
    justify-items: start;
    padding: 6px 7px;
    min-height: 0;
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: 2px;
  }

  .ud-preset-btn:hover {
    border-color: var(--accent);
    background: var(--sel);
  }

  .ud-swatches {
    display: flex;
    gap: 4px;
  }

  .ud-swatch {
    width: 10px;
    height: 10px;
    border-radius: 2px;
    border: 1px solid rgba(255, 255, 255, 0.2);
  }

  .ud-preset-name {
    font-size: 11px;
    font-weight: 600;
    color: var(--text);
  }

  .ud-col-row {
    display: grid;
    gap: 3px;
    min-width: 0;
  }

  .ud-col-ctrls {
    display: flex;
    align-items: center;
    gap: 4px;
    min-width: 0;
  }

  .ud-color-pick {
    width: 24px;
    height: 24px;
    min-height: 24px;
    padding: 1px;
    flex: none;
    cursor: pointer;
  }

  .ud-hex-inp {
    width: 78px;
    flex: 0 1 78px;
    min-width: 58px;
    min-height: 24px;
    padding: 2px 4px;
    font-size: 10.5px;
  }

  .ud-alpha-rng {
    flex: 1 1 32px;
    min-width: 24px;
  }

  .ud-alpha-pct {
    width: 30px;
    text-align: right;
    font-size: 10px;
    color: var(--muted);
    flex: none;
  }

  .ud-lbl {
    font-size: 11px;
    color: var(--muted);
  }

  .ud-val {
    font-size: 10.5px;
    color: var(--text);
  }

  .ud-row-between {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    min-width: 0;
  }

  .ud-slider-field {
    display: grid;
    gap: 3px;
  }

  .ud-grid-2 {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 6px;
  }

  .ud-grid-4 {
    display: grid;
    grid-template-columns: repeat(4, minmax(0, 1fr));
    gap: 4px;
  }

  .ud-field {
    display: grid;
    gap: 3px;
    font-size: 11px;
    color: var(--muted);
    min-width: 0;
  }

  .ud-field input,
  .ud-field select {
    min-height: 24px;
    padding: 2px 6px;
    font-size: 11.5px;
    min-width: 0;
  }

  .ud-inline-chk {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    font-size: 11.5px;
    color: var(--text);
    cursor: pointer;
    min-width: 0;
  }

  .ud-full-seg {
    width: 100%;
    display: flex;
  }

  .ud-full-seg button {
    flex: 1;
    justify-content: center;
  }

  .ud-hint {
    font-size: 10.5px;
    color: var(--muted);
    line-height: 1.4;
  }

  .ud-key-pill {
    font-size: 10.5px;
    padding: 4px 6px;
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: 2px;
    color: var(--text);
    overflow-wrap: anywhere;
  }

  .link-mini {
    all: unset;
    cursor: pointer;
    font-size: 10.5px;
    color: var(--muted);
    text-decoration: underline;
    white-space: nowrap;
  }

  .link-mini:hover {
    color: var(--text);
  }

  /* Texture Gallery & Asset Select */
  .ud-asset-pick {
    display: grid;
    gap: 4px;
    min-width: 0;
  }

  .ud-asset-row {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
  }

  .ud-asset-mini {
    width: 28px;
    height: 28px;
    object-fit: cover;
    border-radius: 2px;
    border: 1px solid var(--line2);
    background: repeating-conic-gradient(#1b2029 0% 25%, #11151b 0% 50%) 50% / 8px 8px;
    flex: none;
  }

  .ud-asset-mini.empty {
    display: inline-grid;
    place-items: center;
    font-size: 9px;
    color: var(--muted);
  }

  .ud-asset-sel {
    flex: 1;
    min-width: 0;
    min-height: 24px;
    padding: 2px 5px;
    font-size: 11px;
  }

  .ud-tex-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 6px;
  }

  .ud-tex-card {
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: 2px;
    padding: 5px;
    display: grid;
    gap: 3px;
    min-width: 0;
  }

  .ud-tex-thumb-box {
    position: relative;
    height: 54px;
    border-radius: 2px;
    border: 1px solid var(--line);
    overflow: hidden;
    background: repeating-conic-gradient(#1b2029 0% 25%, #11151b 0% 50%) 50% / 10px 10px;
    display: grid;
    place-items: center;
  }

  .ud-tex-thumb {
    max-width: 100%;
    max-height: 100%;
    object-fit: contain;
  }

  .ud-tex-del {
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

  .ud-tex-del:hover {
    color: var(--fail);
  }

  .ud-tex-name {
    font-size: 10.5px;
    font-weight: 600;
    color: var(--text);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .ud-tex-meta {
    font-size: 9.5px;
    color: var(--muted);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .ud-tex-acts {
    display: grid;
    grid-template-columns: repeat(4, minmax(0, 1fr));
    gap: 2px;
  }

  .ud-tex-act {
    justify-content: center;
    min-height: 19px;
    padding: 1px 2px;
    font-size: 9.5px;
    background: var(--bg);
    border: 1px solid var(--line2);
  }

  .ud-tex-act:hover {
    border-color: var(--accent);
    background: var(--sel);
  }

  /* Art & HUD Decorations */
  .ud-add-deco-row {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 4px;
  }

  .ud-add-deco-row button {
    justify-content: center;
  }

  .ud-deco-list {
    display: grid;
    gap: 4px;
  }

  .ud-deco-row {
    display: flex;
    align-items: center;
    gap: 4px;
    padding: 3px 4px;
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: 2px;
    min-width: 0;
  }

  .ud-deco-row.on {
    border-color: var(--accent);
    background: var(--sel);
  }

  .ud-deco-sel {
    all: unset;
    flex: 1;
    min-width: 0;
    cursor: pointer;
    display: flex;
    align-items: center;
    gap: 4px;
    font-size: 11px;
  }

  .ud-layer-pill {
    font-size: 8.5px;
    padding: 1px 3px;
    border-radius: 2px;
    border: 1px solid var(--line2);
    color: var(--accent);
    flex: none;
  }

  .ud-deco-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .ud-deco-acts {
    display: flex;
    gap: 2px;
    flex: none;
  }

  .ud-mini-act {
    all: unset;
    cursor: pointer;
    font: 600 10px var(--mono);
    color: var(--muted);
    padding: 1px 4px;
    border-radius: 2px;
  }

  .ud-mini-act:hover {
    background: var(--line);
    color: var(--text);
  }

  .ud-mini-act.del:hover {
    color: var(--fail);
  }

  .ud-anchor-grid {
    display: grid;
    grid-template-columns: repeat(3, minmax(0, 1fr));
    gap: 3px;
    padding: 3px;
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: 2px;
  }

  .ud-anchor-cell {
    justify-content: center;
    padding: 3px;
    min-height: 22px;
    font-size: 10px;
    background: var(--bg);
    border: 1px solid var(--line);
    color: var(--muted);
  }

  .ud-anchor-cell.on {
    background: var(--accent);
    border-color: var(--accent);
    color: var(--on-accent);
  }

  .ud-ov-list {
    display: grid;
    gap: 4px;
  }

  .ud-ov-row {
    display: flex;
    align-items: center;
    gap: 4px;
    padding: 3px 5px;
    background: var(--surface);
    border: 1px solid var(--line);
    border-radius: 2px;
  }

  .ud-ov-sel {
    all: unset;
    flex: 1;
    min-width: 0;
    cursor: pointer;
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
    font-size: 11px;
    color: var(--text);
  }

  .ud-ov-sel > span:first-child {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .ud-ov-flag {
    font-size: 9.5px;
    color: var(--accent);
    flex: none;
  }

  /* Custom UI Mode */
  .ud-custom-wrap {
    flex: 1;
    min-width: 0;
    min-height: 0;
    display: flex;
    flex-direction: column;
    overflow: hidden;
  }

  .getting-started {width:100%;height:100%;overflow:auto}
  .welcome-content {max-width:920px;margin:2vh auto;padding:24px}
  .welcome-line {display:flex;align-items:center;justify-content:space-between;gap:12px}
  .welcome-content h2 {font-size:20px;margin:0}
  .welcome-content p {color:var(--muted);font-size:13px;margin:8px 0}
  .ud-custom-empty {
    margin: auto;
    max-width: 520px;
    padding: 24px;
    background: var(--side);
    border: 1px solid var(--line);
    border-radius: 2px;
    display: grid;
    gap: 12px;
    justify-items: start;
  }

  .ud-page :global(input[type="checkbox"]) {width:14px;height:14px;margin:0 2px;cursor:pointer}
  .ud-topbar {padding:8px 13px;background:var(--side);min-height:48px}
  .ud-topbar button,.ud-topbar select {display:inline-flex;align-items:center;gap:6px;min-height:30px;
    background:transparent;font-size:12.5px;font-weight:500;box-shadow:none;padding:5px 8px;
    color:var(--tool-ink);border:1px solid transparent;border-radius:6px}
  .ud-topbar button:hover:enabled {background:#fff1;color:var(--text)}
  .ud-topbar .ud-mod-select {background:var(--field-bg);border-color:var(--line);font-size:13px;font-weight:600;color:var(--text)}
  .ud-topbar option {color:var(--text);background:var(--side)}
  .ud-topbar .seg {border:1px solid var(--line);background:var(--bg);border-radius:8px;display:inline-flex;padding:2px;gap:1px}
  .ud-topbar .seg button {min-height:26px;padding:4px 12px}
  .ud-topbar .seg button.on {background:var(--field-bg);color:var(--text);border-color:#ffffff09}
  .ud-topbar button.primary {padding:5px 13px;color:var(--on-accent);background:var(--accent);font-weight:600}
  .ud-topbar button.primary:hover:enabled {background:color-mix(in srgb,var(--accent) 90%,white)}
  .ud-topbar .sample-note {margin-right:3px}

  .ud-topbar .seg {flex:0 0 auto;min-width:0;width:max-content}
  .ud-topbar .ud-mod-select {width:clamp(128px,14vw,196px);flex-basis:auto}
  .ud-topbar>.ud-tb-group:first-child {flex:1}
  .ud-topbar .ud-tb-right {flex:0 0 auto}
  @container designer (max-width:1080px) {
    .ud-topbar {padding:6px 9px}
    .ud-topbar .ud-tb-group {gap:3px}
    .ud-topbar .seg button,.ud-topbar button {padding:4px 7px;font-size:12px}
  }
  @container designer (max-width:890px) {
    .ud-topbar>.ud-tb-group:first-child {flex-basis:100%}
  }

  .ud-left,.ud-right {background:var(--side)}
  .ud-ins-body {padding:6px 10px 24px;gap:7px}
  .ud-box {background:none;border:0;border-bottom:1px solid var(--line);border-radius:0;padding:12px 6px 16px;gap:10px}
  .ud-box input:not([type=checkbox]):not([type=range]):not([type=color]),.ud-box select,.ud-search-inp {
    min-height:30px;font:inherit;font-size:12px;font-variant-numeric:tabular-nums;padding:5px 8px;
    background:var(--field-bg);color:var(--text);border:1px solid var(--line);border-radius:6px;
  }
  .ud-box,.ud-check,.ud-field,.ud-lbl,.ud-inline-chk,.ud-ins-tab,.ud-ctrl-name {font-size:12px;line-height:1.45;color:var(--tool-ink)}
  .ud-sec-title,.ud-pane-head {font:600 12.5px/1.45 "Segoe UI",sans-serif;letter-spacing:0;text-transform:none;color:var(--text)}
  .ud-pane-head,.ud-ins-tabs {min-height:44px}
  .ud-ins-tab {font-size:12px}
  .ud-ctrl-row {min-height:29px;border-radius:6px;padding:1px 5px}
  .ud-panel-hdr {padding:7px 8px;background:var(--field-bg);border-radius:6px;font-size:12px}
  .ud-tree-scroll {padding:4px 10px 8px}
  .ud-search-box {padding:9px 10px}
  .ud-left button.show-page {margin:0 10px 7px;min-height:32px;display:flex;align-items:center;justify-content:flex-start;gap:8px;
    background:none;color:var(--tool-ink);border:1px solid var(--line);border-radius:6px;font-weight:550;font-size:12.5px;padding:6px 10px}
  .ud-left button.show-page.on {color:var(--studio-active);background:#ee546214;border-color:transparent}
</style>
