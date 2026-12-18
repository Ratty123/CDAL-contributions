<script lang="ts">
  // Companion Files: modern scoped explorer for bin64, CDAL, BSX, scripts, plugins, and logs.
  import { tick } from "svelte";
  import Icon from "../lib/Icon.svelte";
  import CopyButton from "../lib/CopyButton.svelte";
  import { highlightCodeLines } from "../lib/highlight";
  import { api, pickFolder, type GameDirEntry, type GameDirListing, type GameFilePreview, type GameScriptShortcut } from "../lib/api";
  import { store } from "../lib/store.svelte";
  import { t, tn } from "../lib/i18n.svelte";

  type SortKey = "name" | "size" | "modified";

  let listing = $state<GameDirListing | null>(null);
  let loading = $state(false);
  let error = $state("");
  let filter = $state("");
  let showAllRoot = $state(false);
  let sortBy = $state<SortKey>("name");
  let sortAsc = $state(true);

  let selectedRel = $state<string | null>(null);
  let preview = $state<GameFilePreview | null>(null);
  let previewBusy = $state(false);
  let previewError = $state("");
  let previewPre = $state<HTMLDivElement | null>(null);
  let wrapLines = $state(false);
  let pendingAutoPreview = $state<string | null>(null);
  let removeTarget = $state<{ scriptId: string; name: string } | null>(null);
  let removing = $state(false);

  const game = $derived(store.player?.local?.bin64 ?? store.game ?? null);
  const rel = $derived(store.filesRel);
  const inScriptsRoot = $derived(rel.toLowerCase() === "bsx/scripts");

  const isAsiView = $derived(rel === "@asi");

  const crumbs = $derived.by(() => {
    if (rel === "@asi") return [{ label: "bin64", rel: "" }, { label: t("ASI mods"), rel: "@asi" }];
    const parts = rel ? rel.split("/").filter(Boolean) : [];
    const out: { label: string; rel: string }[] = [{ label: "bin64", rel: "" }];
    let cur = "";
    for (const part of parts) {
      cur = cur ? `${cur}/${part}` : part;
      out.push({ label: part, rel: cur });
    }
    return out;
  });

  const parentRel = $derived.by(() => {
    if (rel === "@asi") return "";
    const parts = rel ? rel.split("/").filter(Boolean) : [];
    parts.pop();
    return parts.join("/");
  });

  function placeLabel(id: string): string {
    switch (id) {
      case "root": return t("Game (bin64)");
      case "asi-mods": return t("ASI mods");
      case "cdal": return "CDAL";
      case "runs": return t("CDAL runs");
      case "bsx": return "BSX";
      case "scripts": return t("BSX scripts");
      case "bsx-plugins": return t("BSX plugins");
      default: return id;
    }
  }

  function scriptTarget(relPath: string): { scriptId: string; fileRel?: string } | null {
    const parts = relPath.split("/").filter(Boolean);
    if (parts.length >= 3 && parts[0].toLowerCase() === "bsx" && parts[1].toLowerCase() === "scripts") {
      return {
        scriptId: parts[2],
        fileRel: parts.length > 3 ? parts.slice(3).join("/") : undefined,
      };
    }
    return null;
  }

  const currentScriptTarget = $derived(scriptTarget(rel));
  const previewScriptTarget = $derived(preview ? scriptTarget(preview.rel) : null);

  function scriptDisplayName(scriptId: string): string {
    return listing?.scripts.find((s) => s.id.toLowerCase() === scriptId.toLowerCase())?.name ?? scriptId;
  }

  function askRemoveScript(scriptId: string, name?: string) {
    if (removing) return;
    removeTarget = { scriptId, name: name ?? scriptDisplayName(scriptId) };
  }

  async function confirmRemoveScript() {
    if (!game || !removeTarget || removing) return;
    const target = removeTarget;
    removing = true;
    try {
      const res = await api.scripterRemoveScript(game, target.scriptId);
      removeTarget = null;
      if (currentScriptTarget?.scriptId.toLowerCase() === target.scriptId.toLowerCase()) {
        navigate("BSX/scripts");
      }
      store.filesRevision += 1;
      await store.refreshPlayer();
      store.toast(t("Removed {name}.", { name: res.name }));
    } catch (e) {
      store.toast(e instanceof Error ? e.message : String(e), "error");
    } finally {
      removing = false;
    }
  }

  function onKey(e: KeyboardEvent) {
    if (removeTarget && !removing && e.key === "Escape") removeTarget = null;
  }

  async function openInLuaScripter(target: { scriptId: string; fileRel?: string }) {
    if (!game) return;
    try {
      const bsx = await api.join(game, "BSX");
      const scripts = await api.join(bsx, "scripts");
      const scriptDir = await api.join(scripts, target.scriptId);
      await store.openInScripter(scriptDir, target.fileRel);
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  const previewLines = $derived.by(() => {
    if (!preview || preview.binary || !preview.text) return [];
    return highlightCodeLines(preview.text, preview.name);
  });

  function folderBlurb(r: string): string {
    const k = r.toLowerCase();
    if (!k) return t("Your game's bin64 folder holds CrimsonDesert.exe, the ASI loader, cdal.dll, BSX.asi, and .asi mods.");
    if (k === "@asi") return t("All .asi mods found directly in bin64 (plus scripts or plugins subfolders, if used). Click any .asi to inspect it and open its config or log.");
    if (k === "cdal") return t("CDAL stores game address data (.cdal), hooks.log, packs, and helper scripts here.");
    if (k === "cdal/runs") return t("CDAL archives recent sessions and crash or hang notes here.");
    if (k === "bsx") return t("BSX stores BSX.ini, bsx.log, its approval tool, plugins, and Lua scripts here.");
    if (k === "bsx/scripts") return t("Each subfolder here is a BSX Lua mod with script.json and main.lua. Drop a BSX Lua .zip or script folder anywhere in Companion to install it.");
    if (k === "bsx/plugins") return t("BSX C/C++ plugins such as BSX.Lua.dll and BSX.Overlay.dll live here.");
    return t("Select any log, config, JSON, or Lua file to preview it here, or open the folder in Windows Explorer.");
  }

  function entryIcon(e: GameDirEntry): string {
    if (e.is_dir) return "folder";
    if (e.ext === "asi") return "ship";
    if (e.ext === "lua" || e.ext === "cmd" || e.ext === "ps1") return "code";
    if (e.ext === "log") return "log";
    if (e.ext === "ini" || e.ext === "json" || e.ext === "toml" || e.ext === "cfg") return "settings";
    return "file";
  }

  function formatSize(bytes: number): string {
    if (bytes < 1024) return `${bytes} B`;
    if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
    if (bytes < 1024 * 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
    return `${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`;
  }

  function formatDate(ms?: number | null): string {
    if (!ms) return "-";
    const d = new Date(ms);
    return isNaN(d.getTime()) ? "-" : d.toLocaleString();
  }

  const hiddenCount = $derived.by(() => {
    if (rel !== "" || !listing) return 0;
    return listing.entries.filter((e) => !e.relevant).length;
  });

  const visibleEntries = $derived.by(() => {
    const q = filter.trim().toLowerCase();
    const list = (listing?.entries ?? []).filter((e) => {
      if (rel === "" && !showAllRoot && !q && !e.relevant) return false;
      return !q || e.name.toLowerCase().includes(q) || e.role.toLowerCase().includes(q);
    });
    return [...list].sort((a, b) => {
      if (a.is_dir !== b.is_dir) return a.is_dir ? -1 : 1;
      let cmp = 0;
      if (sortBy === "size") cmp = a.size - b.size;
      else if (sortBy === "modified") cmp = (a.modified_ms ?? 0) - (b.modified_ms ?? 0);
      else cmp = a.name.localeCompare(b.name, undefined, { numeric: true, sensitivity: "base" });
      return sortAsc ? cmp : -cmp;
    });
  });

  function toggleSort(key: SortKey) {
    if (sortBy === key) sortAsc = !sortAsc;
    else {
      sortBy = key;
      sortAsc = key === "name";
    }
  }

  let reqId = 0;
  async function loadDir(g: string, r: string) {
    const id = ++reqId;
    loading = true;
    error = "";
    try {
      const res = await api.gameDirList(g, r);
      if (id !== reqId) return;
      listing = res;
      if (pendingAutoPreview) {
        const autoRel = pendingAutoPreview;
        pendingAutoPreview = null;
        if (res.entries.some((e) => !e.is_dir && e.rel === autoRel)) {
          void previewByRel(autoRel);
          return;
        }
      }
      if (selectedRel && !res.entries.some((e) => !e.is_dir && e.rel === selectedRel)) {
        selectedRel = null;
        preview = null;
        previewError = "";
      }
    } catch (e) {
      if (id !== reqId) return;
      error = String(e);
      listing = null;
    } finally {
      if (id === reqId) loading = false;
    }
  }

  let previewReq = 0;
  async function previewByRel(fileRel: string, extHint = "") {
    if (!game) return;
    selectedRel = fileRel;
    previewBusy = true;
    previewError = "";
    const id = ++previewReq;
    try {
      const res = await api.gameFilePreview(game, fileRel);
      if (id !== previewReq) return;
      preview = res;
      const lowerName = res.name.toLowerCase();
      wrapLines = lowerName.endsWith(".log") || lowerName.endsWith(".txt") || lowerName.endsWith(".md");
      const isLog = extHint === "log" || lowerName.endsWith(".log");
      if (!res.binary && (res.tail_read || isLog)) {
        await tick();
        if (previewPre) previewPre.scrollTop = previewPre.scrollHeight;
      }
    } catch (e) {
      if (id !== previewReq) return;
      previewError = String(e);
      preview = null;
    } finally {
      if (id === previewReq) previewBusy = false;
    }
  }

  function selectFile(entry: GameDirEntry) {
    void previewByRel(entry.rel, entry.ext);
  }

  function navigate(targetRel: string, autoPreviewRel: string | null = null) {
    filter = "";
    selectedRel = null;
    preview = null;
    previewError = "";
    pendingAutoPreview = autoPreviewRel;
    store.filesRel = targetRel;
  }

  function openScriptShortcut(sc: GameScriptShortcut) {
    const autoRel = sc.entry_file ? `${sc.rel}/${sc.entry_file}` : null;
    if (rel.toLowerCase() === sc.rel.toLowerCase() && autoRel) {
      void previewByRel(autoRel);
    } else {
      navigate(sc.rel, autoRel);
    }
  }

  function openEntry(e: GameDirEntry) {
    if (e.is_dir) navigate(e.rel);
    else void selectFile(e);
  }

  async function chooseGame() {
    const f = await pickFolder(t("Choose your game's bin64 folder"), store.settings.game ?? undefined);
    if (f) await store.useGame(f);
  }

  async function openCurrentInExplorer() {
    if (!listing) return;
    const target = listing.exists ? listing.abs_path : listing.root;
    try {
      await api.openFolder(target);
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  async function revealSelected() {
    if (!preview) return;
    try {
      await api.revealInExplorer(preview.abs_path);
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  $effect(() => {
    const g = game;
    const r = rel;
    const _rev = store.filesRevision;
    void _rev;
    if (g) void loadDir(g, r);
    else {
      listing = null;
      preview = null;
      selectedRel = null;
    }
  });
</script>

<svelte:window onkeydown={onKey} />

<div class="page files-page">
  <div class="page-head row wrap">
    <div class="grow">
      <h1>{t("Files")}</h1>
      <p class="lead">{t("Browse your game's bin64, CDAL, and BSX folders, and inspect logs, configs, and Lua scripts.")}</p>
    </div>
    {#if listing}
      <div class="row wrap">
        {#if currentScriptTarget}
          <button class="primary small" onclick={() => currentScriptTarget && openInLuaScripter(currentScriptTarget)}>
            <Icon name="code" size={14} />{t("Open in Lua Scripter")}
          </button>
          <button class="small danger-btn" disabled={removing || !!store.playerBusy} onclick={() => currentScriptTarget && askRemoveScript(currentScriptTarget.scriptId)}>
            <Icon name="trash" size={14} />{t("Remove script")}
          </button>
        {/if}
        <button class="small" disabled={!!store.playerBusy} onclick={() => void store.pickScriptZip()}>
          <Icon name="plus" size={14} />{t("Install BSX script…")}
        </button>
        <button class="small" disabled={loading} onclick={() => game && loadDir(game, rel)}>
          {#if loading}<span class="spin"></span>{:else}<Icon name="refresh" size={14} />{/if}{t("Refresh")}
        </button>
        <button class="small" onclick={openCurrentInExplorer}>
          <Icon name="folder" size={14} />{t("Open in Explorer")}
        </button>
      </div>
    {/if}
  </div>

  {#if !game}
    <div class="card empty">
      <p>{t("No game folder set yet. Choose your game's bin64 folder to browse CDAL and BSX files.")}</p>
      <button class="primary" onclick={chooseGame}>
        <Icon name="folder" size={14} />{t("Choose game folder")}
      </button>
    </div>
  {:else}
    <div class="explorer card">
      <aside class="places" aria-label={t("Quick folders")}>
        <div class="places-head">{t("Quick folders")}</div>
        {#each listing?.places ?? [] as p (p.id)}
          <button
            class="place"
            class:active={rel.toLowerCase() === p.rel.toLowerCase()}
            class:missing={!p.exists && p.rel !== "@asi"}
            onclick={() => navigate(p.rel)}
          >
            <Icon name={p.rel === "@asi" ? "ship" : "folder"} size={14} />
            <span class="grow">{placeLabel(p.id)}</span>
            {#if p.count !== undefined && p.count !== null}
              <span class="count-tag">{p.count}</span>
            {:else if !p.exists}
              <span class="dot-miss" title={t("Folder does not exist yet")}></span>
            {/if}
          </button>
          {#if p.id === "scripts" && listing?.scripts?.length}
            <div class="sub-places">
              {#each listing.scripts as sc (sc.id)}
                <button
                  class="place sub-place"
                  class:active={rel.toLowerCase() === sc.rel.toLowerCase() || rel.toLowerCase().startsWith(sc.rel.toLowerCase() + "/")}
                  title={`${sc.name} (${sc.rel})`}
                  onclick={() => openScriptShortcut(sc)}
                >
                  <Icon name="code" size={13} />
                  <span class="grow sub-name">{sc.name}</span>
                </button>
              {/each}
            </div>
          {/if}
        {/each}
      </aside>

      <div class="browser">
        <div class="bar">
          <button class="small" disabled={!rel} onclick={() => navigate(parentRel)} title={t("Up one folder")}>
            <Icon name="up" size={14} />
          </button>
          <div class="crumbs grow">
            {#each crumbs as c, i (c.rel)}
              {#if i > 0}<span class="sep">/</span>{/if}
              <button class="crumb" class:current={i === crumbs.length - 1} onclick={() => navigate(c.rel)}>{c.label}</button>
            {/each}
          </div>
          <div class="filter-box">
            <Icon name="search" size={13} />
            <input type="text" bind:value={filter} placeholder={t("Filter files…")} aria-label={t("Filter files…")} />
          </div>
          {#if hiddenCount > 0}
            <button class="small" class:ghost={!showAllRoot} onclick={() => (showAllRoot = !showAllRoot)}>
              {showAllRoot ? t("Mod files only") : t("Show all ({n} hidden)", { n: hiddenCount })}
            </button>
          {/if}
        </div>

        {#if error}
          <div class="pad"><span class="pill fail">{error}</span></div>
        {:else if listing && !listing.exists}
          <div class="empty">
            <p>{t("This folder does not exist yet.")}</p>
            <p class="muted small mono">{listing.abs_path}</p>
          </div>
        {:else}
          <div class="list-head">
            <button class="col-btn grow" onclick={() => toggleSort("name")}>
              {t("Name")} {sortBy === "name" ? (sortAsc ? "▲" : "▼") : ""}
            </button>
            <button class="col-btn col-size" onclick={() => toggleSort("size")}>
              {t("Size")} {sortBy === "size" ? (sortAsc ? "▲" : "▼") : ""}
            </button>
            <button class="col-btn col-date" onclick={() => toggleSort("modified")}>
              {t("Modified")} {sortBy === "modified" ? (sortAsc ? "▲" : "▼") : ""}
            </button>
          </div>

          <div class="entries">
            {#if !visibleEntries.length && !loading}
              <div class="empty small">
                {filter ? t("No matching files in this folder.") : isAsiView ? t("No .asi mods found in bin64.") : t("This folder is empty.")}
              </div>
            {:else}
              {#each visibleEntries as e (e.rel)}
                <div class="entry-row" class:selected={!e.is_dir && selectedRel === e.rel}>
                  <button
                    class="entry grow"
                    onclick={() => openEntry(e)}
                  >
                    <span class="ico" class:dir={e.is_dir}><Icon name={entryIcon(e)} size={15} /></span>
                    <span class="ename grow">
                      {e.name}
                      {#if isAsiView && e.rel.includes("/")}
                        <span class="muted small mono"> ({e.rel.slice(0, e.rel.lastIndexOf("/"))})</span>
                      {/if}
                    </span>
                    {#if e.role}<span class="kind">{e.role}</span>{/if}
                    <span class="esize muted">{e.is_dir ? "" : formatSize(e.size)}</span>
                    <span class="edate muted">{formatDate(e.modified_ms)}</span>
                  </button>
                  {#if inScriptsRoot && e.is_dir}
                    <button
                      class="ghost small row-trash"
                      title={t("Remove script")}
                      aria-label={t("Remove script")}
                      disabled={removing || !!store.playerBusy}
                      onclick={() => askRemoveScript(e.name)}
                    >
                      <Icon name="trash" size={14} />
                    </button>
                  {/if}
                </div>
              {/each}
            {/if}
          </div>

          <div class="browser-foot muted small">
            <span>{tn("{n} items", visibleEntries.length)}</span>
            <span class="mono path-trim" title={listing?.abs_path}>{listing?.abs_path ?? ""}</span>
          </div>
        {/if}
      </div>

      <section class="preview">
        {#if previewBusy}
          <div class="empty"><span class="spin"></span></div>
        {:else if previewError}
          <div class="pad"><span class="pill fail">{previewError}</span></div>
        {:else if preview}
          <div class="prev-head">
            <div class="grow minw">
              <div class="prev-name">{preview.name}</div>
              <div class="muted small mono path-trim" title={preview.abs_path}>{preview.rel}</div>
            </div>
            <div class="row wrap">
              {#if previewScriptTarget && !preview.binary}
                <button class="primary small" onclick={() => previewScriptTarget && openInLuaScripter(previewScriptTarget)}>
                  <Icon name="code" size={13} />{t("Open in Lua Scripter")}
                </button>
              {/if}
              <CopyButton text={preview.abs_path} label={t("Copy path")} small={true} />
              {#if !preview.binary && preview.text}
                <CopyButton text={preview.text} label={t("Copy contents")} small={true} />
              {/if}
              <button class="small" onclick={revealSelected}>
                <Icon name="folder" size={13} />{t("Reveal in Explorer")}
              </button>
            </div>
          </div>

          <div class="prev-meta muted small">
            <span>{formatSize(preview.size)}</span>
            <span>·</span>
            <span>{formatDate(preview.modified_ms)}</span>
            {#if preview.truncated}
              <span>·</span>
              <span class="pill warn">{preview.tail_read ? t("Showing newest 256 KB") : t("Showing first 256 KB")}</span>
            {/if}
            {#if !preview.binary}
              <span class="grow"></span>
              <button class="small" class:on-toggle={wrapLines} onclick={() => (wrapLines = !wrapLines)} title={t("Wrap long lines")}>
                {t("Wrap")}
              </button>
              <div class="font-step" title={t("Font size")}>
                <button class="small" disabled={store.editorFontSize <= 9} onclick={() => store.setEditorFontSize(store.editorFontSize - 1)} aria-label={t("Smaller font")}>-</button>
                <span class="mono">{store.editorFontSize}px</span>
                <button class="small" disabled={store.editorFontSize >= 22} onclick={() => store.setEditorFontSize(store.editorFontSize + 1)} aria-label={t("Larger font")}>+</button>
              </div>
            {/if}
          </div>

          {#if preview.binary}
            {#if preview.asi_info}
              <div class="asi-panel">
                <div class="row wrap">
                  <span class="pill {preview.asi_info.uses_cdal ? 'ok' : 'plain'}">
                    {preview.asi_info.uses_cdal ? t("Uses CDAL") : t("Standalone ASI")}
                  </span>
                  {#if preview.asi_info.file_version}
                    <span class="pill plain mono">v{preview.asi_info.file_version}</span>
                  {/if}
                </div>
                <p class="muted small">
                  {preview.asi_info.uses_cdal
                    ? t("This .asi imports cdal.dll and loads its game addresses through CDAL.")
                    : t("This .asi does not import cdal.dll.")}
                </p>
                {#if preview.asi_info.companion_files.length}
                  <div class="companions">
                    <div class="comp-head">{t("Config and log files")}</div>
                    <div class="row wrap">
                      {#each preview.asi_info.companion_files as cf (cf)}
                        <button class="small" onclick={() => previewByRel(cf)}>
                          <Icon name={cf.toLowerCase().endsWith(".log") ? "log" : "settings"} size={13} />
                          {cf.split("/").pop()}
                        </button>
                      {/each}
                    </div>
                  </div>
                {/if}
              </div>
            {:else}
              <div class="empty bin-box">
                <Icon name="file" size={24} />
                <p>{t("Binary file. Preview is available for logs, configs, JSON, and Lua scripts.")}</p>
              </div>
            {/if}
          {:else if !previewLines.length}
            <div class="empty small">{t("Empty.")}</div>
          {:else}
            <div bind:this={previewPre} class="code-view" class:wrap={wrapLines} style="font-size:{store.editorFontSize}px">
              {#each previewLines as line, i}
                <div class="code-line">
                  <span class="ln">{i + 1}</span>
                  <span class="lc">{@html line || " "}</span>
                </div>
              {/each}
            </div>
          {/if}
        {:else}
          <div class="empty prev-empty">
            <Icon name="folder" size={24} />
            <strong>{crumbs[crumbs.length - 1]?.label ?? "bin64"}</strong>
            <p>{folderBlurb(rel)}</p>
            {#if currentScriptTarget}
              <div class="row wrap">
                <button class="primary small" onclick={() => currentScriptTarget && openInLuaScripter(currentScriptTarget)}>
                  <Icon name="code" size={14} />{t("Open in Lua Scripter")}
                </button>
                <button class="small danger-btn" disabled={removing || !!store.playerBusy} onclick={() => currentScriptTarget && askRemoveScript(currentScriptTarget.scriptId)}>
                  <Icon name="trash" size={14} />{t("Remove script")}
                </button>
              </div>
            {/if}
          </div>
        {/if}
      </section>
    </div>
  {/if}
</div>

{#if removeTarget}
  <!-- svelte-ignore a11y_click_events_have_key_events -->
  <!-- svelte-ignore a11y_no_static_element_interactions -->
  <div class="modal-backdrop" onclick={(e) => { if (e.target === e.currentTarget && !removing) removeTarget = null; }}>
    <div class="modal card" role="dialog" aria-modal="true" aria-labelledby="remove-script-title">
      <div class="modal-head">
        <div class="grow">
          <h2 id="remove-script-title">{t("Remove BSX Lua script?")}</h2>
          <p class="muted">
            {t("Deletes this script folder and clears its approval in BSX.Lua.dll.ini. This cannot be undone.")}
          </p>
        </div>
        <button class="ghost small" aria-label={t("Close")} onclick={() => (removeTarget = null)} disabled={removing}>
          <Icon name="x" size={16} />
        </button>
      </div>
      <div class="remove-box">
        <strong>{removeTarget.name}</strong>
        <span class="mono muted small">BSX\scripts\{removeTarget.scriptId}</span>
      </div>
      {#if store.player?.local?.game_running}
        <p class="warn-note small">{t("Crimson Desert is running. Close the game first if files in this folder are in use.")}</p>
      {/if}
      <div class="modal-foot">
        <button onclick={() => (removeTarget = null)} disabled={removing}>{t("Cancel")}</button>
        <button class="danger-solid" onclick={confirmRemoveScript} disabled={removing}>
          {#if removing}<span class="spin"></span>{:else}<Icon name="trash" size={14} />{/if}{t("Remove script")}
        </button>
      </div>
    </div>
  </div>
{/if}

<style>
  .files-page { max-width: 1680px; margin: 0 auto; height: 100%; grid-template-rows: auto minmax(440px, 1fr); }
  .explorer {
    display: grid;
    grid-template-columns: 268px minmax(340px, 1fr) minmax(360px, 1.05fr);
    min-height: 0;
    overflow: hidden;
  }
  @media (max-width: 1120px) {
    .explorer { grid-template-columns: 236px minmax(0, 1fr); grid-template-rows: minmax(320px, 1fr) minmax(280px, 1fr); }
    .preview { grid-column: 1 / -1; border-left: none; border-top: 1px solid var(--line); }
  }
  @media (max-width: 720px) {
    .explorer { grid-template-columns: 1fr; grid-template-rows: auto minmax(260px, 1fr) minmax(240px, 1fr); }
    .places { border-right: none; border-bottom: 1px solid var(--line); }
  }

  .places {
    background: var(--side);
    border-right: 1px solid var(--line);
    padding: 10px 8px;
    display: flex;
    flex-direction: column;
    gap: 2px;
    overflow: auto;
  }
  .places-head {
    font-size: 11px;
    text-transform: uppercase;
    letter-spacing: .07em;
    color: var(--muted);
    font-weight: 600;
    padding: 4px 8px 6px;
  }
  .place {
    all: unset;
    position: relative;
    display: flex;
    align-items: center;
    gap: 8px;
    padding: 6px 8px;
    border-radius: var(--radius-sm);
    cursor: pointer;
    font-size: 13px;
    color: var(--text);
  }
  .place:hover { background: var(--surface); }
  .place.active { background: var(--sel); font-weight: 600; }
  .place.active::before { content: ""; position: absolute; left: -8px; top: 4px; bottom: 4px; width: 2px; background: var(--accent); }
  .place.missing { color: var(--muted); opacity: .7; }
  .place :global(svg) { color: var(--muted); flex: none; }
  .place.active :global(svg) { color: var(--accent); }
  .dot-miss { width: 6px; height: 6px; border-radius: 50%; border: 1px solid var(--faint); flex: none; }
  .count-tag { font-size: 11px; color: var(--muted); font-variant-numeric: tabular-nums; padding: 0 5px; border-radius: 999px; background: var(--surface); border: 1px solid var(--line); }
  .sub-places { display: flex; flex-direction: column; gap: 1px; margin: 1px 0 4px 10px; padding-left: 6px; border-left: 1px solid var(--line); }
  .sub-place { padding: 4px 6px; font-size: 12px; color: var(--muted); align-items: flex-start; line-height: 1.3; }
  .sub-place :global(svg) { margin-top: 2px; }
  .sub-place:hover, .sub-place.active { color: var(--text); }
  .sub-name { min-width: 0; white-space: normal; overflow-wrap: anywhere; }

  .browser {
    display: flex;
    flex-direction: column;
    min-width: 0;
    min-height: 0;
    background: var(--bg);
  }
  .bar {
    display: flex;
    align-items: center;
    gap: 8px;
    padding: 8px 10px;
    border-bottom: 1px solid var(--line);
    background: var(--side);
    flex-wrap: wrap;
  }
  .crumbs { display: flex; align-items: center; gap: 3px; flex-wrap: wrap; min-width: 0; }
  .sep { color: var(--faint); font-size: 12px; }
  .crumb {
    all: unset;
    cursor: pointer;
    padding: 2px 5px;
    border-radius: var(--radius-sm);
    font-size: 12.5px;
    color: var(--muted);
  }
  .crumb:hover { background: var(--surface); color: var(--text); }
  .crumb.current { color: var(--text); font-weight: 600; }
  .filter-box {
    display: flex;
    align-items: center;
    gap: 6px;
    padding: 0 8px;
    border: 1px solid var(--line2);
    border-radius: var(--radius-sm);
    background: var(--bg);
    width: 170px;
  }
  .filter-box :global(svg) { color: var(--muted); flex: none; }
  .filter-box input { border: none; padding: 2px 0; min-height: 24px; font-size: 12px; background: transparent; }

  .list-head {
    display: flex;
    align-items: center;
    gap: 8px;
    padding: 5px 12px;
    border-bottom: 1px solid var(--line);
    background: var(--surface);
  }
  .col-btn {
    all: unset;
    cursor: pointer;
    font-size: 11px;
    font-weight: 600;
    text-transform: uppercase;
    letter-spacing: .06em;
    color: var(--muted);
  }
  .col-btn:hover { color: var(--text); }
  .col-size { width: 72px; text-align: right; flex: none; }
  .col-date { width: 140px; text-align: right; flex: none; }
  @media (max-width: 1380px) { .col-date, .edate { display: none; } }

  .entries { flex: 1; overflow: auto; display: flex; flex-direction: column; }
  .entry {
    all: unset;
    position: relative;
    display: flex;
    align-items: center;
    gap: 8px;
    padding: 7px 12px;
    border-bottom: 1px solid var(--line);
    cursor: pointer;
    font-size: 13px;
    min-width: 0;
  }
  .entry:hover { background: var(--surface); }
  .ico { display: inline-flex; color: var(--muted); flex: none; }
  .ico.dir { color: var(--warn); }
  .ename { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .esize { width: 72px; text-align: right; font-size: 12px; font-variant-numeric: tabular-nums; flex: none; }
  .edate { width: 140px; text-align: right; font-size: 11.5px; font-variant-numeric: tabular-nums; flex: none; white-space: nowrap; }

  .browser-foot {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    padding: 6px 12px;
    border-top: 1px solid var(--line);
    background: var(--side);
  }
  .path-trim { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; min-width: 0; }

  .preview {
    display: flex;
    flex-direction: column;
    min-width: 0;
    min-height: 0;
    border-left: 1px solid var(--line);
    background: var(--side);
  }
  .prev-head {
    display: flex;
    align-items: flex-start;
    gap: 10px;
    padding: 10px 14px;
    border-bottom: 1px solid var(--line);
    flex-wrap: wrap;
  }
  .minw { min-width: 0; }
  .prev-name { font-weight: 600; font-size: 14px; overflow-wrap: anywhere; }
  .prev-meta {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
    padding: 6px 14px;
    border-bottom: 1px solid var(--line);
    background: var(--bg);
  }
  .on-toggle { background: var(--sel); color: var(--text); border-color: var(--muted); }
  .font-step { display: inline-flex; align-items: center; gap: 4px; }
  .font-step span { min-width: 34px; text-align: center; font-size: 11px; color: var(--text); }
  .code-view {
    flex: 1;
    overflow: auto;
    background: var(--bg);
    font-family: var(--mono);
    line-height: 1.55;
    padding: 8px 0;
    tab-size: 2;
  }
  .code-line {
    display: flex;
    align-items: flex-start;
    padding: 0 14px 0 0;
    min-width: max-content;
  }
  .code-view.wrap .code-line { min-width: 0; }
  .code-line:hover { background: var(--syn-active); }
  .ln {
    width: 44px;
    padding: 0 10px 0 8px;
    text-align: right;
    color: var(--faint);
    user-select: none;
    flex: none;
    font-variant-numeric: tabular-nums;
  }
  .lc {
    flex: 1;
    white-space: pre;
    min-width: 0;
  }
  .code-view.wrap .lc {
    white-space: pre-wrap;
    overflow-wrap: anywhere;
  }
  .prev-empty, .bin-box {
    flex: 1;
    display: grid;
    align-content: center;
    justify-items: center;
    gap: 8px;
    max-width: 380px;
    margin: 0 auto;
  }
  .asi-panel {
    padding: 18px 16px;
    display: grid;
    gap: 14px;
    align-content: start;
  }
  .companions { display: grid; gap: 6px; }
  .comp-head { font-size: 11.5px; font-weight: 600; text-transform: uppercase; letter-spacing: .05em; color: var(--muted); }
  .pad { padding: 14px; }
  .small { font-size: 12px; }
  .entry-row { position: relative; display: flex; align-items: center; border-bottom: 1px solid color-mix(in srgb, var(--line) 55%, transparent); }
  .entry-row:hover { background: var(--surface); }
  .entry-row.selected { background: var(--sel); }
  .entry-row.selected::before { content: ""; position: absolute; left: 0; top: 0; bottom: 0; width: 2px; background: var(--accent); }
  .entry-row .entry { border-bottom: none; background: transparent; }
  .entry-row .entry:hover { background: transparent; }
  .row-trash { flex: none; margin-right: 6px; padding: 4px 6px; color: var(--muted); opacity: .7; }
  .row-trash:hover { color: var(--fail); opacity: 1; }
  .danger-btn:hover { border-color: var(--fail); color: var(--fail); }
  .danger-solid { background: var(--fail); border-color: var(--fail); color: #fff; }
  .danger-solid:hover { filter: brightness(1.08); }
  .modal-backdrop {
    position: fixed;
    inset: 0;
    z-index: 60;
    background: rgba(0, 0, 0, .62);
    display: grid;
    place-items: center;
    padding: 20px;
  }
  .modal {
    width: 100%;
    max-width: 480px;
    padding: 20px 22px;
    display: grid;
    gap: 14px;
    background: var(--side);
    border-color: var(--line2);
  }
  .modal-head { display: flex; align-items: flex-start; gap: 12px; }
  .modal-head h2 { font-size: 17px; margin-bottom: 4px; }
  .remove-box {
    display: grid;
    gap: 2px;
    padding: 10px 12px;
    border: 1px solid var(--line);
    border-radius: var(--radius);
    background: var(--bg);
  }
  .warn-note { color: var(--warn); }
  .modal-foot { display: flex; justify-content: flex-end; gap: 8px; padding-top: 2px; }
</style>
