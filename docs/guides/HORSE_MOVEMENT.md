# Walking, trotting and galloping without simulating Shift

The rider and horse can both receive movement updates. **Check the horse's own
input component first.** A full vector on the rider tells you nothing about what
the horse stored. Once the horse walks, keep steering and let its movement
conditions ask for Run. Multiplying the vector cannot answer those checks.

The [standalone C++ example](../../examples/horse_input_probe/README.md) uses CDAL
hooks. It sends no W, Shift or controller events. These are experimental input
requests. The game still chooses the gait, applies its timing and stamina rules
and handles braking. See the [mounted test results](../pitfalls/README.md#pf-193-the-base-input-hooks-missed-the-horses-action-checks)
for the builds and limits of the evidence.

## What to request

Hold one test key at a time on clear ground. Let the horse stop between trials.
Each row keeps the same forward vector. The keys select experiments in the example.

| Test | Horse movement conditions | Movement worker |
|---|---|---|
| F3 · Walk | Leave every action unchanged. | Leave every action unchanged. |
| F5 · Trot | Answer `Key_Run` when asked. | Answer `Key_Run` if asked. |
| F6 · Trot with acceleration | Same as F5. | Keep Run. Also allow one `Key_Run_Once_AccByInput` response per actor every 500 ms. |
| F7 · Gallop, Standard controls | Keep Run. Allow `Key_Run_Press` after 200 ms and `Key_Run_Once` only on the first accepted forward update. | Same as F6. |

Allow the first eligible acceleration request immediately. Start the cooldown
only when the probe supplies a response. Keep it per actor and per command,
even when the game changes threads. The 500 ms spacing is a test setting.
The Press threshold comes from the input map. The gallop trial used Press
without supplying Once. Leave Dash and Brake alone. Classic controls may
take a different branch.

## 1. Follow the vector through the copy

Use the named constants under `cdal::ids`. The table gives the numbers for
[looking them up](../reference/ids.md#builds). Require all IDs for each feature
and check each shared hook installation. Several IDs describe addresses only.
Verify the observed layouts and calling conventions again after a patch.

| ID | Name | What to check |
|---|---|---|
| 185 | `ClientInputActorComponent::ControlGateBranch` | RDI holds the input component. Compare BL with `PlayerInputMode` (764). Leave the mode unchanged. |
| 6553 | `ClientInputActorComponent::MoveVectorAfterRead` | RAX points to a borrowed pair of floats. Redirect RAX to a stable, mod-owned pair for this copy only. Never write into the original pair. |
| 5276 | `Unclassified::ProperHorseControlsSiteD` | Check the pair stored at component +0x48. This site can also run when the update skipped the read. Require a matching redirect first. |

The probe supplies `(0, 1)` to both the local rider and the verified mount.
It needed no extra `MoveUp` or `VehicleAccelerate` response to start walking.
At 5276 the processed pair at +0x38 and the strength band at +0x94 still
describe the previous update. Look across several updates. A walking horse
can already reach band 3.

**For camera-independent steering**, keep your direction calculation.
Replace both the fixed pair in `onAfter()` and the exact-forward `straight()`
check in `onStored()`. Compare the stored pair with the vector you requested
for that component. Otherwise an angled vector can steer the horse while the
action logic waits forever for `(0, 1)`.

## 2. Identify the actor before answering

The active reader gets a context and a hash. Many actors share the context.
The [probe callbacks](../../examples/horse_input_probe/HorseInputProbe.cpp)
identify the caller in two places.

| ID | Name | How to scope the request |
|---|---|---|
| 2337 | `Unclassified::KeyedWorldLookup` | In `onKeyed()`, read the control owner at `[RCX + 8]` and the action hash at `[[RDX] + 8]`. Save the previous thread-local state, set the actor and hash while calling the original, then restore it. A positive condition passes when 2337 returns **zero**. Preserve that result. |
| 1913 | `NormalMovementMethod::UpdateMovementRecordCall` | In `onWorker()`, check that RCX and RDI both point to the movement method and read its owner at `[RDI + 0x20]`. |
| 1125 | `NormalMovementMethod::UpdateWorker` | In `origin()`, accept worker queries only from this function after 1913. An unrecognized caller gets the original answer. |

Resolve the controlled actor through `WorldSystem::sInstance` (1),
`WorldSystem::ActorManager` (193) and `ClientActorManager::ControlledActor` (194).
Use `Actor::Components` (195) and `Actor::Key` (306). The
[`paired()` check](../../examples/horse_input_probe/probe.hpp) requires the
rider's link to name this mount and seat zero, the mount's enabled driver
seat to name the rider, and the mount's input slot to match this component.

Keep a record per owner only after confirming the vector copy. Match the
command, owner, component and input context on the querying thread. The
example expires records after 80 ms and rechecks the live seat and input
blocks. An address saved for comparison grants no ownership of a game object.

## 3. Hook the reader the game actually uses

The same virtual slots have two implementations. The layered functions have
historical names in CDAL. Hooking only the [base readers](../research/INPUT_SYSTEM.md#call-and-ownership-contracts)
can leave both counters at zero even while 2337 checks Run.

| Virtual slot | Base context | Layered context seen on horseback |
|---|---|---|
| +0x48 · vector | 408 `InputContext::ReadActionVector` | 2303 `RadialCursor::CheckActionB` |
| +0x40 · active | 409 `InputContext::IsActionActive` | 5126 `Unclassified::KeepTwoHandedWeaponSelectedFunctionE` |

`identifyContext()` recognizes the base table (414) or verifies both layered
slots. The [table reader and action rules](../../examples/horse_input_probe/probe.hpp)
use separate layouts. The active and mask bytes are +0x5E and +0x78 on the
layered action, +0x1C and +0x1D on the base action.

In the active hook, call the original `bool(context, uint32_t hash)` first.
Preserve true. Only add true for a matching request in the table above when
the action is known, inactive and unmasked. Respect `InputContext::AcceptEvents`
(411), `ClientInputActorComponent::MoveBlocked` (413), its adjacent action
block, real steering, brake, focus loss and release. Never force 2337 to pass
or change the shared action table.

### Action hashes

These are game action hashes. CDAL ID 407 is `InputMap::HashActionName`.
The example uses precomputed values to avoid allocating in the hooks.

| Action | Hash | Action | Hash |
|---|---|---|---|
| `MoveAnalog` | `0xF623030B` | `Key_Run` | `0x9D910FC4` |
| `Key_Run_Once` | `0x6E1DFF47` | `Key_Run_Press` | `0xB5E8B03C` |
| `Key_Run_Once_AccByInput` | `0xEDD763DD` | `Key_Brake` | `0x377B9DB8` |
| `MoveUp` | `0xE644CE16` | `VehicleAccelerate` | `0xD20DE77E` |
