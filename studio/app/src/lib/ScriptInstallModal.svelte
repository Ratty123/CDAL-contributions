<script lang="ts">
  // Player-facing BSX Lua script drop/picker confirmation modal.
  // Previews script.json metadata, permissions, and overwrite warnings before writing to bin64\BSX\scripts.
  // For Changes-tier scripts (when BSX + Lua are installed), offers one-click "Install and allow"
  // alongside "Install without allowing"; Native-tier scripts remain strictly separate via Approve BSX scripts.cmd.
  import Icon from "./Icon.svelte";
  import StateIcon from "./StateIcon.svelte";
  import { api, type ScriptDropCandidate, type ScriptInstallItem } from "./api";
  import { store } from "./store.svelte";
  import { t, tn } from "./i18n.svelte";

  let installing = $state(false);

  const previews = $derived(store.scriptDrop ?? []);
  const local = $derived(store.player?.local ?? null);
  const bin64 = $derived(local?.bin64 ?? store.game ?? null);
  const candidates = $derived<ScriptDropCandidate[]>(previews.flatMap((p) => p.scripts));
  const installable = $derived(candidates.filter((c) => !c.existing_linked && !c.same_location));
  const hasUpdates = $derived(installable.some((c) => c.already_installed));
  const canApproveNow = $derived(!!local?.bsx && !!local?.bsx_lua);
  const changesCount = $derived(installable.filter((c) => c.changes && !c.native).length);
  const offerApprove = $derived(canApproveNow && changesCount > 0);
  const needsBsx = $derived(!!local && local.cdal_installed && (!local.bsx || !local.bsx_lua));
  const needsCdal = $derived(!!local && !local.cdal_installed);

  function close() {
    if (!installing) store.scriptDrop = null;
  }

  function onKey(e: KeyboardEvent) {
    if (store.scriptDrop && e.key === "Escape") close();
  }

  async function installBsxFirst() {
    if (installing || store.playerBusy || local?.game_running) return;
    await store.runPlayerAction({ kind: "install", bsx: true }, t("BSX and Lua are installed."));
  }

  async function confirmInstall(allowChanges: boolean) {
    if (!bin64 || installing || !installable.length || store.playerBusy) return;
    installing = true;
    const done: ScriptInstallItem[] = [];
    const errors: string[] = [];
    let approvedCount = 0;
    let restartRequired = false;
    try {
      for (const p of previews) {
        if (!p.scripts.some((c) => !c.existing_linked && !c.same_location)) continue;
        try {
          const out = await api.scripterInstallDrop(p.source_path, bin64);
          done.push(...out.installed);
        } catch (e) {
          errors.push(e instanceof Error ? e.message : String(e));
        }
      }
      if (allowChanges && canApproveNow && done.length) {
        for (const item of done) {
          if (item.changes && !item.native && item.needs_approval) {
            try {
              const res = await api.scripterApproveWithCaps(bin64, item.script_id);
              approvedCount += 1;
              if (res.restart_required) restartRequired = true;
            } catch (e) {
              errors.push(e instanceof Error ? e.message : String(e));
            }
          }
        }
      }
      store.scriptDrop = null;
      if (done.length) {
        store.filesRevision += 1;
        await store.refreshPlayer();
        const keptAny = done.some((d) => d.preserved_user_data);
        if (done.length === 1) {
          const one = done[0];
          if (approvedCount > 0) {
            if (restartRequired) {
              store.toast(t("Installed and allowed {name}. Restart the game if it is running so the new settings apply.", { name: one.name }));
            } else if (one.updated && keptAny) {
              store.toast(t("Updated and allowed {name} (kept your saved settings and data).", { name: one.name }));
            } else if (one.updated) {
              store.toast(t("Updated and allowed {name}.", { name: one.name }));
            } else {
              store.toast(t("Installed and allowed {name}.", { name: one.name }));
            }
          } else if (one.updated && keptAny) {
            store.toast(t("Updated {name} (kept your saved settings and data).", { name: one.name }));
          } else if (one.updated) {
            store.toast(t("Updated {name} in BSX\\scripts\\{id}.", { name: one.name, id: one.script_id }));
          } else {
            store.toast(t("Installed {name} into BSX\\scripts\\{id}.", { name: one.name, id: one.script_id }));
          }
        } else if (approvedCount > 0) {
          store.toast(
            restartRequired
              ? tn("Installed and allowed {n} BSX Lua scripts. Restart the game if it is running so the new settings apply.", done.length)
              : tn("Installed and allowed {n} BSX Lua scripts.", done.length),
          );
        } else {
          store.toast(
            keptAny
              ? tn("Installed {n} BSX Lua scripts (kept your saved settings and data).", done.length)
              : tn("Installed {n} BSX Lua scripts.", done.length),
          );
        }
        const canApproveLater = !!store.player?.local?.bsx && !!store.player?.local?.bsx_lua;
        if (canApproveLater && done.some((d) => d.native && d.needs_approval)) {
          store.reviewModal = true;
        }
      }
      if (errors.length) {
        store.toast(errors[0], "error");
      }
    } finally {
      installing = false;
    }
  }
