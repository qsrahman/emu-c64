# Launch arguments

The app can be started from a terminal with settings and a file for that run:

```bash
"/Applications/Emu C64.app/Contents/MacOS/Emu C64" --ntsc --sid-model 8580 game.prg
```

Arguments apply to this run only. `config.json` is never changed by them: a setting changed in the
app during the run is saved, the others keep the file's value.

## Grammar

- Long options only: `--name value` or `--name=value`. Names are exact; there are no abbreviations.
  A value is whatever follows, even if it starts with `--`.
- Switches have an off form: `--drive` and `--no-drive`.
- At most one file. `--` ends the options.
- Relative paths are taken from the directory the app was started in. Under `open` that is `/`, so
  give absolute paths there.
- Arguments that macOS and Xcode add (`-NS…`, `-Apple…`, `-psn_…`) are ignored.
- Mistakes (unknown option, missing or bad value, repeats, conflicts) are written to stderr and
  shown in one alert. The app then starts without any of the arguments.

## Options

| Option | Effect |
|---|---|
| `FILE` | PRG, P00, D64, T64 or save state, opened as File > Open does |
| `--no-run` | with a file: load a program without running it; a disk is only mounted |
| `--disk FILE` | put a D64 in the drive (may be repeated; the first goes in). Turns the drive on |
| `--state FILE` | load a save state. Not with a file or `--disk` |
| `--labels FILE` | names for the debugger (VICE `al` lines or `name = $addr`), for this run only: the file is not remembered, and the one chosen with Load Labels… comes back next time |
| `--pal`, `--ntsc` | video standard |
| `--sid-model 6581\|8580` | SID model |
| `--drive`, `--no-drive` | connect the 1541, or not |
| `--rom-dir DIR` | the ROM folder |
| `--basic`, `--kernal`, `--chargen`, `--drive-rom FILE` | one ROM image |
| `--mute` | start muted |
| `--help`, `--version` | print and exit |

`--labels`, then `--disk`, then `--state` or the file, are done once the window is up. A file that cannot be opened
is reported in the window like any other failed open.

## Limits

- The app turns off AppKit's own handling of a file on the command line
  (`NSTreatUnknownArgumentsAsOpen`), because with it the window does not appear when the app is
  started in the background, as from a script. The file is opened from the arguments instead.
- With a file, `--disk`, `--state` or `--labels`, the app brings itself to the front. Started in the
  background (from an editor's task, say) macOS would otherwise leave the window behind it.
- A running app does not see the arguments of a second launch. To hand it a file, use
  `open -a "Emu C64" game.prg`.
- The data directory is chosen with `EMU_C64_HOME` ([roms.md](roms.md)), not an option.
- The headless test tools in `tests/external/` have their own arguments
  ([development.md](development.md)).
- The wxWidgets frontend (`SPECS.md` §33) is expected to follow these names, not share the code.
