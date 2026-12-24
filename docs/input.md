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

## Your own keys

**Settings > Input > Your own keys** sets any Mac key to press any C64 key, in both mappings: click
**Choose a Mac key**, press it, pick the C64 key and click **Add**. Shift on the Mac still shifts.
Modifier keys (Shift, Control, Option) and ⌘ combinations cannot be remapped, and while the keyboard
is a joystick its five keys stay the joystick.

## Joysticks

Each control port takes nothing, the keyboard (arrows and Space, or W, A, S, D and Space) or a game controller, set in
**Settings > Input**; ⇧⌘J swaps the ports. While the keyboard is a joystick, those five keys do not
type. By default port 2 is a game controller, which most games use. With both ports set to game
controllers, the first controller connected is port 2.

On a controller, the d-pad and left stick steer, and each button does what Settings > Input says:
none, fire, up, down, left or right. By default A, B, X and the right trigger fire and the others do
nothing. Set B to Up for games that jump with it. The stick's dead zone is adjustable. With the keyboard
joystick on W, A, S, D, the arrow keys type as cursor keys again.

With **Autofire while fire is held** on, holding fire presses and releases it 1 to 25 times a second,
on either port and whether it comes from the keyboard or a controller. The shots are timed in
emulated cycles, so they keep step with the game under pause and warp. Only what the machine
receives changes.

## Mouse and paddles

A control port can also take a **1351 mouse** or **paddles**, set in Settings > Input.

**1351 mouse.** Click the picture to capture the mouse: the pointer is hidden and stays put, and
its movement steers the C64's mouse. **Machine > Release Mouse** (⌃⌘G) gives it back; losing focus,
switching the app or taking the mouse off its port does too. The left button is the joystick's fire
line and the right button its up line, as on the real 1351 in proportional mode. Position is sent
modulo 64, one count for each two points the pointer moves. If both ports have a mouse, port 2 gets
it.

**Paddles.** The pointer over the picture is the paddles: across is the first paddle (the SID's
POTX) and up and down the second (POTY), each 0 to 255; the left button is the first paddle's fire
button and the right button the second's. "Reverse the paddles" turns both the other way; the
direction real paddles turn is not documented in the sources used here, so if a game steers
backwards, switch it.

A program that reads them has to cope with the KERNAL, which also uses CIA 1's port A: its keyboard
scan (stop it by clearing bit 0 of `$DC0E`) and its screen scroll routine (it writes `$DC00` to look
at the CTRL key) both change the port selection, so a BASIC test should print in one place with
`CHR$(19)` and select the port again before each reading.

Programs choose which port the SID reads with CIA 1's port A bits 7 and 6 (01 is port 1, 10 is port
2); with both or neither the value is 255. The settling time of the real POT lines is not modeled.

## Settings

The `input` object of `config.json`:

```json
{
  "keyboard_profile": "symbolic",
  "joystick_port_1": "none",
  "joystick_port_2": "game-controller",
  "dead_zone": 0.35,
  "keyboard_joystick": "arrows",
  "button_map": { "a": "fire", "b": "fire", "x": "fire", "y": "none" },
  "autofire": false,
  "autofire_rate": 10,
  "paddles_reversed": false,
  "key_map": [{ "mac_key": 48, "mac_name": "Tab", "c64_key": "run-stop" }]
}
```

`keyboard_joystick` is `arrows` or `wasd`. `button_map` names `a`, `b`, `x`, `y`, `left-shoulder`,
`right-shoulder`, `left-trigger` and `right-trigger`, each with `none`, `fire`, `up`, `down`, `left` or
`right`; a button left out does nothing. A file from before the map, with `"jump_button": true`, reads as B
pushing up. Port values are `none`, `keyboard`, `game-controller`, `mouse` and `paddles`.

To play with the keyboard, set `joystick_port_2` (or `_1`) to `keyboard`: the arrows (or WASD) and Space
then act as the joystick and are not typed. The file is read as written: a key that is spelt differently,
such as `port2`, is ignored and the port keeps its default.

As on a real C64, a joystick shares lines with the keyboard matrix: pressing fire or a direction
while keys are held can type something else. Port 1 also types on its own.

## Not supported

Light pens, saved sets of key mappings to switch between, and remapping the modifier keys.
