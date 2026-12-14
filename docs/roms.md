# Firmware ROMs

The Commodore firmware is copyrighted. Emu C64 does not include, download or generate it. Supply
your own images, and use only ones you are legally entitled to use.

## Data directory

`~/Library/Application Support/emu-c64/`, resolved through Foundation. The app is not sandboxed
([development.md](development.md)), so this is the real path, not a container.

`EMU_C64_HOME` replaces it when it is a non-empty absolute path that can be created and written.
`roms/` alone may be read-only, to protect your firmware.
Otherwise the app shows why it was ignored and uses the default. `~` is not expanded. An app
opened from Finder does not see variables set in your shell.

On launch the app creates `roms/c64/`, `roms/drive1541/`, `media/`, `states/`, `screenshots/`,
`logs/`, `roms/README.txt` and `config.json`, never overwriting a file and never creating a ROM.

## Expected files

| File under the ROM root | Role | Size |
|---|---|---|
| `c64/basic.rom` | BASIC | 8 KiB |
| `c64/kernal.rom` | KERNAL | 8 KiB |
| `c64/chargen.rom` | Character generator | 4 KiB |
| `drive1541/1541.rom` | 1541 firmware, only for full drive emulation | per drive ROM profile |

## Using other locations

In `config.json`:

```json
{
  "schema_version": 1,
  "paths": {
    "rom_directory": "roms",
    "basic_rom": "c64/basic.rom",
    "kernal_rom": "c64/kernal.rom",
    "chargen_rom": "c64/chargen.rom",
    "drive1541_rom": "drive1541/1541.rom"
  }
}
```

- An empty or missing value means the default.
- A relative `rom_directory` is under the data directory; a relative ROM file is under the ROM
  root. Absolute paths are used as written. Nothing is resolved against the working directory.
- `~` is not expanded. A path starting with it is reported.
- A file that cannot be read or parsed, or has another `schema_version`, is reported and left as
  it is. That includes a symlink whose target is missing.

## Not implemented yet

Loading, size checks, fingerprints and the Firmware Manager arrive in Phase 2.
