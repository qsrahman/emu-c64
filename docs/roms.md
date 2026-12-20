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
| `drive1541/1541.rom` | 1541 firmware, only for full drive emulation | 16384 bytes |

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

## Firmware Manager

**Settings (⌘,) > Firmware** shows each role's status, and behind its triangle the path, size and
SHA-256. It lets you choose a ROM folder or individual files. Choices are written to `paths` in
`config.json`; other keys are kept, and a file that cannot be read is never overwritten.

| Status | Meaning |
|---|---|
| Missing | No file at the path |
| Invalid | Not a regular file, or the wrong size. Power on is refused |
| Unrecognized | Right size; used |
| Valid | Matches a known fingerprint. None are listed yet, so nothing shows this |

Fingerprint names are added only when they can be verified against a trustworthy source.

Images are read when you power on, so a change takes effect at the next power on. BASIC, KERNAL and
the character ROM are required. The 1541 ROM (16 KiB) is needed only by the disk drive, which is off until you turn it on in Settings > Machine; with no ROM the drive cannot be turned on.

## First run

While a required ROM is missing, the app opens a setup screen. Drop the files on it: they are told
apart by size, and BASIC from KERNAL by the `CBMBASIC` text near its start. They are used where they
are, as overrides in `config.json`.

## Troubleshooting

- *"To power on, add your ROM files"*: Set Up Firmware opens; drop the files on it or put them in the
  ROM folder it names. Settings > Firmware shows the exact path of each and what is wrong with it.
- *"must be 8192 bytes"*: some dumps carry a two-byte load address, or pack BASIC and KERNAL into one
  16 KiB file. Supply each image on its own.
