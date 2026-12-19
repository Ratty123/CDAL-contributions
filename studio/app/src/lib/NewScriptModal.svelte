<script lang="ts">
  import Icon from "./Icon.svelte";
  import { type GalleryExample } from "./api";
  import { t } from "./i18n.svelte";

  export type LuaTemplateId = "tweak_pack" | "visual_flow" | "custom_ui" | "gameplay" | "panel" | "basic";

  export interface NewScriptRequest {
    name: string;
    mode: "template" | "gallery" | "features";
    template: LuaTemplateId;
    galleryId: string;
    features: string[];
  }

  let {
    open,
    initialTemplate = "tweak_pack",
    galleryExamples,
    gameDir,
    busy = false,
    onClose,
    onCreate,
  }: {
    open: boolean;
    initialTemplate?: LuaTemplateId;
    galleryExamples: GalleryExample[];
    gameDir: string | null;
    busy?: boolean;
    onClose: () => void;
    onCreate: (req: NewScriptRequest) => Promise<void> | void;
  } = $props();

  const PACK_OPTIONS = [
    { id: "pack_weather", label: () => t("Weather & Time Tab") },
    { id: "pack_sandbox", label: () => t("God Mode & Free Fly Tab") },
    { id: "pack_waypoints", label: () => t("Waypoints & Crosshair TP Tab") },
    { id: "pack_hud", label: () => t("2D Status HUD Tab") },
    { id: "pack_autoeat", label: () => t("Auto-Eat Tab") },
    { id: "pack_combat", label: () => t("Combat Tempo Tab") },
  ];

  const FEATURE_OPTIONS = [
    { id: "panel", label: () => t("Panel") },
    { id: "hud", label: () => t("HUD") },
    { id: "hotkey", label: () => t("Hotkey") },
    { id: "cosave", label: () => t("CoSave") },
    { id: "gameplay", label: () => t("Gameplay") },
    { id: "world_target", label: () => t("Target") },
    { id: "camera_fov", label: () => t("Camera FOV") },
    { id: "photo_camera", label: () => t("Photo Cam") },
    { id: "appearance", label: () => t("Appearance") },
    { id: "quick_ui", label: () => t("Quick UI") },
    { id: "free_craft", label: () => t("Free Craft") },
    { id: "flight", label: () => t("Flight") },
    { id: "free_fly", label: () => t("Free Fly") },
    { id: "game_speed", label: () => t("Game Speed") },
    { id: "stealth_crime", label: () => t("Stealth & Bounty") },
    { id: "combat_assist", label: () => t("Combat") },
    { id: "infinite_resources", label: () => t("Resources") },
  ];

  const TEMPLATE_CARDS: {
    id: LuaTemplateId;
    icon: string;
    title: () => string;
    badge: () => string;
    desc: () => string;
    files: string;
  }[] = [
    {
      id: "tweak_pack",
      icon: "settings",
      title: () => t("Tweak pack (no code)"),
      badge: () => t("No code"),
      desc: () => t("Data-only tweaks.json (no main.lua) for combat, stamina, XP, items, stores, buffs, and recipes."),
      files: "tweaks.json · script.json",
    },
    {
      id: "visual_flow",
      icon: "wand",
      title: () => t("Visual Flow"),
      badge: () => t("Visual"),
      desc: () => t("Build Trigger -> Condition -> Action rules with a settings menu; generates main.lua automatically."),
      files: "flow.json · main.lua · script.json",
    },
    {
      id: "custom_ui",
      icon: "star",
      title: () => "Custom UI Mod (Visual Builder)",
      badge: () => t("Visual"),
      desc: () => "Design themed drawers, circular ring HUDs, and radial wheels visually in ui.json with live game preview.",
      files: "ui.json · main.lua · script.json",
    },
    {
      id: "gameplay",
      icon: "activity",
      title: () => t("Gameplay tweaks"),
      badge: () => "Lua",
      desc: () => t("Lua script with F10 overlay controls and live gameplay and world helpers."),
      files: "main.lua · settings.ini · script.json",
    },
    {
      id: "panel",
      icon: "code",
      title: () => t("Overlay panel"),
      badge: () => "Lua",
      desc: () => t("Safe-tier HUD or F10 overlay panel with saved settings. Runs without player approval."),
      files: "main.lua · settings.ini · script.json",
    },
    {
      id: "basic",
      icon: "file",
      title: () => t("Basic"),
      badge: () => "Lua",
      desc: () => t("Minimal Lua starter to write a script from scratch."),
      files: "main.lua · script.json",
    },
  ];

  let mode = $state<"template" | "gallery" | "features">("template");
  let name = $state("");
  let template = $state<LuaTemplateId>("tweak_pack");
  let galleryId = $state("");
  let galleryFilter = $state("");
  let features = $state<string[]>([]);
  let wasOpen = false;
  let nameInput = $state<HTMLInputElement | null>(null);

  $effect(() => {
    if (open && !wasOpen) {
      wasOpen = true;
      mode = "template";
      template = initialTemplate;
      name = "";
      features = [];
      galleryFilter = "";
      galleryId = galleryExamples[0]?.id ?? "";
      queueMicrotask(() => nameInput?.focus());
    } else if (!open && wasOpen) {
      wasOpen = false;
    }
  });

  const slug = $derived.by(() => {
    const clean = name.trim().toLowerCase().replace(/[^a-z0-9]+/g, "_").replace(/^_+|_+$/g, "");
    return clean || "my_script";
  });

  const filteredGallery = $derived.by(() => {
    const q = galleryFilter.trim().toLowerCase();
    if (!q) return galleryExamples;
    return galleryExamples.filter(
      (ex) =>
        ex.name.toLowerCase().includes(q) ||
        ex.id.toLowerCase().includes(q) ||
        ex.summary.toLowerCase().includes(q),
    );
  });

  const canSubmit = $derived.by(() => {
    if (busy || !name.trim()) return false;
    if (mode === "gallery" && !galleryId) return false;
    if (mode === "features" && !features.length) return false;
    return true;
  });

  function toggleFeature(id: string) {
    features = features.includes(id) ? features.filter((x) => x !== id) : [...features, id];
  }

  function submit() {
    if (!canSubmit) return;
    void onCreate({
      name: name.trim(),
      mode,
      template,
      galleryId,
      features: [...features],
    });
  }
