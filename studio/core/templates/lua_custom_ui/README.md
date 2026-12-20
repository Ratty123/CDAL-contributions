# {{NAME}}

1. Open this script in CDAL Companion and choose **Open in UI Designer → Custom UI**.
2. Select an individual layer to drag or restyle it. Use **Move UI** to reposition the whole panel.
3. In **Preview**, drag Strength and select a profile. **Reset** restores all three controls. **Apply** sends an event to `main.lua` that logs the profile and strength. Connect your mod in that handler.
4. Save `ui.json`. Run with BSX Lua and BSX Overlay enabled. Press **F8** to toggle the panel. Edit the surface shortcut if the key is already taken.

The overlay owns the document state. To change it from Lua use `bsx.custom_ui.set_state(DOC_ID, { intensity = 50 })`. Send only the keys you mean to change.