</script>

<svelte:window onkeydown={onKey} />

{#if store.scriptDrop}
  <!-- svelte-ignore a11y_click_events_have_key_events -->
  <!-- svelte-ignore a11y_no_static_element_interactions -->
  <div class="backdrop" onclick={(e) => { if (e.target === e.currentTarget) close(); }}>
    <div class="modal card" role="dialog" aria-modal="true" aria-labelledby="install-script-title">
      <div class="head">
        <div class="grow">
          <h2 id="install-script-title">
            {candidates.length === 1 ? t("Install BSX Lua script") : tn("Install {n} BSX Lua scripts", candidates.length)}
          </h2>
          <p class="muted">
            {offerApprove
              ? t("Copies into bin64\\BSX\\scripts. Allow only scripts from authors you trust; BSX asks again if their files change.")
              : t("Copies into bin64\\BSX\\scripts. Scripts that change the game stay off until you approve them.")}
          </p>
        </div>
        <button class="ghost small" aria-label={t("Close")} onclick={close} disabled={installing}>
          <Icon name="x" size={16} />
        </button>
      </div>

      {#if needsCdal}
        <div class="banner warn">
          <StateIcon state="warn" />
          <div class="grow small">
            {t("CDAL and BSX are not installed yet. You can copy the script files now, then install CDAL and BSX on Home.")}
          </div>
        </div>
      {:else if needsBsx}
        <div class="banner warn">
          <StateIcon state="warn" />
          <div class="grow small">
            {t("BSX and Lua are not installed yet. Scripts won't run until BSX and Lua are installed.")}
          </div>
          <button class="small" disabled={installing || !!store.playerBusy || !!local?.game_running} onclick={installBsxFirst}>
            {#if store.playerBusy}<span class="spin"></span>{/if}{t("Install BSX and Lua")}
          </button>
        </div>
      {/if}

      {#if local?.game_running}
        <div class="banner info">
          <StateIcon state="info" />
          <div class="grow small">
            {t("Crimson Desert is running. After installing, reload scripts or restart the game for changes to apply.")}
          </div>
        </div>
      {/if}

      <div class="list">
        {#each candidates as c (c.script_id)}
          <div class="item" class:blocked={c.existing_linked || c.same_location}>
            <div class="item-top">
              <div class="grow">
                <div class="name">
                  <strong>{c.name}</strong>
                  <span class="muted mono">v{c.version}</span>
                  {#if c.author}<span class="muted small">{t("By {author}", { author: c.author })}</span>{/if}
                </div>
                <div class="meta mono muted">
                  BSX\scripts\{c.script_id} · {tn("{n} files", c.file_count)}
                </div>
              </div>
              <div class="badges">
                {#if c.native}
                  <span class="pill warn">{t("Native")}</span>
                {:else if c.changes}
                  <span class="pill warn">{t("Changes")}</span>
                {:else}
                  <span class="pill ok">{t("Read-only")}</span>
                {/if}
                {#if c.existing_linked}
                  <span class="pill fail">{t("Blocked")}</span>
                {:else if c.same_location}
                  <span class="pill info">{t("Already here")}</span>
                {:else if c.already_installed}
                  <span class="pill warn">
                    {c.existing_version && c.existing_version !== c.version
                      ? t("Update {old} -> {new}", { old: c.existing_version, new: c.version })
                      : t("Reinstall")}
                  </span>
                {:else}
                  <span class="pill info">{t("New")}</span>
                {/if}
              </div>
            </div>

            <div class="notes">
              {#if c.existing_linked}
                <div class="note fail">{t("This folder is a symlink or junction (often managed by a mod manager). Update or remove it there instead.")}</div>
              {:else if c.same_location}
                <div class="note muted">{t("This folder is already installed in BSX\\scripts.")}</div>
              {:else}
                {#if c.native}
                  <div class="note warn">{t("Asks for full native access. Approve it using Approve BSX scripts.cmd in bin64\\BSX after installing.")}</div>
                {:else if c.changes}
                  <div class="note muted">{t("Can change game values inside the Lua sandbox.")}</div>
                {:else}
                  <div class="note muted">{t("Read-only script. Runs without extra approval.")}</div>
                {/if}
                {#if c.already_installed && c.has_user_data}
                  <div class="note ok">{t("Your existing settings.ini and saved data will be kept.")}</div>
                {/if}
                {#if c.existing_disabled}
                  <div class="note warn">{t("A disabled copy also exists in BSX\\scripts_disabled.")}</div>
                {/if}
              {/if}
            </div>
          </div>
        {/each}
      </div>

      <div class="foot">
        <button onclick={close} disabled={installing}>{t("Cancel")}</button>
        {#if offerApprove}
          <button onclick={() => confirmInstall(false)} disabled={installing || !installable.length || !!store.playerBusy}>
            {t("Install without allowing")}
          </button>
          <button class="primary" onclick={() => confirmInstall(true)} disabled={installing || !installable.length || !!store.playerBusy}>
            {#if installing}<span class="spin"></span>{/if}
            {#if hasUpdates}
              {installable.length === 1 ? t("Replace and allow") : t("Replace and allow all")}
            {:else}
              {installable.length === 1 ? t("Install and allow") : t("Install and allow all")}
            {/if}
          </button>
        {:else}
          <button class="primary" onclick={() => confirmInstall(false)} disabled={installing || !installable.length || !!store.playerBusy}>
            {#if installing}<span class="spin"></span>{/if}
            {#if hasUpdates}
              {installable.length === 1 ? t("Replace and install") : tn("Replace and install {n} scripts", installable.length)}
            {:else}
              {installable.length === 1 ? t("Install") : tn("Install {n} scripts", installable.length)}
            {/if}
          </button>
        {/if}
      </div>
    </div>
  </div>
{/if}

<style>
  .backdrop {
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
    max-width: 620px;
    max-height: calc(100vh - 40px);
    overflow: auto;
    padding: 20px 22px;
    display: grid;
    gap: 14px;
    background: var(--side);
    border-color: var(--line2);
  }
  .head { display: flex; align-items: flex-start; gap: 12px; }
  .head h2 { font-size: 17px; margin-bottom: 4px; }
  .banner {
    display: flex;
    align-items: center;
    gap: 10px;
    padding: 10px 12px;
    border-radius: var(--radius);
    border: 1px solid var(--line2);
    background: var(--surface);
  }
  .banner.warn { border-color: color-mix(in srgb, var(--warn) 45%, var(--line2)); }
  .list { display: grid; }
  .item { display: grid; gap: 6px; padding: 12px 0; border-top: 1px solid var(--line); }
  .item:first-child { border-top: none; }
  .item.blocked { opacity: .82; }
  .item-top { display: flex; align-items: flex-start; gap: 12px; flex-wrap: wrap; }
  .name { display: flex; align-items: baseline; gap: 8px; flex-wrap: wrap; }
  .meta { font-size: 11.5px; margin-top: 2px; }
  .badges { display: flex; align-items: center; gap: 6px; flex-wrap: wrap; }
  .notes { display: grid; gap: 3px; }
  .note { font-size: 12px; }
  .note.ok { color: var(--ok); }
  .note.warn { color: var(--warn); }
  .note.fail { color: var(--fail); }
  .small { font-size: 12px; }
  .foot { display: flex; justify-content: flex-end; flex-wrap: wrap; gap: 8px; padding-top: 4px; }
</style>
