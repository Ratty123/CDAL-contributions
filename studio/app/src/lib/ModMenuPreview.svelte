<script lang="ts">
  import { hexToCssRgba, resolveAssetUrl, type UiAnchor } from "./ui_schema";
  import {
    parsePanelLayout,
    resolveSkinStyle,
    stripImGuiId,
    type BsxSkinDecoration,
    type BsxSkinFit,
    type BsxSkinNineSlice,
    type BsxUiSkin,
    type BsxWidgetSkinOverride,
    type ParsedNode,
    type UiPanelSnapshot,
    type UiWidgetSnapshot,
  } from "./ui_skin";

  export interface ModMenuSidebarEntry {
    owner: string;
    name: string;
    enabled?: boolean;
    panelCount?: number;
  }

  export interface EngineSnapResultLike {
    ok: boolean;
    width?: number;
    height?: number;
    window_rect?: [number, number, number, number];
    png_data_url?: string;
    error?: string | null;
  }

  interface Props {
    owner: string;
    modTitle: string;
    panels: UiPanelSnapshot[];
    skin: BsxUiSkin;
    activePanelId: number | null;
    selectedWidgetKey: string | null;
    showHiddenControls: boolean;
    onSelectPanel: (panelId: number) => void;
    onSelectWidget: (key: string) => void;
    installedMods?: ModMenuSidebarEntry[];
    onSelectMod?: (owner: string) => void;
    assetUrls?: Record<string, string>;
    selectedDecorationId?: string | null;
    onSelectDecoration?: (id: string | null) => void;
    onMoveDecoration?: (id: string, x: number, y: number) => void;
    onResizeDecoration?: (id: string, w: number, h: number) => void;
    onResizeWindow?: (w: number, h: number) => void;
    onMoveWindow?: (x: number, y: number) => void;
    onRequestEngineSnap?: (args: {
      mode: "hub" | "solo";
      width: number;
      height: number;
      activePanelId: number | null;
    }) => Promise<EngineSnapResultLike>;
  }

  let {
    owner,
    modTitle,
    panels,
    skin,
    activePanelId,
    selectedWidgetKey,
    showHiddenControls,
    onSelectPanel,
    onSelectWidget,
    installedMods = [],
    onSelectMod,
    assetUrls = {},
    selectedDecorationId = null,
    onSelectDecoration,
    onMoveDecoration,
    onResizeDecoration,
    onResizeWindow,
    onMoveWindow,
    onRequestEngineSnap,
  }: Props = $props();

  // Viewport, zoom, pan, grid, and native engine view state
  let stageEl = $state<HTMLDivElement | null>(null);
  let stageWidth = $state(980);
  let stageHeight = $state(660);
  let viewportRes = $state<"1280x720" | "1920x1080">("1280x720");
  let zoomMode = $state<"fit" | "manual">("fit");
  let manualZoom = $state(1.0);
  let panX = $state(0);
  let panY = $state(0);
  let showGrid = $state(false);
  let spaceHeld = $state(false);
  let panning = $state(false);
  let panStartX = 0;
  let panStartY = 0;
  let panOrigX = 0;
  let panOrigY = 0;

  let renderView = $state<"interactive" | "engine" | "split">("interactive");
  let splitPct = $state(50);
  let draggingSplit = $state(false);
  let engineSnapUrl = $state<string>("");
  let engineSnapRect = $state<[number, number, number, number] | null>(null);
  let engineSnapLoading = $state(false);
  let engineSnapError = $state<string>("");
  let snapRequestSeq = 0;

  // Interactive local preview state
  let openSections = $state<Record<string, boolean>>({});
  let openInnerTabs = $state<Record<string, number>>({});
  let localBool = $state<Record<string, boolean>>({});
  let localFloat = $state<Record<string, number>>({});
  let localInt = $state<Record<string, number>>({});
  let localText = $state<Record<string, string>>({});
  let listboxSearch = $state<Record<string, string>>({});
  let listboxCategory = $state<Record<string, number>>({});
  let hubModFilter = $state("");

  type DragOp =
    | {
        kind: "resize_window";
        handle: "e" | "s" | "se";
        startClientX: number;
        startClientY: number;
        origW: number;
        origH: number;
      }
    | {
        kind: "move_window";
        startClientX: number;
        startClientY: number;
        origX: number;
        origY: number;
      }
    | {
        kind: "move_deco";
        decoId: string;
        startClientX: number;
        startClientY: number;
        origX: number;
        origY: number;
      }
    | {
        kind: "resize_deco";
        decoId: string;
        handle: "e" | "s" | "se";
        startClientX: number;
        startClientY: number;
        origW: number;
        origH: number;
      };

  let dragOp = $state<DragOp | null>(null);

  const vpW = $derived(viewportRes === "1920x1080" ? 1920 : 1280);
  const vpH = $derived(viewportRes === "1920x1080" ? 1080 : 720);

  const fitScale = $derived.by(() => {
    const padX = 36;
    const padY = 40;
    const availW = Math.max(240, stageWidth - padX);
    const availH = Math.max(180, stageHeight - padY);
    return Math.max(0.25, Math.min(availW / vpW, availH / vpH, 1.0));
  });

  const effectiveScale = $derived(
    zoomMode === "fit" ? fitScale : Math.max(0.25, Math.min(4.0, manualZoom)),
  );

  const activePanel = $derived.by<UiPanelSnapshot | null>(() => {
    if (!panels.length) return null;
    if (activePanelId !== null) {
      const hit = panels.find((p) => p.panel_id === activePanelId);
      if (hit) return hit;
    }
    return panels[0];
  });

  const parsedNodes = $derived.by<ParsedNode[]>(() => {
    if (!activePanel) return [];
    return parsePanelLayout(activePanel.widgets);
  });

  const isSoloMode = $derived(skin.window.mode === "solo");

  const st = $derived(resolveSkinStyle(skin, activePanel?.theme));

  // Exact bsx/overlay/theme.hpp CrimsonDark defaults and resolved skin tokens
  const windowBgCss = $derived.by(() => {
    const raw = hexToCssRgba(st.window_bg, "rgba(13, 16, 21, 0.97)");
    if (!skin.enabled || skin.window.alpha === undefined) return raw;
    const m = raw.match(/^rgba?\((\d+),\s*(\d+),\s*(\d+)/);
    if (!m) return raw;
    return `rgba(${m[1]}, ${m[2]}, ${m[3]}, ${skin.window.alpha})`;
  });

  const childBgCss = $derived(hexToCssRgba(st.child_bg, "rgba(17, 21, 27, 0.96)"));
  const frameBgCss = $derived(hexToCssRgba(st.frame_bg, "#171B22"));
  const headerBgCss = $derived(hexToCssRgba(st.header, "#171B22"));
  const borderCss = $derived(hexToCssRgba(st.border, "#2A2F38"));
  const textCss = $derived(hexToCssRgba(st.text, "#F1F2F4"));
  const mutedCss = $derived(hexToCssRgba(st.text_muted, "#A0A7B2"));
  const accentCss = $derived(hexToCssRgba(st.accent, "#F04B60"));
  const titleBgCss = $derived(hexToCssRgba(st.title_bg, "#11151B"));
  const checkMarkCss = $derived(hexToCssRgba(st.check_mark, "#F04B60"));
  const sliderGrabCss = $derived(hexToCssRgba(st.slider_grab, "#F04B60"));
  const tabBgCss = $derived(hexToCssRgba(st.tab, "#11151B"));
  // Matches ImGuiCol_TabSelected (#D7263D in CrimsonDark, or custom accent when user changes accent)
  const tabSelectedCss = $derived.by(() => {
    const rawAcc = (st.accent || "").toUpperCase();
    if (rawAcc === "#F04B60FF" || rawAcc === "#F04B60") return "#D7263D";
    return accentCss;
  });

  const fontScale = $derived(Math.max(0.75, Math.min(1.75, st.font_scale)));
  // Matches ui_font_pixel_size(ui_scale) = round(16 * scale) in bsx/overlay/theme.hpp:364
  const fontSizePx = $derived(Math.max(12, Math.min(32, Math.round(16 * fontScale))));
  const framePadX = $derived(Math.max(2, Math.round(st.frame_padding_x)));
  const framePadY = $derived(Math.max(1, Math.round(st.frame_padding_y)));
  // Dear ImGui GetFrameHeight() = FontSize + FramePadding.y * 2
  const frameHeightPx = $derived(fontSizePx + framePadY * 2);
  const itemInnerX = $derived(Math.max(2, Math.round(6 * fontScale)));
  const radiusPx = $derived(Math.max(0, Math.min(16, Math.round(st.radius))));
  const windowRadiusPx = $derived(radiusPx === 3 ? 4 : radiusPx);
  const frameRadiusPx = $derived(Math.max(0, Math.min(12, radiusPx)));
  const tabRadiusPx = $derived(Math.max(0, Math.min(10, radiusPx)));
  const borderW = $derived(Math.max(0, Math.min(4, st.border_width)));

  // Window geometry: Hub defaults to 920x620; Solo defaults to 440x560 positioned on right margin
  const winW = $derived.by(() => {
    if (skin.enabled && skin.window.w && skin.window.w >= 240) {
      return Math.min(vpW, Math.max(240, Math.round(skin.window.w)));
    }
    if (isSoloMode) {
      if (activePanel?.is_hud && activePanel.hud_w && activePanel.hud_w >= 200) {
        return Math.min(vpW, Math.round(activePanel.hud_w));
      }
      return Math.min(vpW - 48, 440);
    }
    return Math.min(vpW - 32, 920);
  });

  const winH = $derived.by(() => {
    if (skin.enabled && skin.window.h && skin.window.h >= 180) {
      return Math.min(vpH, Math.max(180, Math.round(skin.window.h)));
    }
    if (isSoloMode) {
      if (activePanel?.is_hud && activePanel.hud_h && activePanel.hud_h >= 160) {
        return Math.min(vpH, Math.round(activePanel.hud_h));
      }
      return Math.min(vpH - 48, Math.round(vpH * 0.78));
    }
    return Math.min(vpH - 32, 620);
  });

  const winX = $derived.by(() => {
    if (isSoloMode) {
      if (skin.enabled && skin.window.x !== undefined) {
        return Math.max(0, Math.min(vpW - 80, Math.round(skin.window.x)));
      }
      return Math.max(0, vpW - winW - 24);
    }
    return Math.max(0, Math.round((vpW - winW) / 2));
  });

  const winY = $derived.by(() => {
    if (isSoloMode) {
      if (skin.enabled && skin.window.y !== undefined) {
        return Math.max(0, Math.min(vpH - 48, Math.round(skin.window.y)));
      }
      return Math.max(0, Math.round((vpH - winH) / 2));
    }
    return Math.max(0, Math.round((vpH - winH) / 2));
  });

  const sidebarWidthPx = $derived(Math.min(Math.round(330 * Math.min(1.2, fontScale)), Math.round(winW * 0.42)));

  const sidebarMods = $derived.by<ModMenuSidebarEntry[]>(() => {
    const base: ModMenuSidebarEntry[] =
      installedMods.length > 0
        ? installedMods.map((m) => ({
            owner: m.owner,
            name: m.name || m.owner,
            enabled: m.enabled ?? true,
            panelCount:
              m.owner.toLowerCase() === owner.toLowerCase() ? panels.length : m.panelCount,
          }))
        : [
            {
              owner: owner || "mod",
              name: modTitle || owner || "Mod",
              enabled: true,
              panelCount: panels.length,
            },
          ];
    const hasCurrent = base.some((m) => m.owner.toLowerCase() === owner.toLowerCase());
    if (!hasCurrent && owner) {
      base.unshift({
        owner,
        name: modTitle || owner,
        enabled: true,
        panelCount: panels.length,
      });
    }
    const q = hubModFilter.trim().toLowerCase();
    if (!q) return base;
    return base.filter(
      (m) => m.name.toLowerCase().includes(q) || m.owner.toLowerCase().includes(q),
    );
  });

  const activeModsCount = $derived(sidebarMods.filter((m) => m.enabled !== false).length);

  // Texture resolution for window background, 9-slice, header banner, and decorations
  const bgImageUrl = $derived(skin.enabled ? resolveAssetUrl(skin.window.bg_image, assetUrls) : undefined);
  const nineSliceUrl = $derived(
    skin.enabled && skin.window.nine_slice?.image
      ? resolveAssetUrl(skin.window.nine_slice.image, assetUrls)
      : undefined,
  );
  const headerImageUrl = $derived(
    skin.enabled ? resolveAssetUrl(skin.window.header_image, assetUrls) : undefined,
  );
  const headerBannerH = $derived(
    Math.max(16, Math.min(160, Math.round(skin.window.header_height ?? 52))),
  );

  const decorations = $derived(skin.enabled ? (skin.decorations ?? []) : []);
  const menuBgDecos = $derived(
    decorations.filter((d) => d.layer === "menu_bg" && d.visible_in_menu !== false),
  );
  const menuFgDecos = $derived(
    decorations.filter((d) => d.layer === "menu_fg" && d.visible_in_menu !== false),
  );
  const hudDecos = $derived(decorations.filter((d) => d.layer === "hud"));

  // Observe stage container size for accurate Fit zoom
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

  // Track Spacebar for Space+Drag canvas pan
  $effect(() => {
    const isInput = (el: EventTarget | null) => {
      const tag = (el as HTMLElement | null)?.tagName;
      return tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT";
    };
    const onDown = (e: KeyboardEvent) => {
      if (e.code === "Space" && !isInput(e.target)) {
        spaceHeld = true;
      }
    };
    const onUp = (e: KeyboardEvent) => {
      if (e.code === "Space") spaceHeld = false;
    };
    const onBlur = () => {
      spaceHeld = false;
    };
    window.addEventListener("keydown", onDown);
    window.addEventListener("keyup", onUp);
    window.addEventListener("blur", onBlur);
    return () => {
      window.removeEventListener("keydown", onDown);
      window.removeEventListener("keyup", onUp);
      window.removeEventListener("blur", onBlur);
    };
  });

  // Auto-refresh native C++ BSX.Overlay snapshot when Engine or Split view is active
  let snapDebounceTimer: ReturnType<typeof setTimeout> | null = null;
  const snapFingerprint = $derived.by(() => {
    if (renderView === "interactive") return "";
    return JSON.stringify({
      owner,
      mode: isSoloMode ? "solo" : "hub",
      activePanelId,
      vpW,
      vpH,
      skin,
      panelCount: panels.length,
    });
  });

  $effect(() => {
    if (renderView === "interactive") return;
    void snapFingerprint;
    if (!onRequestEngineSnap) return;
    if (snapDebounceTimer) clearTimeout(snapDebounceTimer);
    snapDebounceTimer = setTimeout(() => {
      snapDebounceTimer = null;
      void triggerEngineSnap();
    }, 240);
    return () => {
      if (snapDebounceTimer) {
        clearTimeout(snapDebounceTimer);
        snapDebounceTimer = null;
      }
    };
  });

  async function triggerEngineSnap() {
    if (!onRequestEngineSnap) {
      engineSnapError = "Native engine snapshot bridge is unavailable in this view.";
      return;
    }
    const seq = ++snapRequestSeq;
    engineSnapLoading = true;
    engineSnapError = "";
    try {
      const res = await onRequestEngineSnap({
        mode: isSoloMode ? "solo" : "hub",
        width: vpW,
        height: vpH,
        activePanelId: activePanel?.panel_id ?? activePanelId,
      });
      if (seq !== snapRequestSeq) return;
      if (res.ok && res.png_data_url) {
        engineSnapUrl = res.png_data_url;
        engineSnapRect = res.window_rect ?? null;
        engineSnapError = "";
      } else {
        engineSnapError = res.error || "bsx-overlay-snap returned no image.";
      }
    } catch (e) {
      if (seq !== snapRequestSeq) return;
      engineSnapError = String(e);
    } finally {
      if (seq === snapRequestSeq) engineSnapLoading = false;
    }
  }

  // Zoom & pan handlers
  function stepZoom(delta: number) {
    const cur = effectiveScale;
    zoomMode = "manual";
    manualZoom = Math.max(0.25, Math.min(4.0, Math.round((cur + delta) * 100) / 100));
  }

  function setZoom100() {
    zoomMode = "manual";
    manualZoom = 1.0;
    panX = 0;
    panY = 0;
  }

  function setZoomFit() {
    zoomMode = "fit";
    panX = 0;
    panY = 0;
  }

  function onStageWheel(e: WheelEvent) {
    if (!e.ctrlKey && !e.metaKey) return;
    e.preventDefault();
    const cur = effectiveScale;
    const factor = e.deltaY < 0 ? 1.1 : 1 / 1.1;
    zoomMode = "manual";
    manualZoom = Math.max(0.25, Math.min(4.0, Math.round(cur * factor * 100) / 100));
  }

  function onStagePointerDown(e: PointerEvent) {
    if (e.button === 1 || (e.button === 0 && spaceHeld)) {
      e.preventDefault();
      panning = true;
      panStartX = e.clientX;
      panStartY = e.clientY;
      panOrigX = panX;
      panOrigY = panY;
      (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
      return;
    }
    if ((e.target as HTMLElement)?.dataset?.backdrop === "1") {
      onSelectDecoration?.(null);
    }
  }

  function onStagePointerMove(e: PointerEvent) {
    if (draggingSplit) {
      const vpEl = stageEl?.querySelector(".mm-viewport") as HTMLElement | null;
      if (vpEl) {
        const rect = vpEl.getBoundingClientRect();
        if (rect.width > 0) {
          splitPct = Math.max(2, Math.min(98, Math.round(((e.clientX - rect.left) / rect.width) * 1000) / 10));
        }
      }
      return;
    }
    if (panning) {
      panX = Math.round(panOrigX + (e.clientX - panStartX));
      panY = Math.round(panOrigY + (e.clientY - panStartY));
      return;
    }
    if (!dragOp) return;
    const dx = (e.clientX - dragOp.startClientX) / effectiveScale;
    const dy = (e.clientY - dragOp.startClientY) / effectiveScale;
    if (dragOp.kind === "resize_window") {
      const nextW =
        dragOp.handle === "s"
          ? dragOp.origW
          : Math.max(260, Math.min(vpW, Math.round(dragOp.origW + dx)));
      const nextH =
        dragOp.handle === "e"
          ? dragOp.origH
          : Math.max(200, Math.min(vpH, Math.round(dragOp.origH + dy)));
      onResizeWindow?.(nextW, nextH);
    } else if (dragOp.kind === "move_window") {
      const nextX = Math.max(0, Math.min(vpW - 120, Math.round(dragOp.origX + dx)));
      const nextY = Math.max(0, Math.min(vpH - 60, Math.round(dragOp.origY + dy)));
      onMoveWindow?.(nextX, nextY);
    } else if (dragOp.kind === "move_deco") {
      onMoveDecoration?.(dragOp.decoId, Math.round(dragOp.origX + dx), Math.round(dragOp.origY + dy));
    } else if (dragOp.kind === "resize_deco") {
      const nextW =
        dragOp.handle === "s" ? dragOp.origW : Math.max(8, Math.round(dragOp.origW + dx));
      const nextH =
        dragOp.handle === "e" ? dragOp.origH : Math.max(4, Math.round(dragOp.origH + dy));
      onResizeDecoration?.(dragOp.decoId, nextW, nextH);
    }
  }

  function onStagePointerUp() {
    panning = false;
    draggingSplit = false;
    dragOp = null;
  }

  function startWindowResize(handle: "e" | "s" | "se", e: PointerEvent) {
    if (e.button !== 0 || !onResizeWindow) return;
    e.stopPropagation();
    dragOp = {
      kind: "resize_window",
      handle,
      startClientX: e.clientX,
      startClientY: e.clientY,
      origW: winW,
      origH: winH,
    };
    stageEl?.setPointerCapture(e.pointerId);
  }

  function startWindowMove(e: PointerEvent) {
    if (e.button !== 0 || !isSoloMode || !onMoveWindow) return;
    e.stopPropagation();
    dragOp = {
      kind: "move_window",
      startClientX: e.clientX,
      startClientY: e.clientY,
      origX: winX,
      origY: winY,
    };
    stageEl?.setPointerCapture(e.pointerId);
  }

  function startDecoMove(deco: BsxSkinDecoration, e: PointerEvent) {
    if (e.button !== 0) return;
    e.stopPropagation();
    onSelectDecoration?.(deco.id);
    if (!onMoveDecoration) return;
    dragOp = {
      kind: "move_deco",
      decoId: deco.id,
      startClientX: e.clientX,
      startClientY: e.clientY,
      origX: deco.x,
      origY: deco.y,
    };
    stageEl?.setPointerCapture(e.pointerId);
  }

  function startDecoResize(deco: BsxSkinDecoration, handle: "e" | "s" | "se", e: PointerEvent) {
    if (e.button !== 0) return;
    e.stopPropagation();
    onSelectDecoration?.(deco.id);
    if (!onResizeDecoration) return;
    dragOp = {
      kind: "resize_deco",
      decoId: deco.id,
      handle,
      startClientX: e.clientX,
      startClientY: e.clientY,
      origW: deco.w,
      origH: deco.h,
    };
    stageEl?.setPointerCapture(e.pointerId);
  }

  // Texture & decoration geometry helpers
  function bgFitCss(fit: BsxSkinFit | undefined): string {
    if (fit === "stretch") return "background-size:100% 100%; background-repeat:no-repeat; background-position:center;";
    if (fit === "contain") return "background-size:contain; background-repeat:no-repeat; background-position:center;";
    if (fit === "tile") return "background-size:auto; background-repeat:repeat; background-position:top left;";
    return "background-size:cover; background-repeat:no-repeat; background-position:center;";
  }

  function nineSliceBoxStyle(ns: BsxSkinNineSlice, url: string, opacity = 1): string {
    const l = Math.max(0, Math.round(ns.l));
    const t = Math.max(0, Math.round(ns.t));
    const r = Math.max(0, Math.round(ns.r));
    const b = Math.max(0, Math.round(ns.b));
    return [
      "border-style:solid",
      `border-width:${t}px ${r}px ${b}px ${l}px`,
      `border-image-source:url("${url.replace(/"/g, '\\"')}")`,
      `border-image-slice:${t} ${r} ${b} ${l} fill`,
      `border-image-width:${t}px ${r}px ${b}px ${l}px`,
      "border-image-repeat:stretch",
      `opacity:${opacity}`,
    ].join(";");
  }

  function computeDecoPos(
    anchor: UiAnchor,
    x: number,
    y: number,
    w: number,
    h: number,
    cw: number,
    ch: number,
  ): { left: number; top: number } {
    let left: number;
    if (anchor.endsWith("_left")) left = x;
    else if (anchor.endsWith("_right")) left = cw - w + x;
    else left = (cw - w) / 2 + x;

    let top: number;
    if (anchor.startsWith("top_")) top = y;
    else if (anchor.startsWith("bottom_")) top = ch - h + y;
    else top = (ch - h) / 2 + y;
    return { left, top };
  }

  // Widget helpers
  function ov(w: UiWidgetSnapshot): BsxWidgetSkinOverride | undefined {
    return skin.enabled ? skin.widgets[w.key] : undefined;
  }

  function isHidden(w: UiWidgetSnapshot): boolean {
    return Boolean(ov(w)?.hidden);
  }

  function displayLabel(w: UiWidgetSnapshot): string {
    const custom = ov(w)?.label;
    if (custom && custom.length > 0) return custom;
    return stripImGuiId(w.label);
  }

  function widgetAccent(w: UiWidgetSnapshot): string {
    const c = ov(w)?.accent;
    return c ? hexToCssRgba(c, accentCss) : accentCss;
  }

  function explicitWidthPx(w: UiWidgetSnapshot, nextWidth?: number): number | undefined {
    const wOv = ov(w)?.width;
    if (wOv && wOv > 0) return Math.round(wOv);
    if (nextWidth && nextWidth > 0) return Math.round(nextWidth);
    return undefined;
  }

  function explicitHeightPx(w: UiWidgetSnapshot): number | undefined {
    const hOv = ov(w)?.height;
    if (hOv && hOv >= 16) return Math.round(Math.min(600, hOv));
    return undefined;
  }

  function hideLabelFlag(w: UiWidgetSnapshot): boolean {
    return ((w.flags ?? 0) & 1) !== 0;
  }

  function isSectionOpen(w: UiWidgetSnapshot, defaultOpen: boolean): boolean {
    if (w.key in openSections) return openSections[w.key];
    return defaultOpen;
  }

  function toggleSection(w: UiWidgetSnapshot, defaultOpen: boolean) {
    openSections = { ...openSections, [w.key]: !isSectionOpen(w, defaultOpen) };
  }

  function getActiveInnerTab(
    barKey: string,
    tabs: Array<{ widget: UiWidgetSnapshot; children: ParsedNode[] }>,
  ): number {
    const cur = openInnerTabs[barKey] ?? 0;
    if (cur >= 0 && cur < tabs.length) return cur;
    return 0;
  }

  function getBoolVal(w: UiWidgetSnapshot): boolean {
    return w.key in localBool ? localBool[w.key] : Boolean(w.bool_value);
  }

  function getFloatVal(w: UiWidgetSnapshot): number {
    return w.key in localFloat ? localFloat[w.key] : (w.float_value ?? 0);
  }

  function getIntVal(w: UiWidgetSnapshot): number {
    return w.key in localInt ? localInt[w.key] : (w.int_value ?? 0);
  }

  function getTextVal(w: UiWidgetSnapshot): string {
    return w.key in localText ? localText[w.key] : (w.text_value ?? "");
  }

  function formatFloat(v: number): string {
    if (!Number.isFinite(v)) return "0.00";
    // Matches ImGui::SliderFloat / DragFloat "%.2f" in bsx/overlay/detached_renderer.cpp:1102
    return v.toFixed(2);
  }

  function parseColorRgba255(raw: string | undefined): [number, number, number, number] {
    const cleaned = (raw || "#F04B60FF").replace(/^#/, "").trim();
    if (/^[0-9a-fA-F]{6}$/.test(cleaned)) {
      return [
        parseInt(cleaned.slice(0, 2), 16),
        parseInt(cleaned.slice(2, 4), 16),
        parseInt(cleaned.slice(4, 6), 16),
        255,
      ];
    }
    if (/^[0-9a-fA-F]{8}$/.test(cleaned)) {
      return [
        parseInt(cleaned.slice(0, 2), 16),
        parseInt(cleaned.slice(2, 4), 16),
        parseInt(cleaned.slice(4, 6), 16),
        parseInt(cleaned.slice(6, 8), 16),
      ];
    }
    return [240, 75, 96, 255];
  }

  function getListboxData(w: UiWidgetSnapshot): {
    categories: string[];
    filtered: Array<{ index: number; label: string; category?: string }>;
    total: number;
  } {
    const items = w.items ?? [];
    const catSet = new Set<string>();
    const parsed: Array<{ index: number; label: string; category?: string }> = [];
    for (let i = 0; i < items.length; i++) {
      const raw = items[i] ?? "";
      const pipe = raw.indexOf("|");
      const category = pipe > 0 ? raw.slice(0, pipe).trim() : undefined;
      const label = pipe > 0 ? raw.slice(pipe + 1).trim() : raw;
      if (category) catSet.add(category);
      parsed.push({ index: i, label, category });
    }
    const categories = [...catSet];
    const catIdx = listboxCategory[w.key] ?? 0;
    const wantedCat = catIdx > 0 && catIdx - 1 < categories.length ? categories[catIdx - 1] : "";
    const q = (listboxSearch[w.key] ?? "").trim().toLowerCase();
    const filtered = parsed.filter((it) => {
      if (wantedCat && it.category !== wantedCat) return false;
      if (q && !it.label.toLowerCase().includes(q) && !(it.category || "").toLowerCase().includes(q)) {
        return false;
      }
      return true;
    });
    return { categories, filtered, total: items.length };
  }

  function selectControl(w: UiWidgetSnapshot, e: MouseEvent) {
    e.stopPropagation();
    onSelectDecoration?.(null);
    onSelectWidget(w.key);
  }
</script>

{#snippet renderDecorationLayer(decos: BsxSkinDecoration[], containerW: number, containerH: number, zIdx: number)}
  {#each decos as deco (deco.id)}
    {@const pos = computeDecoPos(deco.anchor, deco.x, deco.y, deco.w, deco.h, containerW, containerH)}
    {@const isSel = selectedDecorationId === deco.id}
    {@const op = deco.opacity ?? 1}
    {@const imgUrl = resolveAssetUrl(deco.kind === "nine_slice" ? (deco.nine_slice?.image || deco.image) : deco.image, assetUrls)}
    <!-- svelte-ignore a11y_click_events_have_key_events -->
    <!-- svelte-ignore a11y_no_static_element_interactions -->
    <div
      class="mm-deco"
      class:mm-deco-selected={isSel}
      style={`left:${pos.left}px; top:${pos.top}px; width:${deco.w}px; height:${deco.h}px; z-index:${zIdx}; opacity:${op};`}
      onpointerdown={(e) => startDecoMove(deco, e)}
      onclick={(e) => {
        e.stopPropagation();
        onSelectDecoration?.(deco.id);
      }}
    >
      {#if deco.kind === "image"}
        {#if imgUrl}
          <div
            class="mm-deco-img"
            style={`background-image:url("${imgUrl.replace(/"/g, '\\"')}"); ${bgFitCss(deco.fit)}`}
          ></div>
        {:else}
          <div class="mm-deco-placeholder">
            <span class="mono">IMG</span>
            <span class="mm-deco-ph-name">{deco.image || "Pick texture"}</span>
          </div>
        {/if}

      {:else if deco.kind === "nine_slice"}
        {#if imgUrl && deco.nine_slice}
          <div class="mm-deco-ns" style={nineSliceBoxStyle(deco.nine_slice, imgUrl, 1)}></div>
        {:else}
          <div class="mm-deco-placeholder">
            <span class="mono">9-SLICE</span>
            <span class="mm-deco-ph-name">{deco.nine_slice?.image || "Pick frame"}</span>
          </div>
        {/if}

      {:else if deco.kind === "rect"}
        <div
          class="mm-deco-rect"
          style={`background:${hexToCssRgba(deco.color, "rgba(23,27,34,0.8)")}; border:${deco.border_width ?? 1}px solid ${hexToCssRgba(deco.border_color, borderCss)}; border-radius:${deco.radius ?? 0}px;`}
        ></div>

      {:else if deco.kind === "line"}
        <svg width={deco.w} height={deco.h} viewBox={`0 0 ${deco.w} ${deco.h}`} class="mm-deco-svg">
          <line
            x1="0"
            y1={deco.h / 2}
            x2={deco.w}
            y2={deco.h / 2}
            stroke={hexToCssRgba(deco.color, accentCss)}
            stroke-width={Math.max(1, deco.border_width ?? 2)}
          />
        </svg>

      {:else if deco.kind === "circle"}
        {@const sw = deco.border_width ?? 2}
        <svg width={deco.w} height={deco.h} viewBox={`0 0 ${deco.w} ${deco.h}`} class="mm-deco-svg">
          <ellipse
            cx={deco.w / 2}
            cy={deco.h / 2}
            rx={Math.max(1, deco.w / 2 - sw)}
            ry={Math.max(1, deco.h / 2 - sw)}
            fill={hexToCssRgba(deco.color, "rgba(240,75,96,0.2)")}
            stroke={hexToCssRgba(deco.border_color ?? deco.color, accentCss)}
            stroke-width={sw}
          />
        </svg>

      {:else if deco.kind === "arc"}
        {@const sw = Math.max(1, deco.border_width ?? 3)}
        {@const r = Math.max(4, Math.min(deco.w, deco.h) / 2 - sw)}
        {@const cx = deco.w / 2}
        {@const cy = deco.h / 2}
        {@const a0 = (200 * Math.PI) / 180}
        {@const a1 = (340 * Math.PI) / 180}
        <svg width={deco.w} height={deco.h} viewBox={`0 0 ${deco.w} ${deco.h}`} class="mm-deco-svg">
          <path
            d={`M ${(cx + r * Math.cos(a0)).toFixed(1)} ${(cy + r * Math.sin(a0)).toFixed(1)} A ${r.toFixed(1)} ${r.toFixed(1)} 0 0 1 ${(cx + r * Math.cos(a1)).toFixed(1)} ${(cy + r * Math.sin(a1)).toFixed(1)}`}
            fill="none"
            stroke={hexToCssRgba(deco.border_color ?? deco.color, accentCss)}
            stroke-width={sw}
          />
        </svg>

      {:else if deco.kind === "crosshair"}
        {@const sw = Math.max(1, deco.border_width ?? 1.5)}
        {@const cx = deco.w / 2}
        {@const cy = deco.h / 2}
        {@const gap = Math.max(3, Math.min(deco.w, deco.h) * 0.16)}
        {@const col = hexToCssRgba(deco.color, accentCss)}
        <svg width={deco.w} height={deco.h} viewBox={`0 0 ${deco.w} ${deco.h}`} class="mm-deco-svg">
          <line x1={cx} y1="0" x2={cx} y2={Math.max(0, cy - gap)} stroke={col} stroke-width={sw} />
          <line x1={cx} y1={Math.min(deco.h, cy + gap)} x2={cx} y2={deco.h} stroke={col} stroke-width={sw} />
          <line x1="0" y1={cy} x2={Math.max(0, cx - gap)} y2={cy} stroke={col} stroke-width={sw} />
          <line x1={Math.min(deco.w, cx + gap)} y1={cy} x2={deco.w} y2={cy} stroke={col} stroke-width={sw} />
          <circle cx={cx} cy={cy} r={Math.max(1, sw * 0.8)} fill={col} />
        </svg>

      {:else if deco.kind === "text"}
        <div
          class="mm-deco-text"
          style={`color:${hexToCssRgba(deco.color, textCss)}; font-size:${deco.font_size ?? 16}px;`}
        >
          {deco.text || "Text"}
        </div>
      {/if}

      {#if isSel}
        <span class="mm-deco-tag mono">{deco.kind}: {deco.id}</span>
        {#if onResizeDecoration}
          <div class="mm-rh-e" onpointerdown={(e) => startDecoResize(deco, "e", e)}></div>
          <div class="mm-rh-s" onpointerdown={(e) => startDecoResize(deco, "s", e)}></div>
          <div class="mm-rh-se" onpointerdown={(e) => startDecoResize(deco, "se", e)}></div>
        {/if}
      {/if}
    </div>
  {/each}
{/snippet}

{#snippet renderLeaf(
  w: UiWidgetSnapshot,
  nextWidth: number | undefined,
  tooltip: string | undefined,
  inline: boolean,
  inForm: boolean,
)}
  {@const hidden = isHidden(w)}
  {#if !hidden || showHiddenControls}
    {@const selected = selectedWidgetKey === w.key}
    {@const lbl = displayLabel(w)}
    {@const wAcc = widgetAccent(w)}
    {@const expW = explicitWidthPx(w, nextWidth)}
    {@const expH = explicitHeightPx(w)}
    {@const hideLbl = hideLabelFlag(w)}
    {@const showRightLbl = !hideLbl && lbl.length > 0 && !inForm}
    {@const ctrlWidthCss = expW
      ? `width:${expW}px; flex:none;`
      : inForm || !showRightLbl
        ? "flex:1 1 100%; width:100%;"
        : "flex:0 1 65%; width:65%;"}
    <!-- svelte-ignore a11y_click_events_have_key_events -->
    <!-- svelte-ignore a11y_no_static_element_interactions -->
      <div
        class="mm-item"
        class:mm-inline={inline}
        class:mm-inline-stretch={inline && !expW && (w.kind_name === "slider" || w.kind_name === "drag_float" || w.kind_name === "combo" || w.kind_name === "input_text")}
        class:mm-selected={selected}
        class:mm-hidden-ghost={hidden}
        title={tooltip || `${w.kind_name}: ${w.key}`}
        onclick={(e) => selectControl(w, e)}
      >
      {#if w.kind_name === "text" || w.kind_name === "text_wrapped"}
        <div
          class="mm-text"
          class:mm-wrap={w.kind_name === "text_wrapped"}
          style={`color:${ov(w)?.accent ? wAcc : (w.kind_name === "text_wrapped" && w.bool_value && w.color ? hexToCssRgba(w.color, textCss) : textCss)};`}
        >
          {lbl || w.text_value || ""}
        </div>

      {:else if w.kind_name === "colored_text"}
        <div
          class="mm-text"
          style={`color:${ov(w)?.accent ? wAcc : hexToCssRgba(w.color, wAcc)};`}
        >
          {lbl || w.text_value || ""}
        </div>

      {:else if w.kind_name === "separator"}
        <div class="mm-sep" style={`background:${borderCss};`}></div>

      {:else if w.kind_name === "separator_text"}
        <div class="mm-sep-text">
          <span class="mm-sep-lead" style={`background:${borderCss};`}></span>
          <span class="mm-sep-lbl" style={`color:${textCss};`}>{lbl}</span>
          <span class="mm-sep-line" style={`background:${borderCss};`}></span>
        </div>

      {:else if w.kind_name === "spacing"}
        <div class="mm-spacing" style={`height:${Math.max(4, st.spacing_y)}px;`}></div>

      {:else if w.kind_name === "button"}
        {@const hasCustomAcc = Boolean(ov(w)?.accent)}
        <button
          type="button"
          class="mm-btn"
          style={`${expW ? `width:${expW}px;` : ""} ${expH ? `height:${expH}px;` : `min-height:${frameHeightPx}px;`} background:${hasCustomAcc ? wAcc : frameBgCss}; color:${hasCustomAcc ? "#FFFFFF" : textCss}; border:${borderW}px solid ${hasCustomAcc ? wAcc : borderCss}; border-radius:${frameRadiusPx}px; padding:${framePadY}px ${framePadX}px;`}
          onclick={(e) => selectControl(w, e)}
        >
          {lbl || "Button"}
        </button>

      {:else if w.kind_name === "hotkey"}
        {@const hasCustomAcc = Boolean(ov(w)?.accent)}
        <button
          type="button"
          class="mm-btn"
          style={`${expW ? `width:${expW}px;` : ""} ${expH ? `height:${expH}px;` : `min-height:${frameHeightPx}px;`} background:${hasCustomAcc ? wAcc : frameBgCss}; color:${hasCustomAcc ? "#FFFFFF" : textCss}; border:${borderW}px solid ${hasCustomAcc ? wAcc : borderCss}; border-radius:${frameRadiusPx}px; padding:${framePadY}px ${framePadX}px;`}
          onclick={(e) => selectControl(w, e)}
        >
          {lbl ? `${lbl}: [${w.text_value || "None"}]` : `[${w.text_value || "None"}]`}
        </button>

      {:else if w.kind_name === "checkbox"}
        {@const checked = getBoolVal(w)}
        {@const markCol = ov(w)?.accent ? wAcc : checkMarkCss}
        <button
          type="button"
          class="mm-check-row"
          style={`gap:${itemInnerX}px;`}
          onclick={(e) => {
            selectControl(w, e);
            localBool = { ...localBool, [w.key]: !checked };
          }}
        >
          <span
            class="mm-check-box"
            style={`width:${frameHeightPx}px; height:${frameHeightPx}px; background:${frameBgCss}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px;`}
          >
            {#if checked}
              <svg
                width={Math.max(10, Math.round(frameHeightPx * 0.62))}
                height={Math.max(10, Math.round(frameHeightPx * 0.62))}
                viewBox="0 0 14 14"
                fill="none"
                stroke={markCol}
                stroke-width="2.4"
                stroke-linecap="square"
                stroke-linejoin="miter"
              >
                <path d="M2.2 7.2 L5.6 10.6 L11.8 3.4" />
              </svg>
            {/if}
          </span>
          {#if !hideLbl && lbl}
            <span class="mm-check-lbl" style={`color:${textCss};`}>{lbl}</span>
          {/if}
        </button>

      {:else if w.kind_name === "slider" || w.kind_name === "drag_float"}
        {@const min = w.min_value ?? 0}
        {@const max = w.max_value !== undefined && w.max_value > min ? w.max_value : min + 1}
        {@const val = getFloatVal(w)}
        {@const pct = Math.max(0, Math.min(1, (val - min) / (max - min)))}
        {@const grabCol = ov(w)?.accent ? wAcc : sliderGrabCss}
        {@const grabW = Math.max(10, Math.round(10 * fontScale))}
        <div class="mm-imgui-row" style={`gap:${itemInnerX}px;`}>
          <div
            class="mm-slider-box"
            style={`${ctrlWidthCss} height:${expH ?? frameHeightPx}px; background:${frameBgCss}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px;`}
          >
            {#if w.kind_name === "slider"}
              <div
                class="mm-slider-grab"
                style={`width:${grabW}px; left:calc(${(pct * 100).toFixed(3)}% - ${(pct * (grabW + 4) - 2).toFixed(2)}px); background:${grabCol}; border-radius:${frameRadiusPx}px;`}
              ></div>
            {/if}
            <span class="mm-slider-val" style={`color:${textCss};`}>
              {formatFloat(val)}
            </span>
            <input
              type="range"
              class="mm-slider-native"
              {min}
              {max}
              step={(max - min) / 200}
              value={val}
              onclick={(e) => selectControl(w, e)}
              oninput={(e) => {
                localFloat = {
                  ...localFloat,
                  [w.key]: Number((e.currentTarget as HTMLInputElement).value),
                };
              }}
            />
          </div>
          {#if showRightLbl}
            <span class="mm-right-label" style={`color:${textCss};`}>{lbl}</span>
          {/if}
        </div>

      {:else if w.kind_name === "progress"}
        {@const ratio = Math.max(0, Math.min(1, w.float_value ?? 0))}
        {@const fillCol = ov(w)?.accent ? wAcc : accentCss}
        <div
          class="mm-progress"
          style={`${expW ? `width:${expW}px;` : "width:100%;"} height:${expH ?? frameHeightPx}px; background:${frameBgCss}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px;`}
        >
          <div class="mm-progress-fill" style={`width:${ratio * 100}%; background:${fillCol};`}></div>
          <span class="mm-progress-txt" style={`color:${textCss};`}>
            {w.text_value || `${Math.round(ratio * 100)}%`}
          </span>
        </div>

      {:else if w.kind_name === "combo"}
        {@const items = w.items && w.items.length > 0 ? w.items : ["Option 1"]}
        {@const idx = Math.max(0, Math.min(items.length - 1, getIntVal(w)))}
        <div class="mm-imgui-row" style={`gap:${itemInnerX}px;`}>
          <div
            class="mm-combo-box"
            style={`${ctrlWidthCss} height:${expH ?? frameHeightPx}px; background:${frameBgCss}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px;`}
          >
            <select
              class="mm-select"
              value={String(idx)}
              style={`color:${textCss}; padding:0 ${frameHeightPx + 4}px 0 ${framePadX}px;`}
              onclick={(e) => selectControl(w, e)}
              onchange={(e) => {
                localInt = {
                  ...localInt,
                  [w.key]: Number((e.currentTarget as HTMLSelectElement).value),
                };
              }}
            >
              {#each items as item, ii}
                <option value={String(ii)}>{stripImGuiId(item)}</option>
              {/each}
            </select>
            <span
              class="mm-combo-arrow"
              style={`width:${frameHeightPx}px; background:${frameBgCss}; border-left:${borderW}px solid ${borderCss}; color:${textCss};`}
            >
              <svg width="9" height="6" viewBox="0 0 9 6" fill="currentColor">
                <path d="M0.5 0.5 L8.5 0.5 L4.5 5.5 Z" />
              </svg>
            </span>
          </div>
          {#if showRightLbl}
            <span class="mm-right-label" style={`color:${textCss};`}>{lbl}</span>
          {/if}
        </div>

      {:else if w.kind_name === "listbox"}
        {@const lb = getListboxData(w)}
        {@const selIdx = getIntVal(w)}
        {@const searchable = Boolean(w.bool_value)}
        {@const listH = expH ?? (w.float_value && w.float_value >= 80 && w.float_value <= 800 ? Math.round(w.float_value) : 220)}
        <div class="mm-listbox-wrap" style={`gap:${st.spacing_y}px;`}>
          {#if searchable}
            <div class="mm-imgui-row" style={`gap:${itemInnerX}px;`}>
              <input
                type="text"
                class="mm-input"
                value={listboxSearch[w.key] ?? ""}
                style={`flex:0 1 65%; width:65%; height:${frameHeightPx}px; background:${frameBgCss}; color:${textCss}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px; padding:${framePadY}px ${framePadX}px;`}
                onclick={(e) => selectControl(w, e)}
                oninput={(e) => {
                  listboxSearch = {
                    ...listboxSearch,
                    [w.key]: (e.currentTarget as HTMLInputElement).value,
                  };
                }}
              />
              <span class="mm-right-label" style={`color:${textCss};`}>Search</span>
            </div>
          {/if}
          {#if lb.categories.length > 1}
            <div class="mm-imgui-row" style={`gap:${itemInnerX}px;`}>
              <div
                class="mm-combo-box"
                style={`flex:0 1 65%; width:65%; height:${frameHeightPx}px; background:${frameBgCss}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px;`}
              >
                <select
                  class="mm-select"
                  value={String(listboxCategory[w.key] ?? 0)}
                  style={`color:${textCss}; padding:0 ${frameHeightPx + 4}px 0 ${framePadX}px;`}
                  onclick={(e) => selectControl(w, e)}
                  onchange={(e) => {
                    listboxCategory = {
                      ...listboxCategory,
                      [w.key]: Number((e.currentTarget as HTMLSelectElement).value),
                    };
                  }}
                >
                  <option value="0">All categories</option>
                  {#each lb.categories as cat, ci}
                    <option value={String(ci + 1)}>{cat}</option>
                  {/each}
                </select>
                <span
                  class="mm-combo-arrow"
                  style={`width:${frameHeightPx}px; background:${frameBgCss}; border-left:${borderW}px solid ${borderCss}; color:${textCss};`}
                >
                  <svg width="9" height="6" viewBox="0 0 9 6" fill="currentColor">
                    <path d="M0.5 0.5 L8.5 0.5 L4.5 5.5 Z" />
                  </svg>
                </span>
              </div>
              <span class="mm-right-label" style={`color:${textCss};`}>Category</span>
            </div>
          {/if}
          <div class="mm-text" style={`color:${textCss};`}>
            {lbl} ({lb.filtered.length}/{lb.total})
          </div>
          <div
            class="mm-listbox"
            style={`height:${listH}px; background:${childBgCss}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px; padding:${Math.round(st.padding_y * 0.5)}px ${Math.round(st.padding_x * 0.5)}px;`}
          >
            {#if lb.filtered.length === 0}
              <div class="mm-listbox-empty" style={`color:${mutedCss};`}>No matching items</div>
            {:else}
              {#each lb.filtered.slice(0, 80) as item (item.index)}
                {@const isRowSel = selIdx === item.index}
                {@const showCat = (listboxCategory[w.key] ?? 0) === 0 && Boolean(item.category)}
                <button
                  type="button"
                  class="mm-listbox-row"
                  style={isRowSel
                    ? `background:${ov(w)?.accent ? wAcc : headerBgCss}; color:${textCss};`
                    : `color:${textCss};`}
                  onclick={(e) => {
                    selectControl(w, e);
                    localInt = { ...localInt, [w.key]: item.index };
                  }}
                >
                  <span class="mm-lb-lbl">{showCat ? `[${item.category}] ${item.label}` : item.label}</span>
                </button>
              {/each}
              {#if lb.filtered.length > 80}
                <div class="mm-listbox-more" style={`color:${mutedCss};`}>... +{lb.filtered.length - 80} more</div>
              {/if}
            {/if}
          </div>
        </div>

      {:else if w.kind_name === "input_text"}
        <div class="mm-imgui-row" style={`gap:${itemInnerX}px;`}>
          <input
            type="text"
            class="mm-input"
            value={getTextVal(w)}
            style={`${ctrlWidthCss} height:${expH ?? frameHeightPx}px; background:${frameBgCss}; color:${textCss}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px; padding:${framePadY}px ${framePadX}px;`}
            onclick={(e) => selectControl(w, e)}
            oninput={(e) => {
              localText = {
                ...localText,
                [w.key]: (e.currentTarget as HTMLInputElement).value,
              };
            }}
          />
          {#if showRightLbl}
            <span class="mm-right-label" style={`color:${textCss};`}>{lbl}</span>
          {/if}
        </div>

      {:else if w.kind_name === "multiline"}
        {@const mlH = expH ?? (w.float_value && w.float_value >= 24 ? Math.round(w.float_value) : 96)}
        <div class="mm-imgui-row mm-align-top" style={`gap:${itemInnerX}px;`}>
          <textarea
            class="mm-textarea"
            value={getTextVal(w)}
            style={`${ctrlWidthCss} height:${mlH}px; background:${frameBgCss}; color:${textCss}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px; padding:${framePadY}px ${framePadX}px;`}
            onclick={(e) => selectControl(w, e)}
            oninput={(e) => {
              localText = {
                ...localText,
                [w.key]: (e.currentTarget as HTMLTextAreaElement).value,
              };
            }}
          ></textarea>
          {#if showRightLbl}
            <span class="mm-right-label" style={`color:${textCss}; padding-top:${framePadY}px;`}>{lbl}</span>
          {/if}
        </div>

      {:else if w.kind_name === "color"}
        {@const rgba = parseColorRgba255(w.color)}
        <div class="mm-imgui-row" style={`gap:${itemInnerX}px;`}>
          <div class="mm-color-edit4" style={`${ctrlWidthCss} gap:${Math.max(2, Math.round(itemInnerX * 0.65))}px;`}>
            {#each ["R", "G", "B", "A"] as ch, ci}
              <span
                class="mm-color-ch"
                style={`height:${frameHeightPx}px; background:${frameBgCss}; color:${textCss}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px;`}
              >
                {ch}:{rgba[ci]}
              </span>
            {/each}
            <span
              class="mm-color-swatch"
              style={`width:${frameHeightPx}px; height:${frameHeightPx}px; background:${hexToCssRgba(w.color, wAcc)}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px;`}
            ></span>
          </div>
          {#if showRightLbl}
            <span class="mm-right-label" style={`color:${textCss};`}>{lbl}</span>
          {/if}
        </div>

      {:else}
        <div class="mm-text" style={`color:${mutedCss};`}>{lbl || w.kind_name}</div>
      {/if}
    </div>
  {/if}
{/snippet}

{#snippet renderNodes(nodes: ParsedNode[], inForm: boolean)}
  {#each nodes as node, idx (node.type === "inline_row" ? node.id + "_" + idx : node.widget.key + "_" + idx)}
    {#if node.type === "leaf"}
      <div style={node.indentPx ? `padding-left:${node.indentPx}px;` : ""}>
        {@render renderLeaf(node.widget, node.nextWidth, node.tooltip, false, inForm)}
      </div>

    {:else if node.type === "inline_row"}
      {@const visibleItems = showHiddenControls ? node.items : node.items.filter((it) => !isHidden(it.widget))}
      {#if visibleItems.length > 0}
        <div
          class="mm-inline-row"
          style={`gap:${st.spacing_x}px; ${node.indentPx ? `padding-left:${node.indentPx}px;` : ""}`}
        >
          {#each visibleItems as it (it.widget.key)}
            {@render renderLeaf(it.widget, it.nextWidth, it.tooltip, true, inForm)}
          {/each}
        </div>
      {/if}

    {:else if node.type === "section"}
      {@const hidden = isHidden(node.widget)}
      {#if !hidden || showHiddenControls}
        {@const open = isSectionOpen(node.widget, node.defaultOpen)}
        {@const selected = selectedWidgetKey === node.widget.key}
        {@const secAcc = widgetAccent(node.widget)}
        <div
          class="mm-section"
          class:mm-selected={selected}
          class:mm-hidden-ghost={hidden}
          style={node.indentPx ? `margin-left:${node.indentPx}px;` : ""}
        >
          <button
            type="button"
            class="mm-sec-header"
            style={`min-height:${frameHeightPx}px; background:${headerBgCss}; color:${ov(node.widget)?.accent ? secAcc : textCss}; border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px; padding:${framePadY}px ${framePadX}px; gap:${itemInnerX}px;`}
            onclick={(e) => {
              selectControl(node.widget, e);
              toggleSection(node.widget, node.defaultOpen);
            }}
          >
            <svg class="mm-tri" width="9" height="9" viewBox="0 0 10 10" fill={ov(node.widget)?.accent ? secAcc : textCss}>
              {#if open}
                <path d="M1 2.5 L9 2.5 L5 8 Z" />
              {:else}
                <path d="M2.5 1 L8 5 L2.5 9 Z" />
              {/if}
            </svg>
            <span class="mm-sec-title">{displayLabel(node.widget) || "Section"}</span>
          </button>
          {#if open}
            <div class="mm-sec-body" style={`gap:${st.spacing_y}px; padding:${st.spacing_y}px 0 ${Math.max(2, Math.round(st.spacing_y * 0.5))}px 0;`}>
              {@render renderNodes(node.children, inForm)}
            </div>
          {/if}
        </div>
      {/if}

    {:else if node.type === "tree"}
      {@const hidden = isHidden(node.widget)}
      {#if !hidden || showHiddenControls}
        {@const open = isSectionOpen(node.widget, node.defaultOpen)}
        {@const selected = selectedWidgetKey === node.widget.key}
        <div
          class="mm-tree"
          class:mm-selected={selected}
          class:mm-hidden-ghost={hidden}
          style={node.indentPx ? `margin-left:${node.indentPx}px;` : ""}
        >
          <button
            type="button"
            class="mm-tree-header"
            style={`color:${textCss}; gap:${itemInnerX}px;`}
            onclick={(e) => {
              selectControl(node.widget, e);
              toggleSection(node.widget, node.defaultOpen);
            }}
          >
            <svg class="mm-tri" width="9" height="9" viewBox="0 0 10 10" fill={textCss}>
              {#if open}
                <path d="M1 2.5 L9 2.5 L5 8 Z" />
              {:else}
                <path d="M2.5 1 L8 5 L2.5 9 Z" />
              {/if}
            </svg>
            <span>{displayLabel(node.widget) || "Tree"}</span>
          </button>
          {#if open}
            <div class="mm-sec-body" style={`gap:${st.spacing_y}px; padding:${st.spacing_y}px 0 2px ${Math.round(18 * fontScale)}px;`}>
              {@render renderNodes(node.children, inForm)}
            </div>
          {/if}
        </div>
      {/if}

    {:else if node.type === "tab_bar"}
      {@const visibleTabs = showHiddenControls ? node.tabs : node.tabs.filter((tb) => !isHidden(tb.widget))}
      {#if visibleTabs.length > 0}
        {@const activeIdx = getActiveInnerTab(node.widget.key, visibleTabs)}
        <div class="mm-tab-bar-wrap" style={`gap:${st.spacing_y}px;`}>
          <div class="mm-imgui-tabs" style={`border-bottom:1px solid ${tabSelectedCss}; gap:2px;`}>
            {#each visibleTabs as tb, ti (tb.widget.key)}
              {@const isAct = ti === activeIdx}
              {@const tbHidden = isHidden(tb.widget)}
              <button
                type="button"
                class="mm-imgui-tab"
                class:mm-selected={selectedWidgetKey === tb.widget.key}
                class:mm-hidden-ghost={tbHidden}
                style={`background:${isAct ? tabSelectedCss : tabBgCss}; color:${textCss}; border-radius:${tabRadiusPx}px ${tabRadiusPx}px 0 0; padding:${framePadY}px ${framePadX + 2}px;`}
                onclick={(e) => {
                  selectControl(tb.widget, e);
                  openInnerTabs = { ...openInnerTabs, [node.widget.key]: ti };
                }}
              >
                {displayLabel(tb.widget) || `Tab ${ti + 1}`}
              </button>
            {/each}
          </div>
          {#if visibleTabs[activeIdx]}
            <div class="mm-tab-content" style={`gap:${st.spacing_y}px;`}>
              {@render renderNodes(visibleTabs[activeIdx].children, inForm)}
            </div>
          {/if}
        </div>
      {/if}

    {:else if node.type === "child"}
      {@const childH = explicitHeightPx(node.widget) ?? Math.max(80, Math.round(node.height))}
      <div
        class="mm-child-box"
        style={`max-height:${childH}px; background:${childBgCss}; border:${node.bordered ? `${borderW}px solid ${borderCss}` : "none"}; border-radius:${windowRadiusPx}px; padding:${Math.round(st.padding_y * 0.7)}px ${Math.round(st.padding_x * 0.7)}px; gap:${st.spacing_y}px;`}
      >
        {@render renderNodes(node.children, inForm)}
      </div>

    {:else if node.type === "disabled"}
      <div class="mm-disabled" class:is-off={node.disabled} style={`gap:${st.spacing_y}px;`}>
        {@render renderNodes(node.children, inForm)}
      </div>

    {:else if node.type === "form"}
      {@const colSpec = node.labelWidth > 0 ? `${Math.max(80, Math.min(240, Math.round(node.labelWidth)))}px minmax(0, 1fr)` : "38% 62%"}
      <div class="mm-form" style={`gap:${st.spacing_y}px;`}>
        {#each node.rows as row (row.widget.key)}
          <div class="mm-form-row" style={`grid-template-columns:${colSpec}; gap:${st.spacing_x}px;`}>
            <div class="mm-form-label" style={`color:${textCss};`}>{row.label}</div>
            <div class="mm-form-ctrl" style={`gap:${st.spacing_y}px;`}>
              {@render renderNodes(row.children, true)}
            </div>
          </div>
        {/each}
      </div>

    {:else if node.type === "table"}
      <div class="mm-table-wrap" style={`border:${borderW}px solid ${borderCss}; border-radius:${frameRadiusPx}px;`}>
        <table class="mm-table">
          {#if node.headers.length > 0}
            <thead>
              <tr style={`background:${headerBgCss}; border-bottom:${borderW}px solid ${borderCss};`}>
                {#each node.headers as h}
                  <th style={`color:${textCss};`}>{stripImGuiId(h)}</th>
                {/each}
              </tr>
            </thead>
          {/if}
          <tbody>
            {#each node.rows as row, ri}
              <tr style={`border-bottom:1px solid ${borderCss}; background:${ri % 2 === 1 ? "rgba(255,255,255,0.02)" : "transparent"};`}>
                {#each row as cell}
                  <td style={`border-right:1px solid ${borderCss};`}>
                    {#if cell.text}<span style={`color:${textCss};`}>{cell.text}</span>{/if}
                    {#if cell.children.length > 0}
                      <div class="mm-cell-nodes" style={`gap:${st.spacing_y}px;`}>
                        {@render renderNodes(cell.children, inForm)}
                      </div>
                    {/if}
                  </td>
                {/each}
              </tr>
            {/each}
          </tbody>
        </table>
      </div>
    {/if}
  {/each}
{/snippet}

{#snippet renderActiveModBody()}
  {#if skin.enabled && skin.window.replace_default_ui}
    <div class="mm-replaced-banner" style={`border:1px solid ${accentCss}; color:${mutedCss};`}>
      Default menu suppressed in-game (replaced by Custom UI)
    </div>
  {/if}

  {#if panels.length === 0}
    <div class="mm-empty-panel" style={`color:${mutedCss};`}>
      No UI panels detected for {owner || "mod"}. Launch with [Lua] DevMode=1 or inspect offline.
    </div>
  {:else if panels.length > 1}
    <div class="mm-imgui-tabs" style={`border-bottom:1px solid ${tabSelectedCss}; gap:2px; flex:none;`}>
      {#each panels as p (p.panel_id)}
        {@const isAct = activePanel?.panel_id === p.panel_id}
        <button
          type="button"
          class="mm-imgui-tab"
          style={`background:${isAct ? tabSelectedCss : tabBgCss}; color:${textCss}; border-radius:${tabRadiusPx}px ${tabRadiusPx}px 0 0; padding:${framePadY}px ${framePadX + 2}px;`}
          onclick={() => onSelectPanel(p.panel_id)}
        >
          <span>{stripImGuiId(p.title) || `Panel ${p.panel_id}`}</span>
          {#if p.is_hud}<span class="mm-hud-dot mono">HUD</span>{/if}
        </button>
      {/each}
    </div>
    <div class="mm-panel-scroll" style={`gap:${st.spacing_y}px; padding-top:${st.spacing_y}px;`}>
      {#if parsedNodes.length === 0}
        <div class="mm-empty-panel" style={`color:${mutedCss};`}>This panel has no visible widgets.</div>
      {:else}
        {@render renderNodes(parsedNodes, false)}
      {/if}
    </div>
  {:else if activePanel}
    <div class="mm-single-panel-title" style={`color:${accentCss};`}>
      {stripImGuiId(activePanel.title)}
    </div>
    <div class="mm-panel-scroll" style={`gap:${st.spacing_y}px;`}>
      {#if parsedNodes.length === 0}
        <div class="mm-empty-panel" style={`color:${mutedCss};`}>This panel has no visible widgets.</div>
      {:else}
        {@render renderNodes(parsedNodes, false)}
      {/if}
    </div>
  {/if}
{/snippet}

<div class="mm-root">
  <!-- Compact Canvas Control Bar -->
  <div class="mm-canvas-bar">
    <div class="mm-bar-seg">
      <button
        type="button"
        class="mm-bar-btn"
        class:on={renderView === "interactive"}
        onclick={() => (renderView = "interactive")}
      >
        Interactive
      </button>
      <button
        type="button"
        class="mm-bar-btn"
        class:on={renderView === "engine"}
        onclick={() => {
          renderView = "engine";
          void triggerEngineSnap();
        }}
      >
        100% Engine
      </button>
      <button
        type="button"
        class="mm-bar-btn"
        class:on={renderView === "split"}
        onclick={() => {
          renderView = "split";
          void triggerEngineSnap();
        }}
      >
        Split
      </button>
    </div>

    {#if renderView !== "interactive"}
      <button
        type="button"
        class="mm-bar-chip"
        disabled={engineSnapLoading}
        onclick={() => void triggerEngineSnap()}
        title="Re-render from native C++ BSX.Overlay engine"
      >
        {engineSnapLoading ? "Rendering..." : "Refresh"}
      </button>
    {/if}

    <span class="mm-bar-badge mono" title="Active window dimensions">
      {#if isSoloMode}
        ({winX}, {winY}) {winW} x {winH} px
      {:else}
        Hub {winW} x {winH} px
      {/if}
    </span>

    <div class="mm-bar-seg">
      <button
        type="button"
        class="mm-bar-btn mono"
        class:on={viewportRes === "1280x720"}
        onclick={() => (viewportRes = "1280x720")}
      >
        720p
      </button>
      <button
        type="button"
        class="mm-bar-btn mono"
        class:on={viewportRes === "1920x1080"}
        onclick={() => (viewportRes = "1920x1080")}
      >
        1080p
      </button>
    </div>

    <button
      type="button"
      class="mm-bar-chip"
      class:on={showGrid}
      onclick={() => (showGrid = !showGrid)}
      title="Toggle 8px alignment grid"
    >
      Grid 8px
    </button>

    <div class="mm-zoom-group">
      <button type="button" class="mm-bar-btn" title="Zoom out" onclick={() => stepZoom(-0.15)}>-</button>
      <button type="button" class="mm-bar-btn mono" title="Actual size 100%" onclick={setZoom100}>100%</button>
      <button
        type="button"
        class="mm-bar-btn"
        class:on={zoomMode === "fit"}
        title="Fit viewport"
        onclick={setZoomFit}
      >
        Fit
      </button>
      <button type="button" class="mm-bar-btn" title="Zoom in" onclick={() => stepZoom(0.15)}>+</button>
      <span class="mm-zoom-readout mono">{Math.round(effectiveScale * 100)}%</span>
    </div>
  </div>

  <!-- Zoomable / Pannable 16:9 Game Viewport Stage -->
  <!-- svelte-ignore a11y_no_static_element_interactions -->
  <div
    class="mm-stage"
    class:is-panning={panning || spaceHeld}
    bind:this={stageEl}
    onwheel={onStageWheel}
    onpointerdown={onStagePointerDown}
    onpointermove={onStagePointerMove}
    onpointerup={onStagePointerUp}
    onpointercancel={onStagePointerUp}
  >
    <div
      class="mm-viewport"
      data-backdrop="1"
      style={`width:${vpW}px; height:${vpH}px; transform:translate(${panX}px, ${panY}px) scale(${effectiveScale});`}
    >
      <!-- Subtle dark game viewport backdrop + optional 8px grid -->
      <div class="mm-game-bg" data-backdrop="1">
        {#if showGrid}
          <div class="mm-grid-8" data-backdrop="1"></div>
        {/if}
        <div class="mm-vp-label mono" data-backdrop="1">
          {vpW} x {vpH} ({isSoloMode ? "SOLO WINDOW" : "F10 HUB"})
        </div>
      </div>

      <!-- Interactive Dear ImGui Layer -->
      {#if renderView !== "engine"}
        <div class="mm-interactive-layer" data-backdrop="1">
          <!-- HUD Layer Decorations anchored in game viewport space -->
          {@render renderDecorationLayer(hudDecos, vpW, vpH, 12)}

          {#if !isSoloMode}
            <!-- Approximate fallback when the native snapshot tool is unavailable. -->
            <div
              class="mm-imgui-window mm-hub-window"
              style={`left:${winX}px; top:${winY}px; width:${winW}px; height:${winH}px; background:rgba(13, 16, 21, 0.97); border:1px solid #2A2F38; border-radius:4px; color:#F1F2F4; font-size:16px;`}
            >
              {#if !skin.enabled || skin.window.show_hub_title!==false}
              <div class="mm-imgui-titlebar" style={`height:26px; background:#11151B; border-bottom:1px solid #2A2F38; padding:0 8px;`}>
                <svg width="9" height="9" viewBox="0 0 10 10" fill="#F1F2F4">
                  <path d="M1 2.5 L9 2.5 L5 8 Z" />
                </svg>
                <span class="mm-imgui-win-title">{skin.enabled && skin.window.hub_title || "CDAL / BSX"}</span>
                <span class="mm-imgui-close">x</span>
              </div>

              {/if}
              <!-- F10 Hub Interior (WindowPadding 14x12, ItemSpacing 8x6) -->
              <div class="mm-hub-inner" style={`padding:12px 14px; gap:6px;`}>
                {#if skin.enabled && skin.window.show_brand}
                <div class="mm-brand-hdr">
                  <span class="cd-tile" aria-hidden="true">
                    <span class="cd-text">cd</span>
                    <span class="cd-cursor"></span>
                  </span>
                  <span class="cd-wordmark">
                    {#if skin.window.wordmark}
                      <span class="cd-w">{skin.window.wordmark}</span>
                    {:else}
                    <span class="cd-w">cdal</span>
                    <span class="cd-s">/</span>
                    <span class="cd-w">bsx</span>
                    {/if}
                  </span>
                </div>
                <div class="mm-hub-rule"></div>
                {/if}

                <!-- Top Navigation Bar (ui.cpp:2347-2393) -->
                <div class="mm-hub-nav" style={`gap:8px;`}>
                  <span class="mm-hub-nav-btn active" style={`padding:5px 8px;`}>Mods</span>
                  <span class="mm-hub-nav-btn" style={`padding:5px 8px;`}>Hotkeys</span>
                  <span class="mm-hub-nav-btn" style={`padding:5px 8px;`}>Settings</span>
                  <span class="mm-hub-nav-btn" style={`padding:5px 8px;`}>Advanced</span>
                  <span class="mm-hub-nav-btn" style={`padding:5px 8px;`}>Pin &amp; play</span>
                  <span class="mm-hub-nav-btn" style={`padding:5px 8px;`}>[ENG]</span>
                  <span class="mm-hub-esc">Esc to close</span>
                </div>
                <div class="mm-hub-sep"></div>

                <!-- Filter / View / Reload Bar (ui.cpp:2795-2891) -->
                <div class="mm-hub-tools" style={`gap:8px;`}>
                  <div class="mm-hub-filter-wrap">
                    <input
                      type="text"
                      class="mm-hub-filter-inp"
                      value={hubModFilter}
                      placeholder=""
                      style={`height:26px; padding:5px 8px;`}
                      oninput={(e) => (hubModFilter = (e.currentTarget as HTMLInputElement).value)}
                    />
                    <span class="mm-hub-filter-lbl">Filter</span>
                  </div>
                  <span class="mm-hub-nav-btn" style={`padding:5px 8px;`}>Stacked</span>
                  <span class="mm-hub-nav-btn" style={`padding:5px 8px;`}>Reload all</span>
                  <span class="mm-hub-stats">{sidebarMods.length} mods, {panels.length} panels</span>
                </div>
                <div class="mm-hub-sep"></div>

                <!-- Master-Detail Split: 330px Left Sidebar + Skinned Right Content Pane -->
                <div class="mm-hub-split" style={`gap:8px;`}>
                  <!-- 330px Left Sidebar (##mods_sidebar) -->
                  <div class="mm-hub-sidebar" style={`width:${sidebarWidthPx}px;`}>
                    <div class="mm-hub-sidebar-list">
                      {#each sidebarMods as m (m.owner)}
                        {@const isSelMod = m.owner.toLowerCase() === owner.toLowerCase()}
                        {@const isModOn = m.enabled !== false}
                        <div class="mm-sidebar-row">
                          <span class="mm-sb-chk">
                            {#if isModOn}
                              <svg width="12" height="12" viewBox="0 0 14 14" fill="none" stroke="#F04B60" stroke-width="2.4" stroke-linecap="square">
                                <path d="M2.2 7.2 L5.6 10.6 L11.8 3.4" />
                              </svg>
                            {/if}
                          </span>
                          <button
                            type="button"
                            class="mm-sb-item"
                            class:sel={isSelMod}
                            onclick={() => onSelectMod?.(m.owner)}
                          >
                            <span class="mm-sb-name">{m.name}</span>
                            {#if m.panelCount !== undefined && m.panelCount > 0}
                              <span class="mm-sb-cnt">({m.panelCount})</span>
                            {/if}
                          </button>
                        </div>
                      {/each}
                    </div>
                    <div class="mm-hub-sep"></div>
                    <div class="mm-sb-footer">
                      <span class="mm-sb-summary">Installed: {activeModsCount}/{sidebarMods.length} active</span>
                      <div class="mm-sb-btns">
                        <span class="mm-hub-nav-btn" style={`padding:3px 7px;`}>All on</span>
                        <span class="mm-hub-nav-btn" style={`padding:3px 7px;`}>All off</span>
                      </div>
                    </div>
                  </div>

                  <!-- Right Content Pane (##mods_detail: receives mod's active skin, bg_image, nine_slice, header_image, menu_bg/menu_fg decorations) -->
                  <div
                    class="mm-hub-detail"
                    style={`background:${skin.enabled ? (skin.style.child_bg ? childBgCss : windowBgCss) : childBgCss}; border:${borderW}px solid ${borderCss}; border-radius:${windowRadiusPx}px; padding:${st.padding_y}px ${st.padding_x}px; gap:${st.spacing_y}px; color:${textCss}; font-size:${fontSizePx}px;`}
                  >
                    <!-- Skinned Background Texture -->
                    {#if bgImageUrl}
                      <div
                        class="mm-tex-bg"
                        style={`background-image:url("${bgImageUrl.replace(/"/g, '\\"')}"); ${bgFitCss(skin.window.bg_fit)} opacity:${skin.window.bg_opacity ?? 1};`}
                      ></div>
                      {#if skin.window.bg_tint && skin.window.bg_tint.toUpperCase() !== "#FFFFFFFF"}
                        <div class="mm-tex-tint" style={`background:${hexToCssRgba(skin.window.bg_tint, "transparent")};`}></div>
                      {/if}
                    {/if}
                    <!-- Skinned 9-Slice Frame -->
                    {#if nineSliceUrl && skin.window.nine_slice}
                      <div class="mm-ns-layer" style={nineSliceBoxStyle(skin.window.nine_slice, nineSliceUrl, 1)}></div>
                    {/if}
                    <!-- Menu Background Art Decorations -->
                    {@render renderDecorationLayer(menuBgDecos, Math.max(240, winW - sidebarWidthPx - 36), Math.max(200, winH - 170), 2)}

                    <div class="mm-detail-content" style={`gap:${st.spacing_y}px;`}>
                      {#if headerImageUrl}
                        <div
                          class="mm-header-banner"
                          style={`height:${headerBannerH}px; background-image:url("${headerImageUrl.replace(/"/g, '\\"')}"); border-radius:${frameRadiusPx}px;`}
                        ></div>
                      {/if}

                      <!-- Mod Detail Header (ui.cpp:3062-3140) -->
                      <div class="mm-detail-hdr">
                        {#if skin.enabled && skin.window.show_banner}
                          <span class="mm-detail-modname" style={`color:${accentCss};`}>{skin.window.heading||modTitle||owner}</span>
                        {/if}
                        <span class="mm-detail-pill">[Active]</span>
                        <span class="mm-detail-act" style={`background:${frameBgCss}; border:${borderW}px solid ${borderCss}; color:${textCss}; border-radius:${frameRadiusPx}px;`}>Pin</span>
                        <span class="mm-detail-act" style={`background:${frameBgCss}; border:${borderW}px solid ${borderCss}; color:${textCss}; border-radius:${frameRadiusPx}px;`}>In Hub</span>
                        <span class="mm-detail-act" style={`background:${frameBgCss}; border:${borderW}px solid ${borderCss}; color:${textCss}; border-radius:${frameRadiusPx}px;`}>Pop out</span>
                        <span class="mm-detail-act" style={`background:${frameBgCss}; border:${borderW}px solid ${borderCss}; color:${textCss}; border-radius:${frameRadiusPx}px;`}>INI</span>
                        <span class="mm-detail-act" style={`background:${frameBgCss}; border:${borderW}px solid ${borderCss}; color:${textCss}; border-radius:${frameRadiusPx}px;`}>Reload</span>
                      </div>
                      <div class="mm-sep" style={`background:${borderCss};`}></div>

                      {@render renderActiveModBody()}
                    </div>

                    <!-- Menu Foreground Art Decorations -->
                    {@render renderDecorationLayer(menuFgDecos, Math.max(240, winW - sidebarWidthPx - 36), Math.max(200, winH - 170), 6)}
                  </div>
                </div>
              </div>

              <!-- Direct Resize Handles for Hub Window -->
              {#if onResizeWindow}
                <div class="mm-rh-e" title="Drag to resize width" onpointerdown={(e) => startWindowResize("e", e)}></div>
                <div class="mm-rh-s" title="Drag to resize height" onpointerdown={(e) => startWindowResize("s", e)}></div>
                <div class="mm-rh-se" title="Drag to resize window" onpointerdown={(e) => startWindowResize("se", e)}></div>
              {/if}
              <div class="mm-resize-grip" style={`border-right-color:${borderCss}; border-bottom-color:${borderCss};`}></div>
            </div>
          {:else}
            <!-- TRUE SOLO FLOATING MOD WINDOW (matches bsx/overlay/ui.cpp:4140-4224) -->
            <div
              class="mm-imgui-window mm-solo-window"
              style={`left:${winX}px; top:${winY}px; width:${winW}px; height:${winH}px; background:${windowBgCss}; border:${borderW}px solid ${borderCss}; border-radius:${windowRadiusPx}px; color:${textCss}; font-size:${fontSizePx}px;`}
            >
              <!-- Skinned Background Texture -->
              {#if bgImageUrl}
                <div
                  class="mm-tex-bg"
                  style={`background-image:url("${bgImageUrl.replace(/"/g, '\\"')}"); ${bgFitCss(skin.window.bg_fit)} opacity:${skin.window.bg_opacity ?? 1};`}
                ></div>
                {#if skin.window.bg_tint && skin.window.bg_tint.toUpperCase() !== "#FFFFFFFF"}
                  <div class="mm-tex-tint" style={`background:${hexToCssRgba(skin.window.bg_tint, "transparent")};`}></div>
                {/if}
              {/if}
              <!-- Skinned 9-Slice Frame -->
              {#if nineSliceUrl && skin.window.nine_slice}
                <div class="mm-ns-layer" style={nineSliceBoxStyle(skin.window.nine_slice, nineSliceUrl, 1)}></div>
              {/if}
              <!-- Menu Background Art Decorations -->
              {@render renderDecorationLayer(menuBgDecos, winW, winH, 2)}

              <!-- Solo Title Bar (draggable!) -->
              {#if !(skin.enabled && skin.window.no_title_bar)}
                <div
                  class="mm-imgui-titlebar mm-draggable-bar"
                  style={`height:${frameHeightPx}px; background:${titleBgCss}; border-bottom:${borderW}px solid ${borderCss}; padding:0 ${framePadX}px; color:${textCss};`}
                  title="Drag to reposition solo window"
                  onpointerdown={startWindowMove}
                >
                  <svg width="9" height="9" viewBox="0 0 10 10" fill={textCss}>
                    <path d="M1 2.5 L9 2.5 L5 8 Z" />
                  </svg>
                  <span class="mm-imgui-win-title">{modTitle || owner}</span>
                  <span class="mm-solo-coords mono" style={`color:${mutedCss};`}>
                    {winX},{winY} {winW}x{winH}
                  </span>
                  <span class="mm-imgui-close">x</span>
                </div>
              {:else}
                <div
                  class="mm-solo-drag-strip"
                  title="Drag to reposition frameless window"
                  onpointerdown={startWindowMove}
                ></div>
              {/if}

              <!-- Solo Window Interior -->
              <div class="mm-solo-inner" style={`padding:${st.padding_y}px ${st.padding_x}px; gap:${st.spacing_y}px;`}>
                {#if headerImageUrl}
                  <div
                    class="mm-header-banner"
                    style={`height:${headerBannerH}px; background-image:url("${headerImageUrl.replace(/"/g, '\\"')}"); border-radius:${frameRadiusPx}px;`}
                  ></div>
                {/if}

                <!-- Solo Action Row (ui.cpp:4144-4165) -->
                <div class="mm-solo-actions" style={`gap:${st.spacing_x}px;`}>
                  <span class="mm-detail-act" style={`background:${frameBgCss}; border:${borderW}px solid ${borderCss}; color:${textCss}; border-radius:${frameRadiusPx}px; padding:${framePadY}px ${framePadX}px;`}>Move to Hub</span>
                  <span class="mm-detail-act" style={`background:${frameBgCss}; border:${borderW}px solid ${borderCss}; color:${textCss}; border-radius:${frameRadiusPx}px; padding:${framePadY}px ${framePadX}px;`}>Window hotkey: None</span>
                  <span class="mm-detail-act" style={`background:${frameBgCss}; border:${borderW}px solid ${borderCss}; color:${textCss}; border-radius:${frameRadiusPx}px; padding:${framePadY}px ${framePadX}px;`}>Close</span>
                </div>
                <div class="mm-sep" style={`background:${borderCss};`}></div>

                {@render renderActiveModBody()}

                <div class="mm-sep" style={`background:${borderCss};`}></div>
                <div class="mm-solo-footer" style={`color:${mutedCss};`}>Esc to close</div>
              </div>

              <!-- Menu Foreground Art Decorations -->
              {@render renderDecorationLayer(menuFgDecos, winW, winH, 6)}

              <!-- Direct Resize Handles for Solo Window -->
              {#if onResizeWindow && !(skin.enabled && skin.window.resizable === false)}
                <div class="mm-rh-e" title="Drag to resize width" onpointerdown={(e) => startWindowResize("e", e)}></div>
                <div class="mm-rh-s" title="Drag to resize height" onpointerdown={(e) => startWindowResize("s", e)}></div>
                <div class="mm-rh-se" title="Drag to resize window" onpointerdown={(e) => startWindowResize("se", e)}></div>
              {/if}
              {#if !(skin.enabled && skin.window.resizable === false)}
                <div class="mm-resize-grip" style={`border-right-color:${borderCss}; border-bottom-color:${borderCss};`}></div>
              {/if}
            </div>
          {/if}
        </div>
      {/if}

      <!-- 100% Native BSX.Overlay Engine Framebuffer Layer (Full or Split) -->
      {#if renderView === "engine" || renderView === "split"}
        <div
          class="mm-engine-layer"
          style={renderView === "split" ? `clip-path:inset(0 0 0 ${splitPct}%);` : ""}
        >
          {#if engineSnapUrl}
            <img
              src={engineSnapUrl}
              alt="Native BSX.Overlay C++ D3D11 framebuffer"
              class="mm-engine-img"
              draggable="false"
            />
          {:else if engineSnapLoading}
            <div class="mm-engine-state">Rendering literal C++ Dear ImGui + D3D11 framebuffer...</div>
          {:else if engineSnapError}
            <div class="mm-engine-state is-err">{engineSnapError}</div>
          {:else}
            <div class="mm-engine-state">Click Refresh to render native BSX.Overlay PNG.</div>
          {/if}
        </div>
      {/if}

      <!-- Draggable Split Comparator Handle -->
      {#if renderView === "split"}
        <div
          class="mm-split-line"
          style={`left:${splitPct}%;`}
          title="Drag to compare Interactive vs 100% Native C++ Engine"
          onpointerdown={(e) => {
            e.stopPropagation();
            draggingSplit = true;
            stageEl?.setPointerCapture(e.pointerId);
          }}
        >
          <span class="mm-split-pill mono">Interactive | C++ Engine</span>
          <span class="mm-split-knob"></span>
        </div>
      {/if}
    </div>

    {#if renderView !== "interactive" && engineSnapRect}
      <div class="mm-engine-meta mono">
        Engine rect: ({Math.round(engineSnapRect[0])}, {Math.round(engineSnapRect[1])}) {Math.round(engineSnapRect[2])} x {Math.round(engineSnapRect[3])} px
      </div>
    {/if}
  </div>
</div>

<style>
  .mm-root {
    flex: 1;
    min-width: 0;
    min-height: 0;
    display: flex;
    flex-direction: column;
    background: #0A0D12;
    overflow: hidden;
  }

  .mm-canvas-bar {
    flex: none;
    display: flex;
    align-items: center;
    flex-wrap: wrap;
    gap: 6px;
    padding: 5px 10px;
    background: #11151B;
    border-bottom: 1px solid #232831;
    user-select: none;
  }

  .mm-bar-seg {
    display: inline-flex;
    border: 1px solid #2A2F38;
    border-radius: 3px;
    overflow: hidden;
    background: #0D1015;
  }

  .mm-bar-btn {
    border: none;
    border-radius: 0;
    background: transparent;
    color: #A0A7B2;
    font-size: 11px;
    font-weight: 600;
    padding: 3px 8px;
    min-height: 22px;
    cursor: pointer;
    white-space: nowrap;
  }

  .mm-bar-btn:hover {
    background: #1C2129;
    color: #F1F2F4;
  }

  .mm-bar-btn.on {
    background: #D7263D;
    color: #FFFFFF;
  }

  .mm-bar-chip {
    border: 1px solid #2A2F38;
    border-radius: 3px;
    background: #171B22;
    color: #A0A7B2;
    font-size: 11px;
    font-weight: 600;
    padding: 2px 8px;
    min-height: 22px;
    cursor: pointer;
    white-space: nowrap;
  }

  .mm-bar-chip:hover {
    background: #1C2129;
    color: #F1F2F4;
  }

  .mm-bar-chip.on {
    border-color: #F04B60;
    color: #F04B60;
  }

  .mm-bar-badge {
    font-size: 11px;
    color: #A0A7B2;
    background: #0D1015;
    border: 1px solid #232831;
    border-radius: 3px;
    padding: 2px 7px;
    white-space: nowrap;
  }

  .mm-zoom-group {
    margin-left: auto;
    display: inline-flex;
    align-items: center;
    border: 1px solid #2A2F38;
    border-radius: 3px;
    overflow: hidden;
    background: #0D1015;
  }

  .mm-zoom-readout {
    font-size: 11px;
    color: #F1F2F4;
    padding: 0 7px;
    border-left: 1px solid #232831;
    min-width: 44px;
    text-align: center;
  }

  .mm-stage {
    position: relative;
    flex: 1;
    min-width: 0;
    min-height: 0;
    overflow: hidden;
    display: flex;
    align-items: center;
    justify-content: center;
    background: #080A0E;
    user-select: none;
  }

  .mm-stage.is-panning {
    cursor: grab;
  }

  .mm-viewport {
    position: relative;
    flex: none;
    transform-origin: center center;
    border: 1px solid #232831;
    background: #0B0E14;
    overflow: hidden;
    font-family: "Segoe UI", system-ui, -apple-system, sans-serif;
    line-height: 1.15;
  }

  .mm-game-bg {
    position: absolute;
    inset: 0;
    background: #090C11;
    z-index: 0;
  }

  .mm-grid-8 {
    position: absolute;
    inset: 0;
    background-image:
      linear-gradient(to right, rgba(255, 255, 255, 0.045) 1px, transparent 1px),
      linear-gradient(to bottom, rgba(255, 255, 255, 0.045) 1px, transparent 1px),
      linear-gradient(to right, rgba(255, 255, 255, 0.09) 1px, transparent 1px),
      linear-gradient(to bottom, rgba(255, 255, 255, 0.09) 1px, transparent 1px);
    background-size: 8px 8px, 8px 8px, 64px 64px, 64px 64px;
    pointer-events: none;
  }

  .mm-vp-label {
    position: absolute;
    left: 12px;
    bottom: 8px;
    font-size: 11px;
    color: rgba(160, 167, 178, 0.35);
    letter-spacing: 0.06em;
    pointer-events: none;
  }

  .mm-interactive-layer {
    position: absolute;
    inset: 0;
    z-index: 2;
  }

  .mm-engine-layer {
    position: absolute;
    inset: 0;
    z-index: 20;
    pointer-events: none;
    display: flex;
    align-items: center;
    justify-content: center;
    background: transparent;
  }

  .mm-engine-img {
    width: 100%;
    height: 100%;
    display: block;
    object-fit: fill;
    image-rendering: pixelated;
  }

  .mm-engine-state {
    padding: 12px 18px;
    background: rgba(13, 16, 21, 0.94);
    border: 1px solid #2A2F38;
    border-radius: 3px;
    color: #A0A7B2;
    font-size: 13px;
    max-width: 480px;
    text-align: center;
  }

  .mm-engine-state.is-err {
    border-color: #F07A6A;
    color: #F07A6A;
  }

  .mm-split-line {
    position: absolute;
    top: 0;
    bottom: 0;
    width: 2px;
    margin-left: -1px;
    background: #F04B60;
    z-index: 30;
    cursor: ew-resize;
    pointer-events: auto;
  }

  .mm-split-pill {
    position: absolute;
    top: 8px;
    left: 50%;
    transform: translateX(-50%);
    background: #D7263D;
    color: #FFFFFF;
    font-size: 10px;
    font-weight: 700;
    padding: 2px 7px;
    border-radius: 2px;
    white-space: nowrap;
  }

  .mm-split-knob {
    position: absolute;
    top: 50%;
    left: 50%;
    width: 14px;
    height: 28px;
    transform: translate(-50%, -50%);
    background: #F04B60;
    border: 1px solid #FFFFFF;
    border-radius: 2px;
  }

  .mm-engine-meta {
    position: absolute;
    right: 10px;
    bottom: 8px;
    z-index: 25;
    font-size: 10.5px;
    color: #A0A7B2;
    background: rgba(13, 16, 21, 0.88);
    border: 1px solid #232831;
    border-radius: 2px;
    padding: 2px 7px;
    pointer-events: none;
  }

  /* ImGui Window Chrome */
  .mm-imgui-window {
    position: absolute;
    display: flex;
    flex-direction: column;
    box-sizing: border-box;
    overflow: hidden;
    z-index: 6;
  }

  .mm-imgui-titlebar {
    position: relative;
    z-index: 4;
    display: flex;
    align-items: center;
    gap: 6px;
    flex: none;
    box-sizing: border-box;
  }

  .mm-draggable-bar {
    cursor: grab;
  }

  .mm-solo-drag-strip {
    position: absolute;
    top: 0;
    left: 0;
    right: 0;
    height: 10px;
    z-index: 8;
    cursor: grab;
  }

  .mm-imgui-win-title {
    flex: 1;
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    font-weight: 400;
  }

  .mm-solo-coords {
    font-size: 11px;
    flex: none;
  }

  .mm-imgui-close {
    flex: none;
    width: 18px;
    text-align: center;
    opacity: 0.75;
    font-size: 13px;
  }

  /* F10 Hub Interior */
  .mm-hub-inner {
    flex: 1;
    min-height: 0;
    display: flex;
    flex-direction: column;
    box-sizing: border-box;
  }

  .mm-brand-hdr {
    display: flex;
    align-items: center;
    gap: 9px;
    height: 22px;
    flex: none;
  }

  .cd-tile {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 1.5px;
    width: 22px;
    height: 22px;
    border-radius: 3px;
    background: #F1F2F4;
    flex: none;
  }

  .cd-text {
    font: 700 11.5px/1 "Segoe UI", system-ui, sans-serif;
    color: #0D1015;
    letter-spacing: -0.04em;
  }

  .cd-cursor {
    width: 3px;
    height: 10px;
    background: #F04B60;
    display: inline-block;
  }

  .cd-wordmark {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    font-size: 15.5px;
    font-weight: 500;
    flex: none;
  }

  .cd-w {
    color: #F1F2F4;
  }

  .cd-s {
    color: #8A919C;
  }


  .mm-hub-rule {
    height: 1px;
    background: #232831;
    flex: none;
    margin-bottom: 2px;
  }

  .mm-hub-nav,
  .mm-hub-tools {
    display: flex;
    align-items: center;
    flex-wrap: nowrap;
    flex: none;
    overflow: hidden;
  }

  .mm-hub-nav-btn {
    display: inline-flex;
    align-items: center;
    background: #171B22;
    border: 1px solid #2A2F38;
    border-radius: 3px;
    color: #F1F2F4;
    font-size: inherit;
    white-space: nowrap;
    flex: none;
  }

  .mm-hub-nav-btn.active {
    background: #D7263D;
    border-color: #D7263D;
    color: #FFFFFF;
  }

  .mm-hub-esc,
  .mm-hub-stats {
    color: #A0A7B2;
    white-space: nowrap;
    font-size: 0.92em;
  }

  .mm-hub-sep {
    height: 1px;
    background: #232831;
    flex: none;
  }

  .mm-hub-filter-wrap {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    flex: none;
  }

  .mm-hub-filter-inp {
    width: 240px;
    box-sizing: border-box;
    background: #171B22;
    border: 1px solid #2A2F38;
    border-radius: 3px;
    color: #F1F2F4;
    font: inherit;
  }

  .mm-hub-filter-lbl {
    color: #F1F2F4;
    white-space: nowrap;
  }

  .mm-hub-split {
    flex: 1;
    min-height: 0;
    display: flex;
    align-items: stretch;
  }

  .mm-hub-sidebar {
    flex: none;
    background: rgba(17, 21, 27, 0.96);
    border: 1px solid #2A2F38;
    border-radius: 4px;
    padding: 8px 10px;
    display: flex;
    flex-direction: column;
    gap: 6px;
    box-sizing: border-box;
    overflow: hidden;
  }

  .mm-hub-sidebar-list {
    flex: 1;
    min-height: 0;
    overflow: auto;
    display: flex;
    flex-direction: column;
    gap: 4px;
  }

  .mm-sidebar-row {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
  }

  .mm-sb-chk {
    width: 20px;
    height: 20px;
    flex: none;
    background: #171B22;
    border: 1px solid #2A2F38;
    border-radius: 3px;
    display: inline-grid;
    place-items: center;
  }

  .mm-sb-item {
    all: unset;
    flex: 1;
    min-width: 0;
    display: flex;
    align-items: center;
    gap: 5px;
    padding: 3px 6px;
    border-radius: 2px;
    color: #F1F2F4;
    cursor: pointer;
    box-sizing: border-box;
  }

  .mm-sb-item:hover {
    background: #1C2129;
  }

  .mm-sb-item.sel {
    background: #171B22;
    outline: 1px solid #2A2F38;
  }

  .mm-sb-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .mm-sb-cnt {
    color: #A0A7B2;
    flex: none;
  }

  .mm-sb-footer {
    flex: none;
    display: flex;
    flex-direction: column;
    gap: 5px;
  }

  .mm-sb-summary {
    color: #A0A7B2;
    font-size: 0.9em;
  }

  .mm-sb-btns {
    display: flex;
    gap: 6px;
  }

  /* Skinned Right Detail Pane / Solo Body */
  .mm-hub-detail {
    position: relative;
    flex: 1;
    min-width: 0;
    min-height: 0;
    display: flex;
    flex-direction: column;
    box-sizing: border-box;
    overflow: hidden;
  }

  .mm-detail-content {
    position: relative;
    z-index: 4;
    flex: 1;
    min-height: 0;
    display: flex;
    flex-direction: column;
  }

  .mm-solo-inner {
    position: relative;
    z-index: 4;
    flex: 1;
    min-height: 0;
    display: flex;
    flex-direction: column;
    box-sizing: border-box;
  }

  .mm-tex-bg,
  .mm-tex-tint,
  .mm-ns-layer {
    position: absolute;
    inset: 0;
    pointer-events: none;
  }

  .mm-tex-bg {
    z-index: 0;
  }

  .mm-tex-tint {
    z-index: 1;
    mix-blend-mode: multiply;
  }

  .mm-ns-layer {
    z-index: 1;
    box-sizing: border-box;
  }

  .mm-header-banner {
    width: 100%;
    flex: none;
    background-size: cover;
    background-position: center;
    background-repeat: no-repeat;
  }

  .mm-detail-hdr,
  .mm-solo-actions {
    display: flex;
    align-items: center;
    flex-wrap: wrap;
    gap: 6px;
    flex: none;
  }

  .mm-detail-modname {
    font-weight: 600;
  }

  .mm-detail-pill {
    color: #6CC08A;
    font-size: 0.92em;
  }

  .mm-detail-act {
    display: inline-flex;
    align-items: center;
    padding: 3px 7px;
    font-size: 0.92em;
    white-space: nowrap;
  }

  .mm-solo-footer {
    flex: none;
    font-size: 0.88em;
  }

  .mm-replaced-banner {
    padding: 4px 8px;
    border-radius: 3px;
    font-size: 0.85em;
    background: rgba(240, 75, 96, 0.08);
    flex: none;
  }

  .mm-single-panel-title {
    font-weight: 600;
    flex: none;
  }

  .mm-panel-scroll {
    flex: 1;
    min-height: 0;
    overflow: auto;
    display: flex;
    flex-direction: column;
  }

  .mm-empty-panel {
    padding: 18px 8px;
    text-align: center;
    font-size: 0.9em;
  }

  /* Decorations */
  .mm-deco {
    position: absolute;
    box-sizing: border-box;
    cursor: move;
    pointer-events: auto;
  }

  .mm-deco:hover {
    outline: 1px dashed rgba(240, 75, 96, 0.6);
  }

  .mm-deco.mm-deco-selected {
    outline: 1.5px solid #F04B60 !important;
  }

  .mm-deco-img,
  .mm-deco-ns,
  .mm-deco-rect,
  .mm-deco-svg {
    width: 100%;
    height: 100%;
    display: block;
    box-sizing: border-box;
  }

  .mm-deco-text {
    width: 100%;
    height: 100%;
    display: flex;
    align-items: center;
    white-space: pre-wrap;
    overflow: hidden;
  }

  .mm-deco-placeholder {
    width: 100%;
    height: 100%;
    display: flex;
    flex-direction: column;
    align-items: center;
    justify-content: center;
    gap: 2px;
    border: 1px dashed #6B727D;
    background: rgba(17, 21, 27, 0.6);
    color: #A0A7B2;
    font-size: 11px;
    box-sizing: border-box;
  }

  .mm-deco-ph-name {
    font-size: 10px;
    max-width: 90%;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .mm-deco-tag {
    position: absolute;
    top: -16px;
    left: 0;
    background: #F04B60;
    color: #FFFFFF;
    font-size: 9.5px;
    font-weight: 700;
    padding: 1px 4px;
    border-radius: 2px;
    white-space: nowrap;
    pointer-events: none;
  }

  /* Direct Resize Handles */
  .mm-rh-e {
    position: absolute;
    top: 8px;
    bottom: 12px;
    right: -4px;
    width: 8px;
    cursor: ew-resize;
    z-index: 15;
  }

  .mm-rh-s {
    position: absolute;
    left: 8px;
    right: 12px;
    bottom: -4px;
    height: 8px;
    cursor: ns-resize;
    z-index: 15;
  }

  .mm-rh-se {
    position: absolute;
    right: -5px;
    bottom: -5px;
    width: 12px;
    height: 12px;
    background: #F04B60;
    border: 1.5px solid #FFFFFF;
    border-radius: 2px;
    cursor: nwse-resize;
    z-index: 16;
  }

  .mm-resize-grip {
    position: absolute;
    right: 3px;
    bottom: 3px;
    width: 8px;
    height: 8px;
    border-right: 2px solid;
    border-bottom: 2px solid;
    opacity: 0.55;
    pointer-events: none;
    z-index: 10;
  }

  /* Dear ImGui Widget Primitives */
  .mm-item {
    position: relative;
    min-width: 0;
    border-radius: 2px;
    outline: 1px solid transparent;
    outline-offset: 1px;
  }

  .mm-item:hover {
    outline-color: rgba(240, 75, 96, 0.45);
  }

  .mm-item.mm-selected,
  .mm-section.mm-selected,
  .mm-tree.mm-selected,
  .mm-imgui-tab.mm-selected {
    outline: 1.5px solid #F04B60 !important;
    outline-offset: 1px;
  }

  .mm-hidden-ghost {
    opacity: 0.35;
    outline: 1px dashed #6B727D;
  }

  .mm-inline-row {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    min-width: 0;
  }

  .mm-item.mm-inline {
    flex: 0 1 auto;
  }

  .mm-item.mm-inline.mm-inline-stretch {
    flex: 1 1 160px;
  }

  .mm-imgui-row {
    display: flex;
    align-items: center;
    min-width: 0;
    width: 100%;
  }

  .mm-imgui-row.mm-align-top {
    align-items: flex-start;
  }

  .mm-right-label {
    flex: 0 1 auto;
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .mm-text {
    line-height: 1.25;
    white-space: pre-wrap;
    word-break: break-word;
  }

  .mm-text.mm-wrap {
    white-space: normal;
  }

  .mm-sep {
    height: 1px;
    width: 100%;
    flex: none;
    margin: 2px 0;
  }

  .mm-sep-text {
    display: flex;
    align-items: center;
    gap: 8px;
    margin: 2px 0;
  }

  .mm-sep-lead {
    width: 16px;
    height: 1px;
    flex: none;
  }

  .mm-sep-line {
    flex: 1;
    height: 1px;
  }

  .mm-sep-lbl {
    font-weight: 600;
  }

  .mm-spacing {
    width: 100%;
  }

  .mm-btn {
    font: inherit;
    font-weight: 400;
    line-height: 1;
    cursor: pointer;
    white-space: nowrap;
    box-sizing: border-box;
    display: inline-flex;
    align-items: center;
    justify-content: center;
  }

  .mm-btn:hover {
    filter: brightness(1.14);
  }

  .mm-check-row {
    all: unset;
    display: inline-flex;
    align-items: center;
    cursor: pointer;
    min-width: 0;
  }

  .mm-check-box {
    display: inline-grid;
    place-items: center;
    flex: none;
    box-sizing: border-box;
  }

  .mm-check-lbl {
    line-height: 1.2;
  }

  /* Pure Dear ImGui Slider (recessed track, centered value, solid grab thumb, NO fake fill) */
  .mm-slider-box {
    position: relative;
    display: flex;
    align-items: center;
    justify-content: center;
    overflow: hidden;
    min-width: 72px;
    box-sizing: border-box;
  }

  .mm-slider-grab {
    position: absolute;
    top: 2px;
    bottom: 2px;
    pointer-events: none;
  }

  .mm-slider-val {
    position: relative;
    z-index: 1;
    pointer-events: none;
    line-height: 1;
  }

  .mm-slider-native {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    opacity: 0;
    cursor: ew-resize;
    margin: 0;
    z-index: 2;
  }

  .mm-progress {
    position: relative;
    overflow: hidden;
    display: flex;
    align-items: center;
    justify-content: center;
    box-sizing: border-box;
  }

  .mm-progress-fill {
    position: absolute;
    left: 0;
    top: 0;
    bottom: 0;
  }

  .mm-progress-txt {
    position: relative;
    z-index: 1;
  }

  .mm-combo-box {
    position: relative;
    display: flex;
    align-items: center;
    min-width: 72px;
    box-sizing: border-box;
    overflow: hidden;
  }

  .mm-select {
    appearance: none;
    -webkit-appearance: none;
    background: transparent;
    border: none;
    font: inherit;
    width: 100%;
    height: 100%;
    min-height: 0;
    box-sizing: border-box;
    cursor: pointer;
    outline: none;
  }

  .mm-select option {
    background: #11151B;
    color: #F1F2F4;
  }

  .mm-combo-arrow {
    position: absolute;
    right: 0;
    top: 0;
    bottom: 0;
    display: grid;
    place-items: center;
    pointer-events: none;
    box-sizing: border-box;
  }

  .mm-input,
  .mm-textarea {
    font: inherit;
    min-width: 72px;
    min-height: 0;
    box-sizing: border-box;
    outline: none;
  }

  .mm-listbox-wrap {
    display: flex;
    flex-direction: column;
    min-width: 0;
  }

  .mm-listbox {
    overflow: auto;
    display: flex;
    flex-direction: column;
    gap: 2px;
    box-sizing: border-box;
  }

  .mm-listbox-row {
    all: unset;
    cursor: pointer;
    display: flex;
    align-items: center;
    padding: 2px 5px;
    border-radius: 2px;
    min-width: 0;
  }

  .mm-listbox-row:hover {
    background: #1C2129;
  }

  .mm-lb-lbl {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .mm-listbox-empty,
  .mm-listbox-more {
    padding: 6px;
    text-align: center;
  }

  .mm-color-edit4 {
    display: flex;
    align-items: center;
    min-width: 140px;
  }

  .mm-color-ch {
    flex: 1;
    min-width: 0;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    font-size: 0.86em;
    box-sizing: border-box;
    overflow: hidden;
  }

  .mm-color-swatch {
    flex: none;
    display: inline-block;
    box-sizing: border-box;
  }

  .mm-section,
  .mm-tree {
    display: flex;
    flex-direction: column;
  }

  .mm-sec-header {
    display: flex;
    align-items: center;
    width: 100%;
    text-align: left;
    font: inherit;
    font-weight: 400;
    min-height: 0;
    cursor: pointer;
    box-sizing: border-box;
  }

  .mm-tree-header {
    all: unset;
    display: inline-flex;
    align-items: center;
    cursor: pointer;
    padding: 2px 0;
  }

  .mm-tri {
    flex: none;
  }

  .mm-sec-body,
  .mm-tab-bar-wrap,
  .mm-tab-content,
  .mm-child-box,
  .mm-disabled,
  .mm-form,
  .mm-form-ctrl,
  .mm-cell-nodes {
    display: flex;
    flex-direction: column;
    min-width: 0;
  }

  .mm-imgui-tabs {
    display: flex;
    flex-wrap: wrap;
    align-items: flex-end;
  }

  .mm-imgui-tab {
    border: none;
    font: inherit;
    font-weight: 400;
    min-height: 0;
    cursor: pointer;
    display: inline-flex;
    align-items: center;
    gap: 5px;
    line-height: 1;
  }

  .mm-hud-dot {
    font-size: 9px;
    padding: 0 4px;
    border: 1px solid currentColor;
    border-radius: 2px;
    opacity: 0.85;
  }

  .mm-child-box {
    overflow: auto;
    box-sizing: border-box;
  }

  .mm-disabled.is-off {
    opacity: 0.5;
    pointer-events: none;
  }

  .mm-form-row {
    display: grid;
    align-items: center;
  }

  .mm-form-label {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .mm-table-wrap {
    overflow: auto;
  }

  .mm-table {
    width: 100%;
    border-collapse: collapse;
  }

  .mm-table th,
  .mm-table td {
    padding: 4px 6px;
    text-align: left;
  }

  .mm-table td:last-child {
    border-right: none !important;
  }
</style>