</script>

{#if open}
  <div class="modal-backdrop" role="presentation" onclick={onClose}>
    <div
      class="modal card"
      role="dialog"
      aria-modal="true"
      tabindex="-1"
      onclick={(e) => e.stopPropagation()}
      onkeydown={(e) => e.key === "Escape" && onClose()}
    >
      <div class="row between">
        <h3>{t("Create new script")}</h3>
        <button class="ghost" aria-label={t("Close")} onclick={onClose}><Icon name="x" size={14} /></button>
      </div>

      <label class="ns-field">
        <span>{t("Script name")}</span>
        <input
          bind:this={nameInput}
          bind:value={name}
          placeholder={t("e.g. Fast Stamina or Town Sprint")}
          onkeydown={(e) => e.key === "Enter" && submit()}
        />
        <span class="mono tiny muted">
          {#if gameDir}
            BSX/scripts/{slug}
          {:else}
            {t("You will choose a folder when you click Create.")}
          {/if}
        </span>
      </label>

      <div class="seg" role="tablist">
        <button class:on={mode === "template"} onclick={() => (mode = "template")}>
          {t("Starter templates")}
        </button>
        <button class:on={mode === "gallery"} onclick={() => (mode = "gallery")}>
          {t("Working examples")} ({galleryExamples.length})
        </button>
        <button class:on={mode === "features"} onclick={() => (mode = "features")}>
          {t("Custom features")}
        </button>
      </div>

      <div class="ns-body">
        {#if mode === "template"}
          <div class="tpl-grid">
            {#each TEMPLATE_CARDS as card (card.id)}
              <button
                class="tpl-card"
                class:selected={template === card.id}
                onclick={() => (template = card.id)}
              >
                <div class="row between">
                  <span class="row tpl-head">
                    <Icon name={card.icon} size={15} />
                    <strong>{card.title()}</strong>
                  </span>
                  <span class="pill small" class:ok={card.id === "tweak_pack" || card.id === "visual_flow" || card.id === "custom_ui"} class:plain={card.id !== "tweak_pack" && card.id !== "visual_flow" && card.id !== "custom_ui"}>
                    {card.badge()}
                  </span>
                </div>
                <span class="small muted tpl-desc">{card.desc()}</span>
                <span class="mono tiny faint">{card.files}</span>
              </button>
            {/each}
          </div>
        {:else if mode === "gallery"}
          <div class="col gap8">
            <input bind:value={galleryFilter} placeholder={t("Filter examples…")} />
            <div class="gal-list">
              {#if !filteredGallery.length}
                <div class="muted small">{t("No matching examples.")}</div>
              {:else}
                {#each filteredGallery as ex (ex.id)}
                  <button
                    class="gal-item"
                    class:selected={galleryId === ex.id}
                    onclick={() => (galleryId = ex.id)}
                  >
                    <div class="row between">
                      <strong>{ex.name}</strong>
                      <span class="row">
                        <span class="mono tiny muted">{ex.id}</span>
                        <span class="pill small {ex.native ? 'fail' : ex.changes ? 'warn' : 'ok'}">API {ex.lua_api}</span>
                      </span>
                    </div>
                    <span class="small muted tpl-desc">{ex.summary}</span>
                  </button>
                {/each}
              {/if}
            </div>
          </div>
        {:else}
          <div class="col gap8">
            <p class="small muted">{t("Pick complete modular feature packs (split into modules/ + lib/kit.lua):")}</p>
            <div class="chip-row">
              {#each PACK_OPTIONS as pack (pack.id)}
                {@const active = features.includes(pack.id)}
                <button
                  class="pill"
                  class:ok={active}
                  class:plain={!active}
                  onclick={() => toggleFeature(pack.id)}
                >{pack.label()}</button>
              {/each}
            </div>
            <p class="small muted" style="margin-top: 6px">{t("Or pick individual quick API blocks:")}</p>
            <div class="chip-row">
              {#each FEATURE_OPTIONS as feat (feat.id)}
                {@const active = features.includes(feat.id)}
                <button
                  class="pill"
                  class:ok={active}
                  class:plain={!active}
                  onclick={() => toggleFeature(feat.id)}
                >{feat.label()}</button>
              {/each}
            </div>
          </div>
        {/if}
      </div>

      <div class="row between wrap">
        <span class="tiny muted">
          {#if mode === "template"}
            {TEMPLATE_CARDS.find((c) => c.id === template)?.files ?? ""}
          {:else if mode === "gallery"}
            {galleryExamples.find((g) => g.id === galleryId)?.id ?? ""}
          {:else}
            {features.length} {t("selected")}
          {/if}
        </span>
        <div class="row">
          <button onclick={onClose}>{t("Cancel")}</button>
          <button class="primary" disabled={!canSubmit} onclick={submit}>
            <Icon name="plus" size={14} />{t("Create script")}
          </button>
        </div>
      </div>
    </div>
  </div>
{/if}

<style>
  .modal-backdrop {
    position: fixed;
    inset: 0;
    background: rgba(0, 0, 0, 0.55);
    z-index: 80;
    display: grid;
    place-items: center;
    padding: 20px;
  }
  .modal {
    width: min(760px, 100%);
    max-height: calc(100vh - 40px);
    overflow: auto;
    display: grid;
    gap: 12px;
    padding: 16px 18px;
  }
  .modal h3 {
    margin: 0;
    font-size: 15px;
  }
  .between {
    justify-content: space-between;
    width: 100%;
  }
  .ns-field {
    display: grid;
    gap: 5px;
  }
  .ns-body {
    min-height: 160px;
  }
  .tpl-grid {
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(min(260px, 100%), 1fr));
    gap: 8px;
  }
  .tpl-card,
  .gal-item {
    all: unset;
    box-sizing: border-box;
    cursor: pointer;
    display: grid;
    gap: 5px;
    padding: 10px 12px;
    border-radius: var(--radius);
    border: 1px solid var(--line2);
    background: var(--surface);
    text-align: left;
  }
  .tpl-card:hover,
  .gal-item:hover {
    background: var(--sel);
  }
  .tpl-card.selected,
  .gal-item.selected {
    background: var(--sel);
    border-color: var(--accent);
  }
  .tpl-head {
    gap: 6px;
  }
  .tpl-desc {
    line-height: 1.38;
  }
  .gal-list {
    display: grid;
    gap: 6px;
    max-height: 290px;
    overflow: auto;
    padding-right: 2px;
  }
  .col {
    display: grid;
  }
  .gap8 {
    gap: 8px;
  }
  .chip-row {
    display: flex;
    flex-wrap: wrap;
    gap: 6px;
  }
  .small {
    font-size: 12px;
  }
  .tiny {
    font-size: 11px;
  }
</style>
