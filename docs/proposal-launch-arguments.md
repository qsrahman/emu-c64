# Proposal: launch arguments for the macOS app

Status: **implemented** (see [launch-arguments.md](launch-arguments.md)). A standalone task outside the phases of `PLAN.md` (decided 2026-12-27).

Deviation from §3.1: whether a value is still the run's or now the user's is decided by comparing
the saved value with the one the run had before the change, not with the override.

## 1. Problem

The app cannot be told what to do at launch. Today a user can only open a file from Finder
(`.onOpenURL`) or from the menus, and the headless tools in `tests/external/` (`c64_frame`,
`c64_play`, …) each parse their own ad-hoc arguments. Wanted: start the app from a terminal or
script with a program, a machine setup and a few overrides, without editing `config.json`.

Success is observable:

```bash
EmuC64.app/Contents/MacOS/EmuC64 --ntsc --sid-model 8580 game.prg
```

starts an NTSC machine with a 8580 SID, loads and runs `game.prg` as File > Open would, and leaves
`config.json` byte-for-byte unchanged.

## 2. Findings from VICE (see the study)

VICE keeps a runtime registry of options, each bound either to a named *resource* or to a function.
The config file, GUI and command line all write the same resource store, so precedence is
defaults → config file → command line.

| Take | Leave |
|---|---|
| One settings model shared by config file and command line | Prefix abbreviation (`-kern` matches `-kernal`): adding an option later can break scripts |
| Precedence defaults < config < command line | Rewriting `argv` in place; the `--x` → `-x` shifting kludge |
| Attach/autostart deferred until the machine exists | Early pre-parse duplicating options that also sit in the real table |
| Log a reconstructed command line | Value always taken from the next argument (no `--opt=value`) |
| `-help`/`-version` handled before any initialisation | `+opt` as the "off" form; `--no-opt` is clearer |

## 3. Design

### 3.1 Layering

```
CommandLine.arguments ──► LaunchArguments.parse([String])   pure Swift, no I/O, XCTest-able
                              │  returns LaunchRequest or [diagnostics]
                              ▼
        LaunchRequest { overrides: Configuration, startup: [StartupAction] }
                              │
   AppModel startup:  config.json ──merge──► overrides   (in memory only, never saved)
                              │
                              ▼  after the machine is created
              StartupAction ──► existing AppModel.openFile / insertDisks / loadStateFile
```

- **No C changes.** The core never sees `argv` (`AGENTS.md` §1: no host/path logic in C).
- `Configuration` already has all-optional fields, so the overrides are just a second, sparse
  `Configuration` laid over the loaded one. No new settings model.
- Startup actions use the existing open paths, so machine mutation still goes through
  `EmulatorController` and its worker. The parser never touches the controller.
- Overrides are **session-only**: the `ConfigurationStore` save path must write the file's own
  values, not the merged ones. This needs a test (a launch override must not leak into
  `config.json` when the user later changes an unrelated setting).

### 3.2 Grammar

- Long options only: `--name value` and `--name=value`. Exact names; no abbreviation.
- Booleans: `--drive` / `--no-drive`.
- At most one positional argument, a file to open. `--` ends options.
- Unknown option, missing value, bad value, second positional, repeated single-valued option →
  diagnostic naming the argument.
- **Ignore macOS's own arguments**: `-NS*`, `-Apple*` (e.g. `-NSDocumentRevisionsDebugMode YES`,
  `-AppleLanguages (en)`) and `-psn_*` are injected by Xcode and the system. Strip them (including
  their value) before parsing, or the app would reject its own launch from Xcode. VICE has no such
  problem; this is macOS-specific.
- `--help`, `--version`: handled before the SwiftUI scene is built, print to stdout, `exit(0)`.

### 3.3 v1 options

Only options that map to something that already exists.

