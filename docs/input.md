# Keyboard and joystick

Click the display, or just open the window, and type. Keys pressed with ⌘ go to the menus, not the
C64. Everything held is released when the window or the app loses focus.

Each change to the held keys lasts at least 20,000 cycles (about 20 ms) on the emulated machine, so
that a quick tap is not lost between two of the KERNAL's keyboard scans. Joysticks are not delayed.
Keys typed while BASIC is still starting are discarded, as on a real C64.

## Keyboard mapping

**Symbolic** (the default) types the character on your key: Shift+' gives `"`, even though a C64 has
`"` on Shift+2. Upper-case letters are shifted letters, which show as graphics in the C64's default
upper-case mode, as on the real machine.

**Positional** puts keys where a C64 has them, for US ANSI layouts.

In both:

| Mac | C64 |
|---|---|
| Control | CTRL |
| Option | Commodore |
| Esc | RUN/STOP |
| Page Up or F9 (fn may be needed) | RESTORE |
| Delete / Forward Delete | DEL / INST |
| Home / End | HOME / CLR |
| Arrows | Cursor keys (left and up add SHIFT) |
| F1 to F8 | F1 to F8 (even numbers add SHIFT) |
| `\` or `£` | £ |
| `^` / `_` or `` ` `` | ↑ / ← |

**Machine > Show Keyboard** (⇧⌘K) has every key on screen; SHIFT, CTRL and Commodore stay down until
clicked again. **Machine > Type Clipboard Text** (⇧⌘V) types pasted text through the KERNAL's
keyboard buffer, so it works with BASIC and programs that read the keyboard through the KERNAL.

## Joysticks

Each control port takes nothing, the keyboard (arrows and Space) or a game controller, set in
**Settings > Input**; ⇧⌘J swaps the ports. While the keyboard is a joystick, those five keys do not
type. By default port 2 is a game controller, which most games use. With both ports set to game
controllers, the first controller connected is port 2.

On a controller, the d-pad and left stick steer; A, X and the right trigger fire; B fires too, or
pushes up if "Button B pushes up" is on. The stick's dead zone is adjustable.

With **Autofire while fire is held** on, holding fire presses and releases it 1 to 25 times a second,
on either port and whether it comes from the keyboard or a controller. The shots are timed in
emulated cycles, so they keep step with the game under pause and warp. Only what the machine
receives changes.

## Settings

The `input` object of `config.json`:

```json
{
  "keyboard_profile": "symbolic",
  "joystick_port_1": "none",
  "joystick_port_2": "game-controller",
  "dead_zone": 0.35,
  "jump_button": false,
  "autofire": false,
  "autofire_rate": 10
}
```

Port values are `none`, `keyboard` and `game-controller`.

As on a real C64, a joystick shares lines with the keyboard matrix: pressing fire or a direction
while keys are held can type something else. Port 1 also types on its own.

## Not supported

Paddles, mice, light pens, configurable key-by-key mappings and remapping controller buttons.
