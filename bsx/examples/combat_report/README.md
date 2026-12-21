# Combat Report

This optional example switches between a C calculation and a C++ calculation while keeping one overlay panel and up to 32 live hit observations. For the minimum changes to your own plugin, use the [native reload starter](../reload_starter/README.md).

## Build and install

Use Windows x64, BSX plugin API 3, BSX Overlay, Visual Studio 2022 with Desktop development with C++ and CMake 3.21 or later. With the game closed, run PowerShell from this example in the unpacked SDK. Set `$bin` to your own bin64 path.

```powershell
$bin = "C:/Games/Crimson Desert/bin64"
cmake -S . -B build-dev -G "Visual Studio 17 2022" -A x64 "-DBSX_RELOAD_PLUGINS=$bin/BSX/plugins"
cmake --build build-dev --config Release --target CombatReport_install
```

## Switch implementations

1. Start the game with BSX Overlay enabled. Open **F10 → Mods → Combat Report**. The first line shows **DLL A** and **Skill mix**, the name of the active calculation.
2. Check **Sample data** and **Last 8 only**. Skill 41 appears on 5 of 8 hits.
3. Press **Swap DLL** once. **DLL B** runs [Target focus](targets.cpp) and reports target 7 on 4 consecutive hits. Wait for **DLL A unloaded**. The panel and checkboxes should remain in place.
4. Press **Swap DLL** again to return to [Skill mix](skills.c).

## Verify live state across a rebuild

1. Turn **Sample data** off. Get a few hits and wait for the live totals to settle. Stay in the same world and leave the window setting unchanged.
2. From Skill mix, press **Swap DLL** to select B. Note the live totals.
3. Change the text `Skill mix` in `skills.c`, save and run the following command while the game stays open.

```powershell
cmake --build build-dev --config Release --target CombatReport_reload
```

4. Look for your text, a higher generation and slot **1** or **2**. Wait for **DLL B unloaded**. Press **Swap DLL** to return to the installed A. Check that the development slot unloaded.
5. In `BSX/bsx.log`, compare the three `[Combat Report]` snapshots for B, the development slot and A. Check for matching live totals and window counts and an unload confirmation for every replaced DLL.

Totals count HIT, DEATH and REVIVE observations from all actors. A hit does not establish damage or kill credit. New events can increase the totals. Title, loading and a new combat generation clear live history. The sample works even when combat events are unavailable.

To uninstall, close the game and remove only `BSX/plugins/CombatReport.dll` and its matching `CombatReport` folder. See [packaging and troubleshooting](../reload_starter/README.md#package-for-players) for the developer files and failure behavior.
