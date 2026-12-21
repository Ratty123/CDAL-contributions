# Hot reload for native BSX plugins

Change a C or C++ function, build it while playing and see its next result without restarting the game. Your existing plugin stays loaded. It keeps its subscriptions, settings, UI and data. A small companion DLL runs the function on a copy of that data.

Use **Windows x64**, **BSX plugin API 3**, a CDAL SDK containing [reload.h](../../include/bsx/reload.h), Visual Studio 2022 with Desktop development with C++ and CMake 3.21 or later. The helper compiles one C++17 source even with a C11 plugin. You need the plugin's source. BSX.asi and the public plugin ABI stay unchanged.

**Want to try it first?** [Build this folder](#build-and-install-once) as `ReloadStarter`. It needs only FRAME and the BSX log. For a panel with live combat data, see [Combat Report](../combat_report/README.md).

[Existing plugin](#add-it-to-an-existing-plugin) · [First install](#build-and-install-once) · [Live edit](#edit-while-playing) · [Visual Studio projects](#keep-a-visual-studio-project) · [Shipping](#package-for-players) · [Troubleshooting](#when-a-reload-fails)

## Add it to an existing plugin

Pick one synchronous calculation, such as a score, layout or rule. Move its inputs and outputs into a small struct. Leave game reads, UI updates, hooks and BSX calls in your existing plugin.

### 1. Copy two files

Copy [model.h](model.h) and [logic.c](logic.c) into your project. For a C++ project, name the second file `logic.cpp`. Use the same model header on both sides.

```c
/* model.h */
#pragma once
#include <bsx/reload.h>

typedef struct Score {
    uint32_t base, points;
    uint64_t updates;
} Score;
BSX_RELOAD_MODEL(Score, 1);
```

```c
/* logic.c or logic.cpp */
#include "model.h"

static int calculate(Score* score) {
    score->points = score->base * 10u;
    ++score->updates;
    return 1;
}
BSX_RELOAD_EXPORT(calculate)
```

One plugin has one model. Keep it at most 64 KiB. Use fixed-width numbers and fixed arrays. Keep pointers, handles, heap-backed strings, objects with lifetimes and callbacks out of it. Increment the revision in `BSX_RELOAD_MODEL` whenever a field's layout **or meaning** changes, even if the size stays the same.

### 2. Connect your existing FRAME handler

Include `"model.h"` in your plugin. In `bsx_plugin_load`, replace the existing FRAME subscription. Keep your callback, user pointer and error handling.

```diff
- if (api->subscribe(api->self, BSX_EVENT_FRAME, frame, user) != BSX_OK) return 0;
+ if (bsx_reload_subscribe(api, frame, user) != BSX_OK) return 0;
```

If you have no FRAME handler yet, copy the callback and subscription from [plugin.c](plugin.c). Use `NULL` for an unused user pointer. Subscribe once. The helper owns that subscription for the plugin lifetime. To disable a feature, gate its work inside the handler.

In that handler, pass a pointer to data the resident plugin owns. Keep your existing fallback for startup and failed updates.

```c
static Score score = {2, 0, 0};
if (!bsx_reload_update(&score)) score.points = score.base;
/* Use score.points in your normal UI or game code here. */
```

Call the update regularly, even when your panel is closed. The wrapper skips overlapping and recursive frames. Transfer data from other threads safely before calling it.

### 3. Add two lines to CMake

Already using a Visual Studio project file? [Keep that project](#keep-a-visual-studio-project) and skip the CMake project changes.

After your existing `add_library(MyMod MODULE ...)` or `SHARED` target, add the following. Substitute the **CMake target name** for `MyMod`. Use `logic.cpp` if you renamed it.

```cmake
include("${CDAL_SDK}/bsx/include/bsx/reload.cmake")
bsx_enable_reload(MyMod LOGIC logic.c)
```

List the moved source only under `LOGIC`. Multiple source files are allowed. Add any extra include paths, definitions or libraries for the calculation to `MyMod_logic` separately. Use a Windows-safe target name of up to 63 ASCII characters. Start with a letter, digit or underscore. Dots and hyphens can appear inside the name. See [CMakeLists.txt](CMakeLists.txt) for a complete project.

## Build and install once

With the game **closed**, run PowerShell from the folder containing your plugin's CMakeLists.txt. For this starter keep `ReloadStarter`. For an existing plugin use your target name. Set both paths to your own folders. Keep the build directory outside the game.

```powershell
$mod = "ReloadStarter"
$sdk = "C:/CDAL-SDK"
$bin = "C:/Games/Crimson Desert/bin64"
cmake -S . -B build-dev -G "Visual Studio 17 2022" -A x64 "-DCDAL_SDK=$sdk" "-DBSX_RELOAD_PLUGINS=$bin/BSX/plugins"
cmake --build build-dev --config Release --target "${mod}_install"
```

The install target builds the plugin and its companion and installs the matching CMake component. Keep your normal setup for other resources. Launch the game and check `BSX/bsx.log` for `#1 [A] DLL A active.` The starter also logs `points=20 updates=1`.

## Edit while playing

Change `10u` to `20u` in the starter calculation. Save and run this one command in the same shell.

```powershell
cmake --build build-dev --config Release --target "${mod}_reload"
```

The target builds only the calculation and publishes a complete file. Visual Studio development projects force compilation so an edit to an included header also takes effect. The helper checks for updates about twice a second while FRAME is running. Look for `#2 [1] DLL 1 active.`, `points=40` with a higher update count, and `DLL A unloaded. Ready.` Further edits alternate between slots 1 and 2. A queued file alone does not confirm activation.

| What changed | Can I reload it while playing? |
|---|---|
| A score, filter or rule in the companion | Yes. Build the reload target. |
| A HUD label, color or position | Yes, if the companion returns that value and the existing panel already uses it. |
| A new panel, draw callback, event subscription, hook, service or game call | No. Keep these in the resident plugin and restart after rebuilding. |
| Shared fields or their meaning, even at the same size | No. Bump the model revision and install both DLLs with the game closed. |
| Other resident code or dependencies | No. Rebuild and install with the game closed. |
| Switch between two installed calculations | Yes. Add `ALTERNATE other.cpp` after the LOGIC sources. Call `bsx_reload_request()` from a resident callback. See [Combat Report](../combat_report/README.md). |

## Keep a Visual Studio project

After steps 1 and 2, you can keep your existing `.vcxproj`. Use CMake only to publish a completed build.

1. In both x64 DLL projects, add the SDK's `bsx/include` to **Additional Include Directories**. Create a shared header containing `#define BSX_RELOAD_OWNER "MyMod"`. Under **C/C++ → Advanced → Forced Include File**, give both projects the **absolute path** to that header. The owner must match the subfolder and companion prefix.
2. In your existing plugin, compile [host.cpp](../../include/bsx/reload/host.cpp) separately with C++17, C++ exceptions enabled and precompiled headers off for this file. Define `BSX_RELOAD_WATCH=1` for development only.
3. Build the calculation alone as `MyMod.A.dll` with C11 or C++17. With the game closed, copy `MyMod.dll` to `BSX/plugins` and `MyMod.A.dll` to `BSX/plugins/MyMod`. Keep compiler output outside the game.
4. While playing, rebuild only the calculation project. Set `$bin` and `$sdk` as above and run this in PowerShell from the folder containing the rebuilt DLL.

```powershell
cmake "-Dsource=$PWD/MyMod.A.dll" "-Dfolder=$bin/BSX/plugins/MyMod" -Dname=MyMod -P "$sdk/bsx/include/bsx/reload/publish.cmake"
```

For distribution, remove the `BSX_RELOAD_WATCH` definition completely and rebuild. Use the same folder layout as below.

## Package for players

Configure a **fresh** build directory without `BSX_RELOAD_PLUGINS`. This disables watching and omits the development targets. Build your plugin and install its component into a clean staging folder.

```powershell
cmake -S . -B build-ship -G "Visual Studio 17 2022" -A x64 "-DCDAL_SDK=$sdk"
cmake --build build-ship --config Release --target $mod
cmake --install build-ship --config Release --component $mod --prefix "$PWD/package"
```

Ship the resident DLL and its matching subfolder together. For the starter, the layout under bin64 is

```text
BSX/plugins/ReloadStarter.dll
BSX/plugins/ReloadStarter/ReloadStarter.A.dll
BSX/plugins/ReloadStarter/LICENSE
BSX/plugins/ReloadStarter/THIRD_PARTY_NOTICES.md
```

Include your own resources and applicable licenses and notices. Only an `ALTERNATE` build needs the B DLL. Keep companions out of the top-level plugin scan. Leave `.next.dll`, `.1.dll` and `.2.dll` out of the package. Each launch starts with A. For the starter, uninstall with the game closed by removing its DLL and matching folder.

## When a reload fails

| Symptom | Check |
|---|---|
| No reload target | Configure the development build with the path ending in `BSX/plugins`. Install that build once with the game closed. |
| A build is still pending | Wait for FRAME and check the log. A queued `<target>.next.dll` can apply on the next launch. To discard it, remove only that file with the game closed. |
| Missing file or dependency | Check the installed subfolder, target name and architecture. Use a self-contained calculation. After fixing a missing initial A, retry with `bsx_reload_request()` or restart. |
| Rejected or declined | Check the owner, export, revision, size and alignment. Returning zero discards changes. If a new calculation declines its trial, the previous calculation runs on the original data in that frame. |
| Release uncertain | Close the game before retrying. The helper stops swaps if it cannot confirm the previous DLL unloaded. |

On FRAME, `bsx_reload_status()` returns the active slot, generation, busy and stopped flags and a borrowed message. The first accepted result starts generation 1. A failed active update returns zero for your fallback. Pending manual requests coalesce.

**Load only trusted code.** Windows runs DLL initialization before the SDK checks the export. Keep the companion synchronous and free of custom DLL initialization, static cleanup, thread-local state, background work, exceptions and borrowed references that outlive the call. BSX API 3 has no unload callback for a loaded plugin. Loading and release run on a worker. Only the wrapped FRAME can try and accept new logic. Invalid native memory access can still crash the game.
