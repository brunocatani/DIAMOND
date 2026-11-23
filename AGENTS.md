# AGENTS.md — DIAMOND

DIAMOND is the FO4VR runtime for physical weapon reloads authored in Reload Maker. Before any change, read the `build-diamond-reloads` skill: it holds the reload contract shared with Reload Maker (admission and fallbacks, templates, completion, delivery). This file holds only DIAMOND's own rules.

## Identity and paths

- Build with the auto-deploying `custom-fast` preset, `Release`; DLL and PDB deploy to `F4SE\Plugins` under the mod folder set by `COPY_PLUGIN_BASE_PATH` in `CMakeUserPresets.json`.
- Config: `Documents\My Games\Fallout4VR\Mods_Config\DIAMOND\DIAMOND.ini`, created from compiled defaults only when missing.
- Task scratch goes under the ignored `local/`; reusable reload procedures go in the skill and dated evidence follows workspace Docs routing. Change Reload Maker only when it is within the requested scope. Enabling DIAMOND's ESPs is the user's action.

## Providers

- ROCK (provider API 2: Weapon 2.1, WeaponParts 2.1, Collision 2.1, Grab), PAPER 2.0 and RPS UI Framework 2.0 are the runtime providers. CMake binds their headers from their own repositories through `ROCK_INCLUDE_DIR`, `PAPER_INCLUDE_DIR`, `RPSUI_INCLUDE_DIR` and `RPS_FRAMEWORK_INCLUDE_DIR`; `Runtime::connect` acquires every table and fails closed when one is missing.
- DIAMOND reloads weapon slot 0 (`src/RockAccess.h`). With two weapons equipped, holstering one moves the other into slot 0.
- Native helpers keep runtime byte qualification and ROCK's existing casing hook. ROCK patches the entries of 330C80 and EC4B90; qualify their bodies past the patch and call the entries. The calls DIAMOND redirects that PAPER also redirects (331110, 3E1D74; PAPER reads FF41D9) resolve through `RPS/Runtime/HookChain.h` and call whatever they reached, so either plugin may patch first.
- Input follows ROCK's firing-hand reload mapping: the standard right-hand Glock uses physical right A (OpenVR button 7).

## Private reload data

- Shared curves are immutable owned values. Selector/binding identity remains independent of numeric sample storage; do not merge receiver records because curves match.
- The selected profile owns its concrete mechanism and feed rules. Runtime binds a context-owned magazine copy, keeping catalog fits/objects unchanged for other assemblies. Retain that copy until reload cleanup releases its references.
- Typed selection/source diagnostics name the actual missing or ambiguous part. Static editor replay is not proof of live provider or collision admission.

## Hands and transforms

- Magazine supply and insertion follow physical hand occupancy, independent of the configured primary hand. The physical left hand uses the saved left fit and the right hand the saved right fit; primary or off-hand roles never select a different pose. Active magazine transfers stay on their acquired hand. Never reserve the weapon-holding off-hand when the primary hand handles a magazine.
- Saved Reload Maker hand matrices use ordinary active rotations. Transpose them exactly once into ROCK/Ni basis rows, for both wrist placement and every finger local; translations and scales stay unchanged. Never transpose incoming ROCK transforms or quaternion-based slide and part poses again. `MagazineTests` independently checks source JSON point and chain evaluation.
- Use the existing authored-hand and anchor mirror implementation for the opposite hand; never invent generic finger matrices or require separately authored hands.

## Glock reference behaviour

Preserve all of it:

