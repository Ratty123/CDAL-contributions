# Wardrobe Presets

Saves and applies player gear visibility presets and appearance metadata using BSX Lua API 6 (`game.appearance.export_preset()`, `game.appearance.apply_preset(...)`, `game.appearance.equipped_dyes()`, and `game.appearance.visual_items()`).

Save slots in the original panel first. The **Outfit shortcuts** page lets you apply a saved outfit, change automatic switching or restore your appearance. See [player pages](../../../overlay/README.md#design-a-player-page) for compatible Detached and DX12 overlays and layout editing.

- Persists 3 named slots (`Town`, `Combat`, `Stealth`) in `data/preset_1.json`..`preset_3.json` via `bsx.json` + `bsx.fs` (with automatic `.txt` fallback for earlier presets).
- Records equipped dye slots and visual/transmog equipment metadata alongside part visibility overrides.
- Optional **Auto-apply Slot 1 on entering town** reacting to `zone_changed`.
- Restores original part visibility cleanly when reset or when the script unloads.

See [BSX Lua Examples](../../EXAMPLES.md#example-scripts).
