<script lang="ts">
  // Player-facing Lua script approval dialog: Changes-tier scripts can be reviewed and allowed here;
  // Native-tier scripts stay strictly separate and direct the player to Approve BSX scripts.cmd.
  import Icon from "./Icon.svelte";
  import StateIcon from "./StateIcon.svelte";
  import { api, type PlayerMod } from "./api";
  import { store } from "./store.svelte";
  import { t } from "./i18n.svelte";

  let approving = $state<string | null>(null);
  const busy = $derived(!!approving || store.approvingScripts);

  const bin64 = $derived(store.player?.local?.bin64 ?? null);
  const pending = $derived((store.player?.local?.mods ?? []).filter((m) => m.needs_approval && !m.needs_bsx));
  const changesMods = $derived(pending.filter((m) => !m.needs_native_approval && !!m.script_id));
  const nativeMods = $derived(pending.filter((m) => m.needs_native_approval));

  function capLabel(cap: string): string {
    if (cap === "Lua.ServerCommands") return t("Server commands");
    if (cap === "Lua.SnapshotProvider") return t("Live world snapshot");
    return cap;
  }

  async function allowChanges(m: PlayerMod) {
    if (!bin64 || !m.script_id || busy) return;
    approving = m.script_id;
    try {
      const res = await api.scripterApproveWithCaps(bin64, m.script_id);
      if (res.restart_required) {
        store.toast(t("{name} is allowed. Restart the game if it is running so the new settings apply.", { name: m.name }));
      } else {
        store.toast(t("{name} is allowed.", { name: m.name }));
      }
      store.filesRevision += 1;
      await store.refreshPlayer();
    } catch (e) {
      store.toast(e instanceof Error ? e.message : String(e), "error");
    } finally {
      approving = null;
    }
  }

  async function allowAllChanges() {
    if (busy) return;
    await store.approveAllChangesScripts();
  }

  async function openBsxFolder() {
    if (!bin64) return;
    try {
      const folder = await api.join(bin64, "BSX");
      await api.openFolder(folder);
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  function close() {
    if (!busy) store.reviewModal = false;
  }

  function onKey(e: KeyboardEvent) {
    if (store.reviewModal && e.key === "Escape") close();
  }
</script>

<svelte:window onkeydown={onKey} />

{#if store.reviewModal}
  <!-- svelte-ignore a11y_click_events_have_key_events -->
  <!-- svelte-ignore a11y_no_static_element_interactions -->
  <div class="backdrop" onclick={(e) => { if (e.target === e.currentTarget) close(); }}>
    <div class="modal card" role="dialog" aria-modal="true" aria-labelledby="review-title">
      <div class="head">
        <div class="grow">
          <h2 id="review-title">{t("Let these Lua mods change your game?")}</h2>
          <p class="muted">{t("They stay off until you allow them. Allow only scripts from authors you trust; BSX asks again if their files change.")}</p>
        </div>
        <button class="ghost small" aria-label={t("Close")} onclick={close} disabled={busy}><Icon name="x" size={16} /></button>
      </div>

      {#if !pending.length}
        <div class="empty-ok">
          <StateIcon state="ok" />
          <span>{t("All installed Lua mods are already approved.")}</span>
        </div>
      {:else}
        {#if changesMods.length}
          <div class="group">
            <div class="group-bar">
              <div class="group-head grow">{t("Changes tier (can modify game values or commands)")}</div>
              {#if changesMods.length > 1}
                <button class="primary small" disabled={busy} onclick={allowAllChanges}>
                  {#if store.approvingScripts}<span class="spin"></span>{/if}{t("Allow all ({n})", { n: changesMods.length })}
                </button>
              {/if}
            </div>
            <div class="list">
              {#each changesMods as m (m.script_id ?? m.name)}
                <div class="item">
                  <div class="grow">
                    <div class="name">
                      <strong>{m.name}</strong>
                      {#if m.version}<span class="muted mono">v{m.version}</span>{/if}
                    </div>
                    <div class="muted small">
                      {t("Can change game values or run commands inside the Lua sandbox.")}
                      {#if m.missing_caps?.length}
                        {t("Also enables: {caps}.", { caps: m.missing_caps.map(capLabel).join(", ") })}
                      {/if}
                    </div>
                  </div>
                  <button class="primary" disabled={busy} onclick={() => allowChanges(m)}>
                    {#if approving === m.script_id}<span class="spin"></span>{/if}{t("Allow")}
                  </button>
                </div>
              {/each}
            </div>
          </div>
        {/if}

        {#if nativeMods.length}
          <div class="group native">
            <div class="group-head warn">
              <StateIcon state="warn" />
              <span>{t("Full native access (separate step)")}</span>
            </div>
            <p class="muted small">{t("Native scripts bypass the Lua sandbox and can run unrestricted code. They cannot be unlocked here: approve them manually using Approve BSX scripts.cmd in bin64\\BSX.")}</p>
            <div class="list">
              {#each nativeMods as m (m.script_id ?? m.name)}
                <div class="item">
                  <div class="grow">
                    <div class="name">
                      <strong>{m.name}</strong>
                      {#if m.version}<span class="muted mono">v{m.version}</span>{/if}
                    </div>
                  </div>
                  <span class="pill warn">{t("Native")}</span>
                </div>
              {/each}
            </div>
            <div>
              <button class="small" onclick={openBsxFolder}><Icon name="folder" size={14} />{t("Open BSX folder")}</button>
            </div>
          </div>
        {/if}
      {/if}

      <div class="foot">
        <button class="primary" onclick={close} disabled={busy}>{t("Done")}</button>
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
    max-width: 540px;
    max-height: calc(100vh - 40px);
    overflow: auto;
    padding: 20px 22px;
    display: grid;
    gap: 16px;
    background: var(--side);
    border-color: var(--line2);
  }
  .head { display: flex; align-items: flex-start; gap: 12px; }
  .head h2 { font-size: 17px; margin-bottom: 4px; }
  .group { display: grid; gap: 8px; }
  .group.native { border-left: 2px solid var(--warn); padding-left: 12px; }
  .group-bar { display: flex; align-items: center; gap: 10px; flex-wrap: wrap; }
  .group-head { display: flex; align-items: center; gap: 6px; font-size: 12px; font-weight: 600; text-transform: uppercase; letter-spacing: .04em; color: var(--muted); }
  .group-head.warn { color: var(--warn); }
  .list { display: grid; }
  .item { display: flex; align-items: center; gap: 12px; padding: 10px 0; border-top: 1px solid var(--line); }
  .item:first-child { border-top: none; }
  .name { display: flex; align-items: baseline; gap: 8px; flex-wrap: wrap; }
  .small { font-size: 12px; margin-top: 2px; }
  .empty-ok { display: flex; align-items: center; gap: 10px; padding: 12px 0; }
  .foot { display: flex; justify-content: flex-end; gap: 8px; padding-top: 4px; }
</style>