- Physical reload with complete slide, barrel and sight motion; empty-slide lock; Toolkit-native shell eject; authored extraction followed by engine-owned dropped-magazine physics; capture anywhere on the finite authored insertion rail; full native refill after physical seating and release; firing-hand reload-button or manual-pull slide release.
- Ejecting a magazine keeps its chambered round; seating a full replacement adds capacity plus that round and permits immediate firing.
- A full manual pull on an empty weapon latches open, and over-pulling cannot release an empty catch. The reload/slide-release button closes a manually held empty catch; after last-shot lock it still ejects the old magazine.
- All fourteen full and empty world magazine records use their accepted exact left-hand wrist and finger pose, including manual recovery and holstered-weapon carry.
- Glock composition admission is gated by magazine compatibility alone. Unknown sights, receivers and other non-magazine attachments never disable the weapon (no accessory whitelist). Use the exact exported receiver/magazine curve when available, otherwise the complete Standard receiver (`Glock19x.esp` 000FAF) curve for that magazine.
- Seven saved magazine poses, including the 50-round drum, have fourteen full and empty world NIFs and per-source generated ESP MISC records. The drum uses its exported shared animated body and hides feed children for empty extraction. Import current fits through a fresh editor export, never the old fixed-name bundle.
- Keep current magazine-owned rounds and supply behaviour. Adding a weapon never authorizes another ammunition or supply system, and ejection or free hands never spawn magazines automatically.

## Ammo pouch

- The vanilla Military Ammo Bag is an independent left-chest pouch: a fresh left grab inside its configured area draws a matching magazine whenever an authored reload is active, including before ejection.
- Admission, haptics and availability use ROCK Collision's `PrimaryPalmAnchor` descriptor. Validate the descriptor, publication frame and generations and fail closed when absent or ambiguous; never enlarge the volume or substitute a wrist offset. Authored magazine placement and insertion stay wrist-based because that is their saved transform contract.
- PALM's DIAMOND page edits `DIAMOND.ini` and calls `DIAMONDAPI_ReloadSettingsV1` on its F4SE task thread, which is not ROCK's animation owner thread. Parse on the caller and publish complete `PouchConfig` values through `PouchSettingsMailbox`; the frame owner takes them without waiting and applies scene transforms only when visual writes are permitted. No thread-equality check, runtime `AmmoPouch.json` or file polling. `include/DIAMOND/Configuration.h` shares keys and ranges with PALM.
- `ShowGrabZone` draws the exact transformed pickup box through RPS UI WorldDraw; one passive RPS UI panel gives availability feedback without capturing input. The visual pouch stays available during menus when visual writes are allowed, while drawing and grabbing stay disabled. Hover haptics and feedback use the same free-hand and supported-magazine checks.
- The original pouch mesh and materials load through the game's virtual filesystem; no replacement NIF or ESP records. Attach the collision-free visual clone to the live Chest bone and detach on skeleton or lifecycle loss. Pouch mesh XY maps to chest XZ, with model Z facing chest-forward Y. Default chest placement copies the Virtual Holsters Holster6 transform but never reads or requires that mod at runtime.

## Weapon counter

- DIAMOND draws no weapon ammo counter and never touches the native one. While its reload is bound it takes slot 0 of ROCK's shared counter with Weapon 2.1 `setCounterPresentation`, renewed every frame with a two-frame lease: the loaded count is the seated magazine's rounds and the chamber cartridge marks the chambered round (`[WeaponCounter] bChamberCartridge`; off, the chambered round counts with the magazine). Chamberless feeds show no cartridge. The presentation wins over PAPER's chamber marker and lapses by itself when DIAMOND stops.

## Pending API rework

When work on DIAMOND's API starts, rework it the way ROCK's 1.0 reset did (master `AGENTS.md`, section 15):

- Move the public headers into `include/DIAMOND/`, self-contained, with `kMajor`/`kMinor` in each interface header and one page per interface in `docs/api/`. Drop every SDK copy and bind other providers from their own `include/` directories.
- Squash every earlier version and minor of each interface into exactly 2.0. Every request for a major-1 version fails closed: discovery returns a logged unsupported-version status and never a table.
- Whatever is not carried into the squashed version is deleted with its code, tests and docs. No code or behaviour is kept to serve an older version: it is either in the new version or dead.
- `include/DIAMOND/Configuration.h` and the `DIAMONDAPI_ReloadSettingsV1` export gain version constants as part of the rework.
- Update `providers/DIAMOND.toml` in the API release registry (headers, `headers_ready = true`) and run `check.py`.