| Option | Maps to |
|---|---|
| `FILE` (positional) | `AppModel.openFile` (PRG, P00, D64, T64, state file; by extension, as today) |
| `--no-run` | `OpenMode` "load without running" |
| `--disk FILE` | `insertDisks` (needs the drive; diagnostic if the drive ROM is unusable) |
| `--state FILE` | `loadStateFile` |
| `--pal` / `--ntsc` | `machine.videoStandard` |
| `--sid-model 6581\|8580` | `machine.sidModel` |
| `--drive` / `--no-drive` | `machine.drive` |
| `--rom-dir DIR`, `--basic/--kernal/--chargen/--drive-rom FILE` | `paths.*` (same rules as `docs/roms.md`: relative paths resolve against the ROM root) |
| `--mute` | `audio.muted` |
| `--help`, `--version` | print and exit |

Not in v1: an alternate data directory (use `EMU_C64_HOME`, which exists), `--config FILE`,
cycle limits, `--exit-after` (use `c64_frame` for headless runs), network/remote control.

### 3.4 Errors

**Decided (2026-12-27):** write diagnostics to stderr, show one alert listing them, and start normally with the
config unchanged and no startup actions. Rationale: a GUI app that exits silently on a typo is
worse than one that opens and says why. Exit-with-status is only used for `--help`/`--version`.

### 3.5 Logging

After parsing, log the effective launch request in the app log (`logs/`) as one reconstructed line,
the one idea from VICE's `cmdline_log_active` that pays for itself in bug reports.

### 3.6 What launch arguments cannot do

- **An already-running instance never sees them.** `open -a EmuC64 --args …` only delivers
  arguments on a fresh launch. Handing a file to a running app stays the job of `.onOpenURL`
  (`open -a EmuC64 game.prg`). No URL scheme is proposed.
- Relative paths resolve against the process's working directory, which is the shell's when run
  from the binary but `/` under `open`. Resolve once at parse time with the launch directory and
  document it.
- The app is not sandboxed (`docs/development.md`), so arbitrary paths are readable. If that ever
  changes, this proposal needs security-scoped access.

## 4. Headless tools and the wxWidgets frontend

- `c64_frame`, `c64_play`, `c64_soak` etc. already provide `--cycles`, `--expect`, `--ntsc`,
  scripted input and BMP/WAV capture. They are test tools, not the app; leave them alone. A later
  cleanup could align their option *names* with §3.3 (`--ntsc`, `--prg` vs. positional) but is out
  of scope here.
- The planned wx frontend (`SPECS.md` §33, C++17) cannot share this Swift parser. Share the
  **grammar and option names** by documenting them (`docs/launch-arguments.md`), not code.

## 5. Tests (written first)

XCTest, table-driven, in `macos/EmuC64Tests`:

- grammar: `--opt value`, `--opt=value`, `--`, boolean pairs, one positional, empty value;
- errors: unknown, missing value, bad value, extra positional, duplicates, abbreviation rejected;
- macOS arguments (`-NSDocumentRevisionsDebugMode YES`, `-psn_0_123`) ignored with their values;
- overlay: override beats config, absent override keeps config, overrides never reach the saved file;
- startup action ordering: file opened only after the machine exists; `--no-run` selects load-only.

Manual check: the command in §1, from Terminal and from Xcode's scheme arguments.

## 6. Work estimate and files

New: `macos/EmuC64/Services/LaunchArguments.swift`, `macos/EmuC64Tests/LaunchArgumentsTests.swift`,
`docs/launch-arguments.md`. Touched: `EmuC64App.swift` (parse, `--help`/`--version`),
`AppModel.swift` (apply overlay and startup actions), `ConfigurationStore.swift` (save without
overrides), `SPECS.md`/`PLAN.md`/`PROMPTS.md` (phase entry), `docs/release-notes.md`.

## 7. Decisions needed

1. ~~Error policy~~ Decided: alert and continue (§3.4).
2. ~~Phase~~ Decided: standalone task outside the phases. `PLAN.md` gets no phase entry; `SPECS.md` and `PROMPTS.md` are updated only where behavior is described.
3. ~~Option set~~ Decided: the v1 set in §3.3 stays as written.
