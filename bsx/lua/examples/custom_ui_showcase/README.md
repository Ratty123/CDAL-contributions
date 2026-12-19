# Obsidian Gold Custom UI Showcase

Safe-tier example demonstrating the BSX Custom UI Framework (`BSX.CustomUI/1`, schema `"bsx.ui/1"`).

## What this example shows

- **Obsidian Gold Atelier (`studio_drawer`)**: draggable, resizable floating drawer with pill toggles, segmented profile selector, gradient sliders, RGBA color picker, 2D XY focal pad, and action buttons.
- **Charge Telemetry (`telemetry_ring_hud`)**: circular progress ring and tick bar anchored bottom-right, driven by live demo state (`visible_when: "state.hud_enabled"`).
- **Quick Actions (`quick_wheel`)**: interactive 6-sector radial wheel centered on screen.
- **Safe offline & in-game behavior**: uses only local demo state (`changes: false`, `needs_ids: []`). When BSX Overlay is disabled or running offline under `bsx-lua-run`, the script logs standby status and stays active without errors.

## Hotkeys

- `Ctrl+Alt+U`: toggle the Obsidian Gold Atelier drawer.
- `Ctrl+Alt+R`: toggle the Quick Actions radial wheel.

## Files

- `script.json`: safe-tier Lua API 4 manifest.
- `ui.json`: declarative `"bsx.ui/1"` layout, Obsidian Gold theme tokens, and three surfaces (editable visually in CDAL Studio's UI Builder).
- `main.lua`: mounts `ui.json` with `bsx.custom_ui.mount_file`, pushes reactive demo state, and dispatches UI events on the game `FRAME` thread.
