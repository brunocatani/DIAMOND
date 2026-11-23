# Configuration (major 2)

Header: `include/DIAMOND/Configuration.h`. DIAMOND's options: the ammo pouch,
its pickup area, feedback and indicator, the magazine counter and what DIAMOND
shows on ROCK's weapon counter.

Interface `Configuration`, major 2, minor 0. Major 1 (the `DIAMOND.ini` page and
its `DIAMONDAPI_ReloadSettingsV1` export) is retired and refused.

## Discovery

`DIAMOND.dll` exports `DIAMOND_GetConfiguration` (`kQueryExport`), a `Query`:

```cpp
const Api* DIAMOND_GetConfiguration(std::uint32_t major, std::uint32_t minimumMinor, std::uint32_t tableSize);
```

It returns the process-lifetime table for major 2 with `minor >= minimumMinor`
and `tableSize >= sizeof(Api)`, and null for anything else, logging the refused
version.

## Options

`kSettings` lists every option in file order; `kSettings[n].id` is
`Setting(n)`. Each entry names its TOML table and key, the configurator's
category and label, its help, its `Type` and default:

| Type | Value | In the file |
| --- | --- | --- |
| `Toggle` | 0 or 1 | `true` or `false` |
| `Number` | `minimum` to `maximum`, moved by `step` | a number |
| `Choice` | the index of one of `choiceCount` names in `choices` | the name, as a string |

`find(table, key)` looks an option up; `metadata(id)` returns it by id.

## Calls

- `snapshot(result)`: any thread, no file access. Copies `values[Setting]` and
  a `revision` that advances with every change. `NotReady` before DIAMOND has
  read its file; set `result->size` first.
- `setValue(id, value, error, capacity)`: any thread except DIAMOND's frame
  callback. Writes `DIAMOND.toml` (keeping the player's `#` notes) and the game
  applies the change on its next frame. `InvalidArgument` for an unknown id or a
  value outside the option's range (a fractional value for a toggle or choice);
  `IoError` with a message in `error` when the file cannot be written.

## The file

`Documents\My Games\Fallout4VR\Mods_Config\DIAMOND\DIAMOND.toml`, organized by
RPS Framework's settings store: every option once, under its category, with its
help above it. DIAMOND creates it at startup with every missing option at its
default and carries a `DIAMOND.ini` of earlier versions over once. Hand edits
apply at the next start.
