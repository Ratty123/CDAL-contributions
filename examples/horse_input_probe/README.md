# HorseInputProbe

A standalone Windows x64 ASI for testing [horse movement without simulated Shift](../../docs/guides/HORSE_MOVEMENT.md).
The example is experimental and builds separately from CDAL. It can move a
character on foot as well as a ridden horse. Use it only during normal play
with room to stop. The hotkeys can overlap other mods.

## Build and test

From this directory, use CMake 3.24 or later, MSVC and an extracted CDAL SDK
with the listed IDs. Set `CDAL_LIB` separately if the import library is outside
the SDK's `lib` directory.

```powershell
cmake -S . -B build -A x64 -DCDAL_SDK=C:/path/to/CDAL-SDK
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The offline tests cover hotkey release, action timing, actor pairing, both
input layouts and refusal cases. They need no running game.

## Try it in game

1. Install an ASI loader and [CDAL](../../docs/guides/QUICKSTART.md#players)
   0.2 or later with game data for the required IDs. Exit the game and copy
   only `build/Release/HorseInputProbe.asi` into `bin64`.
2. Wait 15 seconds after launch. In the newest section of
   `bin64/HorseInputProbe.log`, check for `actions on, layered on, worker on`.
   If a hook failed, check the reason above that line and in `CDAL/hooks.log`.
3. Mount up on flat, open ground and close menus. Hold **F2** to observe
   ordinary W input. Then disable other steering and leave WASD, Shift and
   the stick alone. Compare **F3** (forward) with **F4** (forward plus MoveUp).
4. Try [F5 through F7](../../docs/guides/HORSE_MOVEMENT.md#what-to-request).
   Hold one key at a time. Release to stop supplying input and let the horse
   coast to a stop. F2–F4 time out after five seconds and F5–F7 after ten.
   Release all test keys before retrying.
5. Exit the game and remove `HorseInputProbe.asi` when done.

## Read the log

- **Stationary horse.** Look for `mount-forward` and the expected `stored`
  pair on the mount line. A local sample alone only describes the rider.
  `input-inactive` means the context stopped accepting events.
- **Walk only.** Check `layerChecks`, then the Run line. `mountSupplied`
  counts added true answers. `mountPassed` counts successful native mount
  conditions, including any genuine input.
- **Trot only.** Compare Press condition results with Acc requests from
  the worker. Acc can be supplied without any chart check. Record the
  visible gait and control setting separately.

The log appends on launch. Each interval shows the last vector samples
and counts of recorded checks. `dropped` counts diagnostic updates skipped
to avoid stalling the game. No animation name or speed is recorded.
