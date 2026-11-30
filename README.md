# DIAMOND

[![License: personal mod](https://img.shields.io/badge/license-personal%20mod-orange.svg?style=flat-square)](LICENSE)

> A Fallout 4 VR F4SE plugin for physical weapon reloads: take the magazine out, draw a fresh one from the pouch on your chest, push it into the weapon and work the action with your own hands.

**DIAMOND is a personal mod.** The author will not release it on Nexus Mods, so do not expect it there: what is in this repository is all that is provided. It has no packaged release and no support, and you build and use it at your own risk. You may use its code in your own mods. You may not release it, or bundle it into your own mod, mod list or pack, without the author's explicit permission. See [License](#license).

## Table of Contents

- [Background](#background)
- [Install](#install)
- [Reloading](#reloading)
- [Configuration](#configuration)
- [Building mods with DIAMOND](#building-mods-with-diamond)
- [Building DIAMOND from source](#building-diamond-from-source)
- [License](#license)

## Background

[ROCK](https://github.com/brunocatani/ROCK) makes your weapon a physical object held by physical hands, and [PAPER](https://github.com/brunocatani/PAPER) plays the game's reload animations on it. DIAMOND replaces the animation with the reload itself: the magazine, the rounds in it and the weapon's action become things you handle.

DIAMOND is the runtime. What it knows about a weapon comes from a **reload pack**, authored in [Reload Maker](https://github.com/brunocatani/reload_maker): where the magazine sits and how it slides out, how each hand holds it, how far the slide or bolt travels and where a hand grabs it, and which sounds each step makes. A weapon without a pack keeps PAPER's reload.

What it provides:

- **Magazines you handle** - the release sends the magazine out of the weapon, and it falls as a physical object. A new one is caught along its path into the magazine well, slides in and seats. A magazine keeps its own rounds: a half-empty one you drop is still half empty when you pick it up.
- **An ammo pouch** on your chest. Reach into it with a free hand and grab to draw a magazine for the weapon you are reloading, filled from your loose rounds. A panel beside it says what to do and how many magazines or rounds are left, and your hand vibrates while a magazine is ready.
- **The action** - pull the slide, bolt or charging handle by hand. The slide locks open on the last shot, and closes on a new magazine when you pull it or press the reload button. A full pull on an empty weapon latches it open.
- **The chambered round** - taking the magazine out leaves the round in the chamber, so a full magazine gives its capacity plus one, and the weapon can fire at once.
- **Other feeds** - packs describe revolvers with speedloaders, break actions loaded shell by shell, pump and lever actions with tube magazines, bolt actions with fixed magazines, and energy weapons with cells.
- **Counters** - a number over a held magazine shows its rounds, and ROCK's weapon counter shows the seated magazine with a cartridge for the chambered round, `NO MAG` while the magazine is out, and the reserve in rounds or in full magazines.

DIAMOND works on the weapon in ROCK's first weapon slot. With a weapon in each hand, holster one and the other becomes the one DIAMOND reloads.

## Install

DIAMOND has no packaged release. This repository is its source: [build it](#building-diamond-from-source) to use it.

### Requirements

- Fallout 4 VR `1.2.72.0` and [F4SEVR](https://f4se.silverlock.org/).
- [ROCK](https://github.com/brunocatani/ROCK) 1.0.4 or newer with its requirements.
- [PAPER](https://github.com/brunocatani/PAPER) 2.0.2 or newer.
- [RPS UI Framework](https://github.com/brunocatani/RPS_UI_Framework) 2.0.2 or newer, which draws the pouch panel, its pickup outline and the magazine counter.
- Recommended: [Mods Config FO4 VR](https://www.nexusmods.com/games/fallout4/mods/110945), the in-game menu with DIAMOND's settings page; without it, edit `DIAMOND.toml` by hand.
- A reload pack for each weapon mod you want to reload by hand, and an ESL loader for Fallout 4 VR, because the packs' plugins are ESL-flagged.

All three mods are required: when one is missing, or older than the one this build was made for, DIAMOND stays off and the game keeps running.

### Files

The build puts the plugin and its Mods Config page into the mod folder you configure, under `Data`:

```text
F4SE/Plugins/DIAMOND.dll
ModsConfigFO4/Config/DIAMOND/spec.json
```

Reload packs install beside it as their own mod:

```text
DIAMOND_<source plugin>.esp
F4SE/Plugins/DIAMOND/Packs/
F4SE/Plugins/DIAMOND/Generated/
Meshes/
```

Each `DIAMOND_<source plugin>.esp` holds the magazine objects for one weapon mod and needs that mod's plugin. Enable only the ones whose weapon mod you use.

### Compatibility

- **Weapons without a pack**, and weapons whose installed parts no pack variant fits, reload through PAPER as before.
- **PAPER** leaves a weapon alone while DIAMOND reloads it: DIAMOND then owns its rounds, chamber, magazine and action.

## Reloading

For a pistol or rifle with a detachable magazine:

1. Press the reload button of the hand that holds the weapon. The magazine comes out and falls.
2. Reach into the pouch on your chest with a free hand and grab. A full magazine is in your hand.
3. Bring it to the magazine well. It catches along its path and slides in; let go once it seats.
4. If the slide is locked open, pull it back and let go, or press the reload button again.

A magazine you let go of falls and stays in the world; pick it up later with its rounds in it.

## Configuration

The settings file is in your Windows Documents folder:

```text
My Games/Fallout4VR/Mods_Config/DIAMOND/DIAMOND.toml
```

DIAMOND creates it with every option at its default the first time it starts, and later adds options a new version brings. Each option has its help above it, and your own `#` notes are kept. A `DIAMOND.ini` of an earlier version is carried over once.

In game, [Mods Config FO4 VR](https://www.nexusmods.com/games/fallout4/mods/110945) edits the same options: hold both thumbsticks pressed in to open it, then pick **DIAMOND**. Each change shows in the game as you make it; Save writes it to the file and Discard undoes it. While the **Ammo Pouch** or **Pouch Indicator** page is shown, the pouch's pickup area and its panel show on your chest, so you can see where you place them. Edits made in the file by hand apply at the next start.

| Mods Config page | Table | What it sets |
| --- | --- | --- |
| Ammo Pouch | `[Pouch]` | Whether the pouch shows, and its place, turn and size on your chest |
| Ammo Pouch | `[Pouch.Pickup]` | The centre and size of the area your hand reaches into, and when its outline is drawn |
| Ammo Pouch | `[Pouch.Feedback]` | The vibration while a magazine is ready, its strength and interval |
| Pouch Indicator | `[Pouch.Indicator]` | The panel beside the pouch: when it shows, what it counts, its colours, size and place |
| Magazine Counter | `[MagazineCounter]` | The number over a magazine: on held or also aimed-at magazines, its style, colours, size and height |
| Weapon Counter | `[WeaponCounter]` | What DIAMOND shows on ROCK's weapon counter: the chamber cartridge, `NO MAG`, the reserve unit and the low-ammunition colours |

[src/SettingsCatalog.h](src/SettingsCatalog.h) lists every option with its range, default and help.

The log is `Documents/My Games/Fallout4VR/F4SE/DIAMOND.log`. A pack DIAMOND refuses is named there with the reason. When reporting a problem, include the weapon, its mod, the magazine and the log from that game session.

## Building mods with DIAMOND

DIAMOND publishes no interface for other mods. To add reloads for a weapon, author a pack in [Reload Maker](https://github.com/brunocatani/reload_maker); DIAMOND needs no change for a new weapon.

## Building DIAMOND from source

### Prerequisites

- Windows x64 with Visual Studio 2022 (v143 toolset and a Windows SDK), with Desktop development with C++.
- CMake 4.2 or newer.
- [vcpkg](https://github.com/microsoft/vcpkg), with the `VCPKG_ROOT` environment variable pointing to it.
- Checkouts of [CommonLibF4VR](https://github.com/ArthurHub/CommonLibF4VR), [ROCK](https://github.com/brunocatani/ROCK), [PAPER](https://github.com/brunocatani/PAPER), [RPS UI Framework](https://github.com/brunocatani/RPS_UI_Framework) and [RPS Framework](https://github.com/brunocatani/RPS_Framework).
- [Dear ImGui](https://github.com/ocornut/imgui) sources at the revision RPS UI Framework names.

DIAMOND uses C++23. vcpkg installs the other libraries from `vcpkg.json`.

### Build

First build RPS Framework from its own checkout. Its `custom-fast` preset stages the package DIAMOND links:

```powershell
cmake --preset custom-fast
cmake --build --preset custom-fast
```

`CMakeLists.txt` looks for the other checkouts relative to a workspace folder two levels above this repository. Each location is a cache variable; set the ones that differ in `CMakeUserPresets.json`, which Git ignores:

```json
{
  "version": 3,
  "configurePresets": [{
    "name": "custom-fast",
    "inherits": "fast",
    "cacheVariables": {
      "CMAKE_TOOLCHAIN_FILE": "$penv{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake",
      "POST_BUILD_COPY_PLUGIN": true,
      "COPY_PLUGIN_BASE_PATH": "D:/path/to/mods/DIAMOND",
      "COMMON_LIB_F4VR_PATH": "D:/path/to/CommonLibF4VR",
      "ROCK_INCLUDE_DIR": "D:/path/to/ROCK/include",
      "PAPER_INCLUDE_DIR": "D:/path/to/PAPER/include",
      "RPSUI_INCLUDE_DIR": "D:/path/to/RPS_UI_Framework/include",
      "RPSFramework_DIR": "D:/path/to/RPS_Framework/build-fast/stage/lib/cmake/RPSFramework",
      "IMGUI_DIR": "D:/path/to/imgui"
    }
  }]
}
```

`COPY_PLUGIN_BASE_PATH` is the mod folder the build deploys into (a mod manager's mod folder or the game's `Data` folder). The OpenVR import library has no variable: it is taken from `main_projects/ROCK/third_party/openvr` under that workspace folder, so keep ROCK checked out there.

From this repository's root:

```powershell
cmake --preset custom-fast
cmake --build build-fast --config Release --target DIAMOND
```

The build copies `DIAMOND.dll` and `.pdb` to `F4SE/Plugins` in that folder, and the contents of `data/mod` (the Mods Config page) to the folder itself. It deploys no reload pack: packs are exported by Reload Maker.

DIAMOND requires each ROCK, PAPER and RPS UI interface at the minor version of the headers it was compiled against, so build against the headers of the mods you run.

### Tests

Tests share `build-fast` but are built only on request:

```powershell
cmake --build build-fast --config Release --target build_tests
ctest --test-dir build-fast -C Release --output-on-failure
```

They run the reload, slide, magazine, hand pose, sound and pack loading rules against the authored data of twelve weapons in [tests/fixtures](tests/fixtures/), and cover the pouch, the settings file and the Mods Config page against the option catalog. `DiamondProfileCheck` (from [tools/ProfileCheck.cpp](tools/ProfileCheck.cpp)) checks a pack's files the same way from the command line.

### Source layout

| Path | Contents |
| --- | --- |
| [data/mod](data/mod/) | Game data the build deploys: the Mods Config page |
| `src/Plugin.cpp`, `src/Runtime.cpp` | F4SE Query and Load, the provider connections and the frame update |
| `src/ContentCatalog.cpp`, `src/WeaponPack.cpp`, `src/Profile.cpp`, `src/Admission.cpp` | Loading reload packs and choosing the profile that fits the equipped weapon |
| `src/ReloadDriver.cpp`, `src/SlideDriver.cpp`, `src/SlideMotion.cpp` | The reload and the weapon's action |
| `src/Magazine.cpp`, `src/MagazineHands.cpp`, `src/MagazinePersistence.cpp`, `src/LoosePresentation.cpp` | Magazines, how hands hold them, their saved rounds and loose weapons' state |
| `src/AmmoPouch.cpp`, `src/PouchUI.cpp`, `src/PouchHaptics.cpp`, `src/MagazineCounter.cpp` | The pouch, its panel and vibration, and the magazine counter |
| `src/NativeReload.cpp`, `src/NativeCasing.cpp`, `src/NativeReserve.cpp`, `src/NativeSound.cpp` | The game's own reload, casing, ammunition and sound functions |
| `src/SettingsCatalog.h`, `src/Configuration.cpp`, `src/ModsConfigClient.cpp` | The option catalog, the settings file with its live previews, and the client of Mods Config FO4 VR (`src/ModsConfigFO4Api.h` is Mods Config's header, copied as is) |
| [tests](tests/) | Tests and their authored fixtures |

## License

[Personal Mod License](LICENSE): the GNU GPL v3's terms with two added rules. In short:

- You may read, build, run and change DIAMOND for yourself.
- You may copy parts of its code into a different mod of your own. Those parts are then under the GNU GPL v3.
- You may not release DIAMOND, a build of it or a renamed or repackaged version of it, on Nexus Mods or any other mod site, mod list, collection or pack, without the author's explicit permission.
- You may not bundle it into your own mod, mod list or pack without that permission. Name it as a requirement and link to this repository.

The author has given that permission to Cylon.

The license text decides; this summary does not replace it. The libraries DIAMOND is built with keep their own licenses.
