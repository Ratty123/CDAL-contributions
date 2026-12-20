# CDAL Custom UI Showcase

This optional example starts with all three surfaces hidden. It runs locally and makes no gameplay changes.

1. With BSX Overlay enabled, press `Ctrl+Alt+U` to open the controls. Press the same shortcut again to hide them.
2. Turn on **Show Telemetry Ring HUD** to display the sample charge indicator. Turn it off to hide it.
3. Press `Ctrl+Alt+R` to open the quick actions wheel. Choose **Ring HUD** to toggle the indicator from the wheel.
4. Choose **Reset Demo** to restore the initial values and hide the indicator. Reloading the example starts it hidden again.

Edit `ui.json` in UI Designer. Each surface sets `visible` to `false` so mounting it cannot flash a window before Lua runs. The shortcuts still work while the surfaces are hidden. The ring also checks `state.hud_enabled` and animates only while enabled.

The Lua API 4 script uses `BSX.CustomUI/1`. If the service is unavailable, the script logs standby status.
