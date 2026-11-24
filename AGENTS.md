# AGENTS.md — DIAMOND

DIAMOND is the FO4VR runtime for physical weapon reloads authored in Reload Maker. `README.md` describes what players see and how to build it. The reload contract (admission and fallbacks, templates, completion, delivery) is shared with Reload Maker, which authors and exports the reload packs; this file holds only DIAMOND's own rules.

## Identity and paths

- Build with the auto-deploying `custom-fast` preset, `Release`; DLL and PDB deploy to `F4SE\Plugins` under the mod folder set by `COPY_PLUGIN_BASE_PATH` in `CMakeUserPresets.json`.
- Config: `Documents\My Games\Fallout4VR\Mods_Config\DIAMOND\DIAMOND.toml`, organized at startup by RPS Framework's settings store (`RPS::Settings`), which carries a `DIAMOND.ini` of earlier versions over once. Mods Config FO4 VR edits it in game from `data/mod/ModsConfigFO4/Config/DIAMOND/spec.json`. DIAMOND publishes no interface.
- The build deploys the DLL, the PDB and `data/mod` (the Mods Config page). Reload packs (the `DIAMOND_<source plugin>.esp` plugins, `F4SE/Plugins/DIAMOND/Packs`, `F4SE/Plugins/DIAMOND/Generated` and the magazine meshes) are exported by Reload Maker and installed as their own mod.
- Task scratch goes under the ignored `local/`.

## Providers

- ROCK (provider API 2: Weapon 2.1, WeaponParts 2.1, Collision 2.1, Grab), PAPER 2.0 and RPS UI Framework 2.0 are the runtime providers. CMake binds their headers from their own repositories through `ROCK_INCLUDE_DIR`, `PAPER_INCLUDE_DIR`, `RPSUI_INCLUDE_DIR` and `RPS_FRAMEWORK_INCLUDE_DIR`; `Runtime::connect` acquires every table and fails closed when one is missing.
- DIAMOND reloads weapon slot 0 (`src/RockAccess.h`). With two weapons equipped, holstering one moves the other into slot 0.
- DIAMOND owns the whole state of every gun it keeps a record for (rounds, chamber, magazine, action) and takes precedence over PAPER, which takes precedence over ROCK. `Runtime::claimPhysicalReload` holds PAPER's PhysicalReload lease on that exact equipped item every frame, through menus and provider interruptions, and PAPER keeps nothing of a leased gun, so a one-frame gap hands the gun back to PAPER. A gun DIAMOND never bound stays PAPER's until its first binding records it; one whose composition no variant fits goes back to PAPER for that equip.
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
- Settings: `src/SettingsCatalog.h` (`kSettings`) is the one catalog of keys, ranges, choices, defaults and help. The Mods Config page shows every option with the catalog's range, choices and default; `DiamondModsConfigSpecTests` fails when they drift, so change both together.
- Mods Config's calls, F4SE Load and ROCK's frame callback all run on the game's main thread, so `Configuration` takes no lock. `src/ModsConfigClient.cpp` connects at `kPostLoad` under `DIAMOND`; each pending change becomes a preview value in `Configuration`, laid over the file's values without writing it, and published as a complete `Config` the frame owner takes and applies when visual writes are permitted. A Discard or the menu closing drops previews; a Save, which wrote the file in place, ends them and reads the file again. No file polling or watcher: hand edits apply at the next start. `src/ModsConfigFO4Api.h` is Mods Config's client header, copied as is: refresh it from Mods Config, never edit it. Without Mods Config nothing is called.
- The pickup outline draws the exact transformed pickup box through RPS UI WorldDraw; one passive RPS UI panel shows what to do and the magazines and rounds left, without capturing input. Each shows Never, Inside, Near (within `kNearPouchGame` of the box) or Always, and both show while Mods Config is open on the `pouch` or `pouchIndicator` page (its page events, `mods_config_client::pouchPageShown`) so the pouch can be placed. The panel follows the RPS UI theme unless a fixed colour is chosen. The visual pouch stays available during menus when visual writes are allowed, while drawing and grabbing stay disabled. Hover haptics and feedback use the same free-hand and supported-magazine checks.
- The original pouch mesh and materials load through the game's virtual filesystem; no replacement NIF or ESP records. Attach the collision-free visual clone to the live Chest bone and detach on skeleton or lifecycle loss. Pouch mesh XY maps to chest XZ, with model Z facing chest-forward Y. Default chest placement copies the Virtual Holsters Holster6 transform but never reads or requires that mod at runtime.

## Magazine counter

- A held magazine (and, with `ShowOn = HeldOrAimed`, a loose one the wand points at) shows its rounds through an RPS UI NumberOverlay 2.1, drawn by the host in the chosen style, colour and size. Pointing at a loose magazine reads it without recording it in the ammunition ledger. The game's take prompt of a magazine is hidden through the wand label vtable slots only while `HidePickupPrompt` is on.

## Weapon counter

- DIAMOND draws no weapon ammo counter and never touches the native one. While its reload is bound it takes slot 0 of ROCK's shared counter with Weapon 2.1 `setCounterPresentation`, renewed every frame with a two-frame lease: the loaded count is the seated magazine's rounds and the chamber cartridge marks the chambered round (`WeaponCounter.ChamberCartridge`; off, the chambered round counts with the magazine). Chamberless feeds show no cartridge. It also says `NO MAG` while a detachable magazine is out, can count the reserve in full magazines, and turns amber or red for a low or empty magazine, each by its `WeaponCounter` option. The presentation wins over PAPER's chamber marker and lapses by itself when DIAMOND stops.
