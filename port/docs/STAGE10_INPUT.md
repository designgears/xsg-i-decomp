# Stage 10: keyboard and gamepad play, window options

> **Settings (2026-11-07):** the port no longer reads `XSG_*` environment variables. Every
> `XSG_FOO=v` in this document is now `[section] key = v` in settings.ini (the mapping is the
> "replaces" column of [MENU.md, settings.ini reference](MENU.md#settingsini-reference)); run
> with `XSG_CONFIG=<file> port/build/xsg`. Samples: [examples/](examples/).

Real input without a 32-bit SDL. Only the 64-bit SDL3 exists (STAGE8_INPUT.md §2), and the
64-bit renderer process `xsg-gpu` already owns the SDL3 window, so input is read there and
handed to the game through the shared memory it already maps (STAGE9_GPU.md).

## 1. Design

```
SDL3 events (window keyboard, gamepads with hotplug, or synthetic test events)
  -> xsg-gpu port/gpu/xsg_input.cpp: pad state kept from events only
  -> once per game vblank (GPU_MSG_VSYNC): GpuPad in the shm header page (offset 1024)
  -> game port/runtime/gpu_client.cpp xsg_gpu_pad_read() (seqlock read)
  -> port/runtime/sdk.c scePadRead(port 0): DS2 report, OR'ed with the XSG_PAD script
```

* `GpuPad` (port/runtime/gpu_ipc.h, protocol version 2): `buttons` (SCE_PAD mask, active
  high), `stick[4]` in DS2 byte order (right x, right y, left x, left y; 0x80 = centre,
  0 = up/left), `press[12]` (DS2 pressure order R L U D △ ○ ✕ □ L1 R1 L2 R2), `active`,
  `gamepads`, `updates`, `downs[16]` (bytes). Only 32-bit fields and bytes, so the i386 and x86-64 layouts agree. The
  writer bumps `seq` to odd, writes, then to even; the reader retries on odd/changed `seq`.
* State comes from SDL events only (key down/up, gamepad button/axis), never from
  `SDL_GetKeyboardState`, so injected events follow exactly the real path. Key state is
  cleared on focus loss (no stuck keys after alt-tab).
* Several gamepads are OR'ed (buttons) or the largest deflection wins (axes).
  `SDL_EVENT_GAMEPAD_ADDED/REMOVED` open and close them (hotplug); what a pad that went held goes with it.
* **A pad pulled** (2026-12-26): when the gamepad played with goes (the one used last, or either one with two players),
  the game pauses (the system screen, `[gamepad] pause_on_disconnect`, on by default as in most PC games) and says
  why; with the setting off, or a menu already open, it only says so. Plugged in again, it plays on at once. The pads
  keep their places in the order they came (`g_slots`): the second player's stays the second player's while the
  first one's is away and when it comes back (it used to become the first player's, as the pad connected last).
  Pulled while the Controls page waits for a button (2026-12-26), the wait ends and nothing is bound: before, what
  was held of a combination when it went became the binding (`BindPadCancel`, from `PadLost`).
* The state is published after the event pump of each vsync, so input reaches the game's
  next `scePadRead`. Latency is one vblank plus however far the game runs ahead of the
  renderer in the ring (normally under a frame).
* **Short presses** (2026-12-25): a tap of a key or a pad button is 2 to 4 frames, and under a stalled
  picture its press and release come in the same look; as a level only, it was often never seen (the
  publish or the game's read fell before the press and after the release). So xsg-gpu also counts the
  presses of each button (`GpuPad.downs`, per SCE_PAD bit; `HudBack.doing_downs` for the A.G.W.S. keys,
  `downs2` for the second player), counted at the event, and the game's read turns them back into a
  level (`port/runtime/xsg_taps.h`): each press is down for one read at least, two between the same
  reads are down, up, down, a held button is exactly as long as it is held. At most two are kept, so
  presses while the game stood still are not played back. The menus take the pad once a frame
  (`MenuPad`): a button that came and went since the last one is down for that frame. Keys, clicks and
  the wheel reach the menus as events and the game's mouse as counters already.
* **A press just after a menu** (2026-12-26): a pad button held as a native menu closes (the press that closed it) is
  not the game's until it is let go (`PadState.stale`); one pressed after the close is, at once (it used to wait until
  every button was up). A key held through a menu stays up for the game until pressed again. The game itself kept
  START, TRIANGLE and CROSS unseen for 16 to 32 frames after the menu, a shop or the pause (`gameLoopCG.status`), and
  START and TRIANGLE also in the fade after a load or a room change (25 to 62 frames): now such a press ends that wait,
  and one in the fade is kept for up to 64 frames (src/main/game.c `WaitFirst`, `GameModeCfMain`, `GameModePause`).
  START 0, 1, 2 or 5 frames after "Load this save?" (or after cancelling it) paused in each of 33 tries by keys and by pad
  (`.work/tools/hours/loadstart.py`), where it was lost in 10 to 12 of 12 before. A load from the PC menu goes through
  the pad's soft reset (L1 + R1 + SELECT, then START; pcmenu/pm_system.c): that START is not kept, or it paused the game
  just after the load, which then stood still until START (seen in 2 of 12 loads in cf0670, none of 12 since:
  `.work/tools/hours/ldiag.py`).
* **Merge with `XSG_PAD`**: buttons are OR'ed with the script. Pressure bytes come from the
  live pad, and are 0xff for scripted buttons. `XSG_PAD_LIVE=0` ignores live input (a pure
  scripted run on a desktop). `XSG_PAD_STICK=FROM-TO:LX,LY[:RX,RY],...` scripts the analog
  sticks (vblank range, bytes 0..255) and replaces the live sticks while an entry is active.
* **Headless / soft GS / no window**: xsg-gpu never sets `active`, so the game builds the
  neutral pad (no buttons, sticks 0x80, pressures 0) it always did. With `XSG_GS=soft`
  there is no xsg-gpu and no live input at all. Live input therefore needs `XSG_GS=gpu`
  (or `both`) with a window.

## 2. Default controls

| DualShock 2 | what for | gamepad (SDL3 standard layout, by position) | keyboard |
|---|---|---|---|
| ○ CIRCLE | confirm, talk, go on | south (A on Xbox, ✕ on PS); Nintendo: east, A | Space, Enter, keypad Enter |
| ✕ CROSS | cancel | east (B / ○); Nintendo: south, B | X, Backspace |
| □ SQUARE | shoot, attack | west (X / □) | R |
| △ TRIANGLE | the menu, attack, held: skip a scene | north (Y / △) | F, I |
| L1 / R1 | previous / next | left / right shoulder | Q / E |
| L2 / R2 | R2 held: walk slowly | left / right trigger (analog pressure) | Z / left Shift, C |
| L3 / R3 | L3: the help in Xenocard, for SELECT | left / right stick click | 1 / 3 |
| SELECT | the help in Xenocard | back (opens the system screen) | V |
| START | the game's pause (in the field CROSS ends it too: src/main/game.c `GameModePause`) | start | P |
| d-pad | move | d-pad | W A S D, arrows |
| left stick | move | left stick (dead zone 8000/32768) | (none; bind `LS_*`) |
| right stick | | right stick | keypad 8 / 5 / 4 / 6 |

The PS2 game (US release too) confirms with CIRCLE and cancels with CROSS. `[gamepad] confirm = pc` (default) puts
CIRCLE on the button that confirms on a PC, `ps2` leaves each button where the PS2 pad had it. The native menus follow
the same buttons. `[gamepad] layout` (auto: what SDL says the pad is) picks names, pictures and Nintendo's order.
Entries in `[gamepad]` and `[keyboard]` win over all of this.

Esc, F1, Tab, F5, F9, F10, F11 and F12 are the port's own keys (MENU.md).

**Prompts** follow the device used last and the bindings (`xsginput::UsingPad`, `KeyFor`, `PadButtonFor`). A key, a click
or the mouse moved (menu.cpp `Event`) ends the pad's prompts at once; the camp menu's tabs keep the room of a pad's
shoulder picture, so they don't move when the device changes.

**Vibration.** The game's `scePadSetActDirect` writes the motors to `GpuPad.rumble`; xsg-gpu passes them to
`SDL_RumbleGamepad` on the pad in use, scaled by `[gamepad] rumble`, the large motor also by `rumble_heavy` and the
small one by `rumble_light` (Settings, Accessibility). The PS2's own switch, kept in the save, is not
looked at.
The motors also stop when the game stands still for 300 ms (it writes them with every pad read and bumps
`GpuPad.rumble_beat`; a stall or a hang used to keep the last rumble going, as xsg-gpu gives a held one again every
few frames), when the window goes to the background and the pad does not play there (`[gamepad] background`), while a
native menu is open, and when xsg-gpu ends (`xsginput::Quit` in `SaveAndEnd`: a pad SDL drives through HIDAPI keeps its
last rumble otherwise; an evdev pad's effect goes with its file). A crash of xsg-gpu itself leaves a HIDAPI pad as it
was: SDL sends Sony pads and the Deck no time limit for a rumble, and an Xbox pad by Bluetooth one of 2.55 s repeated 235
times, only Nintendo pads stop by themselves (SDL refreshes them every 50 ms). So a pad is told to stop when xsg-gpu
opens it (2026-12-26): the game starts a new xsg-gpu after a crash, and the leftover rumble ends about half a second
after the crash (a 1-of-65535 rumble first, as SDL sends a stop only to a pad it thinks rumbles). If the game ends
with it (SIGKILL of xsg-gpu, or three crashes), the pad rumbles on until the next start or until another program
drives it. A rumble that ends by itself while the game lives (renewed every so often) would need a time in the pad's
packet: DualShock 4, DualSense and Deck packets have none, and SDL sets the Xbox one itself (its effect call is
unsupported there), so there is no cheap way (2026-12-26).

## 3. Bindings: `[keyboard]`, `[keyboard_agws]`, `[gamepad]` in settings.ini

The bindings are sections of settings.ini (MENU.md), written by Settings, Controls (`xsginput::SaveBinds`) as the
difference from the defaults and read by `MakeMaps`. An old `~/.config/xsg/input.ini` is read once, when there is no
settings.ini yet, and carried into it (`cfg.cpp`). Entries add to or override the defaults; `NONE` unbinds.
Every hint on screen that names a game button (`PromptPs2`, and the button marks inside texts) shows the key or button
bound to it now. The native menus follow the bindings too, beside keys of their own that never move (Enter, Esc, the arrows,
Page Up / Down, Tab: MENU.md, Keys); F1, F5, F9, F10 and F11 are fixed, and so is the pad's system screen (Guide, View).
The port's own controls are bindings too (below). The camera's `RS_*` targets have rows of their own in Settings.
Targets: `CROSS` (`X`), `CIRCLE` (`O`), `SQUARE`, `TRIANGLE`, `L1 R1 L2 R2 L3 R3`, `START`,
`SELECT`, `UP DOWN LEFT RIGHT`, `LS_UP LS_DOWN LS_LEFT LS_RIGHT`, `RS_UP ...` (push a
stick to its edge), joined with `+` for several.

```ini
[keyboard]
# SDL scancode names (SDL_GetScancodeFromName): A, Return, Left Shift, Keypad 8, ...
Space = CROSS
Escape = NONE
Left Shift = LS_UP
H = CIRCLE+SQUARE

[gamepad]
# SDL gamepad button names: south east west north back start guide leftstick rightstick
# leftshoulder rightshoulder dpup dpdown dpleft dpright misc1 ...; axes lefttrigger,
# righttrigger
west = TRIANGLE
north = SQUARE
lefttrigger = L2
deadzone = 8000          # stick dead zone, 0..32767
trigger_threshold = 8000 # trigger travel that counts as a press

[video]
aspect = 4:3            # 4:3 (default), 16:9, stretch
scale_mode = fit        # fit (default) or integer
filter = linear         # linear (default) or nearest
present = mailbox       # mailbox (default), fifo, immediate, auto
fullscreen = 0
```

Unknown names are logged (`[xsg-gpu] input: ...`) and skipped.

**Combinations.** A key name joined to another with ` + ` (`Left Ctrl + S = START`), a button with `+`
(`leftshoulder+south = TRIANGLE`), makes a combination: it acts while all of it is held, and wins over its parts. A key
or button that is part of one waits 60 ms (`kGrace`) before it acts alone, and the parts of a held combination do
nothing else until they are let go. The capture in Settings binds what was held when the first of it is let go.

**The port's own controls** are targets of the same kind, in sections of their own, so that one button can be both the
game's and theirs: `[keyboard_actions]` and `[gamepad_actions]`, targets `FAST_FORWARD GOAL QUICK_HEAL LARGE_MAP
PHOTO_MODE PAUSE_MENU SCREENSHOT NEXT_PROFILE MINIMAP` (`xsginput::kAct`). Defaults: Tab, J, H, M, `[display] photo_key`
(F8), Esc and F12, and none for the next profile and the minimap (on or off); a default key that `[keyboard]` gives to the game and the actions section
does not name stays the game's (P = START). On the pad the old settings make the defaults: `[game] turbo_button`
(the touchpad, the back paddles, Share / Capture except on Windows, with the game's bit taken away), `log_button`,
`heal_button`, `[display] map_button` (L3) and `photo_button` (R3, or `l3+r3` as a combination); one action per button,
fast-forward first, then the goal, heal, map and photo. While an action can do something (the map and the heal while
you explore, photo mode where it opens) its button does only that; otherwise the game gets it, so L3 stays auto battle
in fights.
**View's shortcuts** (every pad, 2026-12-26): View held and the d-pad: ↑ the current goal, ↓ the quick heal, ← the
quicksave (`QUICK_SAVE`, also bindable to a key; F5 always saves), → fast-forward. They are default combinations
(`kViewShortcuts`), shown and changeable in Controls, Port controls; a player's own bindings in `[gamepad_actions]` stay,
and a default combination that `[gamepad]` gives to the game is the game's. In a combination with View only View waits
for the rest (`Parts`): the d-pad alone walks at once. View alone opens the system screen when it is let go, and not when
anything else was pressed while it was held (menu.cpp `PadFrame`), so View + ↑ shows the goal and nothing else. The game's
SELECT (Xenocard's help) still comes from View held alone. A hint (`hud_hint.cpp` kShort, pad only) shows them once, after
the other field hints, and is done when one of them is used. Seen on faked Xbox and DualSense pads
(`.work/tools/pads/game_test2.py view`): the d-pad walked 0.25 in its first 3 frames, View alone opened the system screen,
the four shortcuts did their work without it (the goal card, "Nobody needs healing.", quick.xsgsave written, fast-forward on
and off).

Where an action has several pad buttons, the Controls page and the hints show first one the pad played with has
(`xsginput::PadHas`, `ActPad`): the touchpad on a Sony pad, a paddle on the Deck, Share or Capture on an Xbox Series or
Switch pad; an Xbox 360 or One pad has none of them, so fast-forward has no pad button there unless one is bound. Back is
named by the make, and on a PlayStation pad by the model: Share on a DualShock 4, Create on a DualSense (`DualSense()`).

**Modes** (`[modes]`, one line per game button: `R2 = toggle`, `CIRCLE = turbo 10`): `toggle` latches a press until the
next one, `turbo N` repeats it N times a second while held. Fast-forward's mode is `[game] turbo_toggle`.

**Sticks and triggers:** `deadzone` (left), `deadzone_right` (a circle round the centre since 2026-12-26: past it both
axes go to the game as they are, so a push a little off straight ahead walks that way; per axis, as before, it was
rounded to straight), `sensitivity_left` / `_right` (50..200%, scaled after the
dead zone), `invert_lx ly rx ry`, `swap_sticks`, `trigger_threshold` (left) and `trigger_threshold_right`. The triggers'
pressure only goes to the game while they are bound to L2 and R2. Settings, Controls shows both sticks raw and as the
game gets them beside these rows.

**Which pad plays:** `[gamepad] device`: `all` (every pad, as before), `last` (the one used last), or a pad's GUID.
With two players every pad plays. `[gamepad] background = 1` keeps pad input while another window is active
(`SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS`), when `[game] unfocused` is not pause.

**Control profiles:** `[gamepad] profile` names the one in use (`Default` at first). The others are kept in
`[control_profiles]` as `N.name`, `N.<section>.<key>` (the binding sections and `[modes]`) and `N.set.<key>` (the stick,
trigger, vibration, confirm and mouse settings); switching swaps them with the live sections (`pcui/controls.cpp`).
NEXT_PROFILE goes to the next one while you play.

**Controllers without a layout** (2026-12-26, `pcui/pad_setup.cpp`): SDL knows most gamepads; a cheap DirectInput
pad it knows nothing of is only a joystick, and the game would not see it at all. Such joysticks are opened as well
(`RawOpen`); when one that looks like a gamepad (`LooksPad`: no wheel, flight stick, or mouse that calls itself a
joystick) presses a button, the game pauses and the page "Set up a controller" comes up for it. Turned down, it is not
offered again for that controller (`[gamepad_not_asked]`), but Settings, Controls still has it. It asks for each button in turn (faces, D-pad, bumpers, triggers, both sticks right and down,
the stick presses, View, Menu, Home), shows what it heard, and makes SDL's mapping of the answers: buttons, hat
directions, half axes (`+a2`), whole axes for triggers that rest at one end (`a5`, `a5~`). Skip, Back and Cancel work by
keyboard (arrows, Enter, Esc) and mouse; on the controller a button already given skips the one asked for. No gamepad
moves the menus while it is up. The layout goes to `[gamepad_mappings]` (`GUID = name,elements`), is given to SDL at
every start (`LoadLayouts`), and makes a gamepad of the joystick at once. Settings, Controls, "Set up a controller"
lists the controllers there are: one of them set up again, or given back SDL's own layout (at once when SDL had one).
A known controller whose buttons come out wrong can be set up the same way.

**Walking** follows the stick's direction exactly; the PS2 rounded it to 16 directions (`src/main/look_at_player.c`).
The speed was analog already. Ladders, doors and scripted walks do not go through this. `[debug] walk16 = 1` rounds
it again, to compare. Walked in the game (2026-12-26, `.work/tools/pads/walkx.py`, the agent's stick turned from the
world by the camera): ladder 0 of cf0860 from 2 m out at 0, ±15 and ±30 degrees, exact: on it in 18 frames each time;
rounded: ±15 degrees walked past it, ±30 took 21 frames. cf0830's ramp (18 degrees) up and down at 0, ±20, ±35 and
cf1059's doors at 0, ±20 and -35 degrees: the same both ways, nothing hangs (straight up the ramp she stops at the top in
both, against something there). No crates to push were found in the code (crates are shot).

**Ladders** (`src/main/get_ladder.c` `ladder_ends`, 2026-12-25): on the PS2 a ladder left at its top by a step to the
side (cf2540, cf0860 and most others) took only the stick to that side; up held there did nothing, and up and a little
to the side neither, which reads as a ceiling. Up (stick, D-pad, keys, the mouse) held at such a top for 0.4 s now steps
her off to the side with a floor, the same step and the same test as the game's own (an arrival strip 0.8 beside her,
its floor at most a metre under her); with floor on both sides, to the side the stick leans to, else the nearer. Down
held at a foot without a way off the ladder's end (cf2070's lower ladder) does the same. The room's own end is asked
first every frame (`HashigoTop`): a top that changes room, starts an event or shows a message stays as it is, and a
ladder with no floor beside its end keeps her on it. Left and right work as before.

**Stuck after a refused step** (`src/main/Undulate.c` `UnduCheck`, 2026-12-25): a step that found no floor left her with
no floor triangle, and the next one started from the triangle of the step before that. Where she no longer stood on it
(cf2210: off ladder 0 at its top, then up: it was the strip at the ladder's foot, 3.6 m below) every later step was
refused too, for good; the PS2's code does the same. Now the floor under her is looked up again after a refused step.

**Manual doors** (`src/main/init_map_door.c` `CheckDoorSwitch`, 2026-12-25): doors of type 4 (the Elsa's deck cf0521
and its gangway, the Proto Merkabah's cf3080 and cf3120, a Segment Address door once decoded) open only to CIRCLE, and
walking into one did nothing and said nothing. Walking into it by the pad, keys or the mouse (not a script's walk), facing
it as CIRCLE needs, for 12 game frames now opens it too; a bump does not. It is only another way into the game's own
test, after its distance check and for a door in standby, so a door a CIRCLE press would not open stays shut
(`look_at_player.c` notes the frame she last walked). Seen 2026-12-26 in cf3120 (`.work/tools/digreports/door2.py`, from
a save before cf3140 unlocks it): its west door, held by the story, stays shut against a push and against CIRCLE; its
other two open by a push. Walking past the east door along its wall, at full speed (1.39 m at the closest) and at 0.4
of it (about 28 frames within 1.5 m), does not open it: it is more than 60 degrees off her facing.

## 4. Window

| option | env | ini `[video]` | default |
|---|---|---|---|
| display aspect | `XSG_GPU_ASPECT=4:3\|16:9\|stretch` | `aspect` | 4:3, letter/pillarboxed |
| scaling | `XSG_GPU_SCALEMODE=fit\|integer` | `scale_mode` | fit. `integer` = largest whole multiple of the scanout height that fits, width from the aspect; falls back to fit below 1x |
| filter | `XSG_GPU_FILTER=linear\|nearest` | `filter` | linear |
| present mode | `XSG_GPU_PRESENT=mailbox\|fifo\|immediate\|auto` (`XSG_GPU_VSYNC=1` = fifo) | `present` | mailbox |
| fullscreen | `XSG_GPU_FULLSCREEN=1`, F11 | `fullscreen` | off (borderless desktop fullscreen) |
| initial size | `XSG_GPU_SCALE=N` | | 2 × 512×448 |

The window is resizable (minimum 320×240) and the swapchain follows pixel-size changes.
Env vars win over the ini.

**Frame pacing.** The renderer thread is the ring consumer, so it must not block on
presentation. Mailbox (default) never blocks: the game's own vblank timer (59.94 Hz, or
`XSG_FAST`) paces everything and xsg-gpu presents the latest frame; no tearing. `fifo`
blocks in `vkQueuePresent` on the display's refresh. That paces the ring consumer to the
display: if the display is slower than the game's vblank rate, the ring fills and the game
stalls on back-pressure, never dropping frames. Use it for a display at or above 60 Hz.
`immediate` tears.
Input is polled and published per game vblank in all modes.

## 5. Test hook: `XSG_GPU_INPUT_TEST`

No one can press keys in CI, so xsg-gpu can inject synthetic SDL events (`SDL_PushEvent`).
They go through the same event handler, state, and shared-memory publish as real input:

```
XSG_GPU_INPUT_TEST=FRAME:KIND:NAME[:VALUE]:HOLD,...
  KIND key     NAME = SDL scancode name (W, Return, Space...)
       button  NAME = SDL gamepad button (south, east, dpup...), on a virtual gamepad
       axis    NAME = leftx lefty rightx righty lefttrigger righttrigger, VALUE -32768..32767
       move    NAME = X/Y in window pixels: the pointer goes there
       click   the same, and the left button is held there for HOLD vblanks
       drag    NAME = X/Y, VALUE = DX/DY: the left button goes down at X/Y and the pointer
               moves DX/DY pixels evenly over HOLD vblanks, then the button comes up
       rdrag   the same with the right button
       wheel   NAME = X/Y, VALUE = notches (up is positive), HOLD 0
       pad     NAME = on: a gamepad of SDL's own is attached ("xsg test pad", no device and no
               rights needed, unseen by the rest of the machine); from then on button and axis
               go through it, so SDL's gamepad layer, the connect and the rumble are the real ones
               ("test pad rumble: heavy H light L" in the log), and the machine's own pads are not opened
       devices NAME = on: SDL's gamepad layer starts as with a window, with the machine's own pads and
               joysticks; only for a run whose /dev/input holds test devices alone (below)
  pressed at game vblank FRAME, released HOLD vblanks later
```

The test link (`pcui` `u input=SPEC`, the agent's `g.ui('input=...')`) takes the same list while the
game runs; its FRAMEs count from the next vblank. Photo mode was driven with it (`.work/tools/camera4/shot.py`,
actions `input=...`): the right drag, the wheel, both sticks and the triggers (2026-12-25, headless).
Through `pad`: the centring button and rumble per motor (`.work/tools/feel/vpad.py`), press to skip
(`.work/tools/feel/skip.py`).

**Real devices, no real pads** (`.work/tools/pads/`): `fakepad.so` (LD_PRELOAD) makes description files in
`/dev/input` look like evdev devices to SDL (names, ids, keys, axes and their ranges, force feedback; the presses come
through a FIFO, the rumble is logged), inside `bwrap` with an empty tmpfs on `/dev/input` and `/run/udev`, so nothing of
the machine's own devices is seen and nothing reaches the kernel (no uinput). `pads.py probe` runs SDL alone on 17
descriptions (Xbox 360, One and Series by USB and Bluetooth, DualShock 4, DualSense, Edge, Switch Pro, 8BitDo in both
modes, Steam Deck, Steam Input's virtual pad, a DragonRise and an unknown DirectInput pad); `game_test.py` runs the game
with them (`[debug] input_test = 1:devices:on:0`).

SDL's HIDAPI drivers (2026-12-26): `fakehid.inc` (in `fakepad.so`) makes `/dev/hidrawN` of description folders, with
each pad's own reports as SDL's drivers read and write them (DualShock 4 and DualSense by USB and Bluetooth with their
checksums, Switch Pro by USB and Bluetooth with its handshake and subcommands, the two Joy-Cons, the Deck, the Xbox
Series by Bluetooth), and `fakeudev.so` is the libudev SDL loads, listing only them (the hidraw node, its HID and USB
parents, a monitor for plugging). The evdev twin the kernel would add is there too. `hidpads.py probe` (also
`probe-fallback`, SDL without udev, as in a container; `probe-steam`): each found once as its HIDAPI gamepad, every
button, stick and trigger (and the touchpad, the Deck's four paddles), rumble on and off, pulled out and found again;
the Joy-Cons as one pad. Steam: with the environment Steam gives a game it drives the pad of
(`SDL_GAMECONTROLLER_IGNORE_DEVICES` with the real pad's ids, `SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD=1`),
SDL and the game see only Steam's virtual pad; without it only the real one (SDL hides the virtual one), and the hidden
pad is no joystick either, so it is never offered the setup page. `game_test2.py` runs the game with them: the pad
pulled in the field, a fight, a film, the save screen, a rebind and Xenocard's two-player match, the renderer killed
while the pad rumbles, the makes' names. Tests that read the game's pad need `[debug] agent_keys = 1`: without it the
test link's pad replaces the live one.

The hook also works headless: with `XSG_GPU_HEADLESS=1` and `XSG_GPU_INPUT_TEST` set,
xsg-gpu starts only SDL's event subsystem (no window, no real devices) to carry the
synthetic events. Without the hook, headless stays neutral.

A hold of 0 pushes the press and the release in the same vblank: a tap the renderer sees in one look
(`.work/tools/hours/taps.py` counts taps that way and of 1 to 3 vblanks at the game's reads and in a
menu's count, keys and pad, at the frame rates `original`, 60 and 120: all arrived once, two taps a
frame apart stayed two; before the counters, 10 of 20 one-vblank taps and none of the same-look ones).

`XSG_PAD_LOG=1` (game) logs each change of the live mask and sticks
(`[pad] vblank N: live 0x1000 sticks R 80,80 L 80,80`), and every 60 vblanks the player
actor's position (`GameLoopState[1]` + 0x10: `[pad] vblank N: player at x y z`).

### Verification

Field recipe, headless, `XSG_FAST=1`, two runs side by side:

```
XSG_GS=gpu XSG_AUDIO=0 XSG_MPEG=0 XSG_SKIP_EVENTS=1 XSG_GPU_HEADLESS=1 XSG_FAST=1 XSG_PAD_LOG=1 \
XSG_PAD='300:START,1100:START,1200:CROSS,1500:CIRCLE*400@60' XSG_SHOT=5500,6150,6950 \
XSG_GPU_INPUT_TEST='5600:key:W:500,6300:axis:leftx:30000:600' port/build-wt/xsg
```

| vblank | baseline (no hook) | with hook |
|---|---|---|
| 5520 | player at 0, 0, 0 | 0, 0, 0 |
| 5600 | | `live 0x1000` (W = UP) published in the same vblank |
| 5640–6000 | 0, 0, 0 | z 0 -> -2.51 -> -7.20 (walks forward, then stops at an obstacle) |
| 6100 | | `live 0x0000` (released) |
| 6300 | | `sticks L f5,80` (left stick right) |
| 6420–6780 | 0, 0, 0 | x 0 -> 5.13 -> 6.78 -> 7.20 |
| 6900 | | stick back to 80,80; the player stops |

Screenshots `port/docs/screenshots/stage10_walk_up_6150.png` (Shion walked away from the
camera; the minimap marker moved up) and `stage10_stick_right_6950.png` (facing right, moved
right). In the baseline she stands at the start with KOS-MOS and the guard in view.
The baseline also confirms the neutral headless pad.

Windowed (Wayland, RTX 5090), normal speed, with an ini remapping `Space = CROSS` and
`south = CIRCLE` and `aspect = stretch`: `button:south` -> `live 0x0020`, `dpleft` ->
`0x8000`, `axis:lefttrigger` -> `0x0001` (L2), `key:Space` -> `0x0040`, `axis:lefty
-32768` -> `L 80,00`, each in the vblank it was pushed. The unknown key in the ini was
logged and skipped.

With `XSG_FAST=1` the game can run up to about 90 vblanks ahead of the renderer in the
ring, and live input lags by that much. At normal speed the lag is 0–2 vblanks.

Not testable here: a physical gamepad (the evdev descriptions above come closest: SDL's own Linux driver, hotplug by
inotify, its mapping database) and F11 (`SDL_SetWindowFullscreen`).


## Mouse

The mouse is native: the game's menus and field read the pointer directly. See MOUSE.md.
