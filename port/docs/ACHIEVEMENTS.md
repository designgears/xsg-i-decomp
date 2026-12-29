# RetroAchievements

The game's set at retroachievements.org, unlocked while you play, in casual mode only. Off by default. The design and what the site
allows: `spec/achievements.md`. Built on 2026-12-25 against a local stand-in for the server; run with the real set (game 3155, 73 achievements)
and a real login on 2026-12-29 (Tests, below).

## Settings

| key | default | |
|---|---|---|
| `[achievements] enabled` | `0` | the client runs, logs in with the kept token, loads the set. Live: off stops it, on starts it |
| `[achievements] notices` | `1` | the notice at the top of the screen (unlocks, the set loaded, mastery). Errors show anyway |
| `[achievements] presence` | `1` | 0: the pings leave out the set's line on what the player is doing (`m=`) |
| `[achievements] host` | empty | another server, for tests: `http://127.0.0.1:PORT`. Then only that host is ever asked, and test rooms count |

The system screen has a section "Achievements": on/off, the account, **Log in** (name, then the password in a masked field), **Log out**, the set's
count, the two toggles. The Progress page gets a third view, "Achievements" (F / alt2 switches views), only while it is on: the list with badges,
points, the measured progress, the chosen one in full. Locked ones keep their name and description hidden until "Show everything".

Typing the name and password needs a keyboard (or the system's on-screen keyboard); the rest works with the gamepad and the mouse too.

## How it works

| part | where | what |
|---|---|---|
| `rc_client` (rcheevos v12.5.0, MIT) | game process, `port/runtime/achievements.c` | reads the game's memory, runs every vblank (fast-forward included), `rc_client_idle` while the game stands still |
| the address table | build, `port/scripts/link_xsg.py` `ram_table` (32-bit), `port/x32/link.cpp` (64-bit): the same rules in both | per unit `xsg_ramtab_<unit>`: PS2 address, size, the port's object, the name. Refusals in `port/build/ram_map.txt` |
| reading memory | `port/runtime/ach_map.c` | PS2 addresses to the port's places, the work list |
| unlocks not sent yet | `port/runtime/ach_unsent.c`, `ach_proof.c` | the signed file, the game's state that goes with each |
| network, badges | xsg-gpu, `port/gpu/pcui/ach_net.cpp` | libcurl (Linux: the system's `libcurl.so.4`, opened at run time; without it the game runs with no achievements), WinHTTP (Windows). The game process opens no connection |
| notice, settings, page | xsg-gpu, `port/gpu/pcui/ach_ui.cpp` | |
| shared block | `port/runtime/ach_shared.h`, at `XSG_GPU_ACH_OFF` (2 MB after the menu's block) | state (seqlock), commands, a notice ring, four request slots |

- **Casual only.** `rc_client_set_hardcore_enabled(client, 0)` right after creating it; unofficial and encore off. Leaderboards are never submitted
  (hardcore only).
- **No conditions and no game number in our code.** The set comes from the server; the game is found by the disc's hash.
- **The hash** is rcheevos' PS2 hash, made in `disc_hash`: the name of the program SYSTEM.CNF boots, then md5 over that name and the program
  (rhash's `md5.c`). The US disc: `SLUS_204.69`, `ec63a5dd23ee76bc5e270d5af5840a2b` (checked with `.work/tools/achievements/hash_check.py` straight
  from the ISO). The site knows it: game 3155.
- **Idle, never counting:** at the title (`xsg_in_game` 0), in the Theater, in test runs (`debug.room`, `jump`, `jump2`, `pos`, `scene_list`,
  `give_all`, `mix`, `skip_events`) unless `host` is `http://127.0.0.1` or `http://localhost`. From the title or the Theater into play the
  client is reset, or given the progress of the save just loaded.
- **Paused in a game the set is not for** (`idle_reason`): the set counts the original game, and these give what was not earned in it.

  | what | why | how long | the player sees |
  |---|---|---|---|
  | cheats (`xsg_cheats_used`: a switch while it is on; for good once a switch has acted or a cheat of the menu was used) | items, money, levels, one-hit fights | the whole game once marked: the mark is the save's (`PM_SAVEF_CHEATS`, also of a save made while a switch was on), and a game loaded from a marked save is marked | "Use cheats?" says so before the first one |
  | the randomizer (`xsg_mix_on`) | drops, finds and shops not the original's | the whole game: the seed is in the save | the randomizer's first row's help |
  | New Game+ (`pm_newgame_round() >= 2`) | levels, items, money and records from a finished game | the whole round: the round is in the save | the New Game+ switch's help |
  | difficulty Story or Easy | more damage, more experience, points and money | while it is set (a setting, not the save's); Original, Hard and Expert count | the two levels' help, here and on the new game's screen |

  As play turns into such a game (also when a save is loaded into it), one notice "Achievements paused" says which (even with
  notices off), and the count on the Achievements view and the system screen ends in "(paused: ...)". The client then only idles: no
  unlock, no measured progress, the save's progress kept as it was. The battle speed, the camera, the frame rate, the retry of a lost
  fight and the 64-bit game process (`port/x32`: compiled as i386, the same memory) change nothing the set reads and leave it counting.
- **Saves.** Each save writes the client's progress beside it (`<save>.rach`, `rc_client_serialize_progress`); loading puts it back when play
  starts (from the title, or when a load asked for during play is taken: `xsg_ach_progress_begin`), and a save without one resets it. The retry
  of a lost fight puts back what it was before the fight. Deleting and undeleting a save move its `.rach` along; renaming changes only the name
  inside the file, so the `.rach` stays where it is. A `.rach` is checked before rcheevos reads it (`runtime/ach_progress.c`: its parts, their
  sizes and its checksum, as rcheevos writes them), because rcheevos trusts the sizes in it and a damaged or edited one made it read past the
  file; one that fails starts the set's progress over, as a save without one does, and says so in the log.
- **The connection.** The game never waits for it: requests are slots in the shared block, answered whenever xsg-gpu has them. The player gets
  one notice ("No connection to RetroAchievements") per time achievements are switched on, however often the connection comes and goes; the
  rest is in "Last message". A login or a set that failed for the connection (no answer, 429, 5xx) is asked for again after 30 s, then less
  often, up to every 5 minutes (with the kept token; a typed password is not kept, so that login is typed again). rc_client sends an unlock
  made while the server is away again until it gets through; the Achievements view counts them ("1 unlock not sent yet").
- **Unlocks not sent yet** are kept over the game's end, in `achievements.unsent` beside `settings.ini` (`ach_unsent.c`): written at the unlock,
  taken out when the server has answered, sent at the next start before the set is loaded, with the time since the unlock. The file is text
  anyone can open, so two things guard it, and what fails either is thrown away, with a notice:
  - a signature over the whole file (HMAC-MD5, the key made from the login token, which is not in the file): any change by hand breaks it;
  - the game's state at the unlock (`ach_proof.c`): the values its conditions looked at in that frame and the hits counted until then. Before
    sending, the set is fetched and its conditions run over those values again; they have to come out true for that very achievement.

  Also thrown away: an unlock whose achievement was changed on the server in between, and all of them if the login token ran out and the
  game was closed before logging in anew. Logging out leaves the file; it is another player's or another server's to anyone else. An unlock
  needs the set, so a game started without a connection counts nothing until the set has been loaded.
- **Recordings.** `gpu_ipc.h` version 13 adds the 2 MB block after all the others. xsg-gpu also takes 12, mapping what the file mapping has,
  so `tools/agent/gpustream.py` recordings made with 12 still play (`Player(..., version=12)`), without achievements.
- **Off** (`enabled = 0`): xsg-gpu's network thread is not started (it starts once the client reports in, and ends when it is switched off).
- **Login.** The password goes into one request (`login2`) and is wiped from the shared block, from the request copy in xsg-gpu and from the
  question's field. Kept: name and token in `achievements.token` beside `settings.ini`, Linux `0600`, Windows encrypted for the Windows
  user with DPAPI (the raw blob of `name\ntoken\n`), one file for both Windows games. The 32-bit `xsg32.exe` calls DPAPI itself; the
  64-bit `xsg.exe` runs `achievements.c` built for Linux (X32.md, On Windows), without it, and sends the text (`xsg:protect`) or the
  file's blob (`xsg:unprotect`, in hex) through a slot to xsg-gpu, which is native and answers it with DPAPI instead of sending it on;
  the file is written, or the login starts, when the answer comes, and both copies of the text are wiped. A file in plain text (as
  `xsg.exe` kept it before) is taken once and written again encrypted, by either game. A file another Windows user encrypted cannot be
  opened: the login is asked for. Logging out deletes it; a token the server refuses is deleted too.
- **Which hosts.** Without `host`: only `https://retroachievements.org` and `https://media.retroachievements.org` on port 443. With it: only that
  scheme, host and port. Anything else is refused before a connection; redirects are not followed.
- **User-Agent:** `XenosagaRedux/<version> (Linux) rcheevos/12.5` (`Windows`, `macOS`), made in `ach_net.cpp` `Agent()` from the program's own
  version, for every request and badge; rcheevos' part comes from the game (`ach_shared.h` `clause`). Until RAdmin has registered the name, the
  site adds a note of 0 points to the set, "Warning: Unknown Emulator" (id 101000001). rc_client shows it once and sends nothing for it, so it is
  not kept as an unsent unlock either (`WARNING_ID`). Registering is a message on the site, the owner's to send.
- **When the client looks.** Once a vblank, and once more when the game has written a new scene's number (`xsg_ach_scene`, from `GameResourceLoad`).
  The set's story achievements want the new scene over the old map; a PS2 stays in that state for as long as the disc reads, the port for less
  than a vblank.
- **Badges** go into `~/.cache/xsg/achievements/` (Windows `%LOCALAPPDATA%/xsg/cache/achievements`), one file per address. They are
  PNGs and only PNGs are read (stb_image 2.26's JPEG reader goes past its tables on a damaged file); a copy that cannot be read, cut short or
  damaged, is removed and fetched again the next time it is wanted.
- **Without xsg-gpu** (`renderer.gs` not `gpu`) the client does not start; the settings say why.

## Memory: PS2 addresses in the port

`rc_client` asks `read_memory(address, n)` in PS2 addresses: 0..0x1FFFFFF RAM, 0x2000000..0x2003FFF the scratchpad. In the port the program's
variables are elsewhere, and the 32 MB also hold a dead copy of the PS2 program that would read as if it were right.

| PS2 address | read from |
|---|---|
| main program's range (below its table's end, about 0x99D910) | the table only. Not in it: refused |
| 0xA00000.., the active overlay's range | that overlay's table. Not in it: refused |
| a variable of an overlay that is not loaded | zeros until it is (refusing would switch the achievement off for good) |
| work memory above main's and the overlays' variables | the same address (the game's allocator hands out the PS2's places) |
| scratchpad | `PS2_SPR_BASE` |
| 0x1E5000..0x1F8000, the PS2's thread stacks | zeros, but for A.G.W.S. Battle's wins and round (0x1F4E00, `xsg_rg_info`) |
| 0xC008D0 while a chapter's save screen is up | 1 (`xsg_ach_chapter`) |
| below `xsg_ram_low`, outside RAM | refused |

`rc_client` switches an achievement off at the first refused read (it then shows as "Cannot be unlocked in this version").

**The table** (link time): every data symbol of `config/symbols/<unit>.txt` that the port defines as a global of the same name, taken if its size
in the port lies between the PS2 size and the gap to the next PS2 symbol (the skeleton's sizes run on over padding). Statics of the C files are
made global for it. A variable with no size in `config/symbols` takes the port's own; one with no name there (`D_<address>`) is in the table too. On Windows (COFF has no symbol sizes) the size check is skipped. On the build of 2026-12-25: main 2047 mapped, 48 refused;
ov01 492/1, ov02 91/1, ov10 468/1, ov11 185/6, ov12 101/15.

**What the set reads that is no variable:**

- *The scripts' heap.* "Rhythm Renegade" and "Right on Point" read 0xAFFD08, the drill hall script's `YET` (1 once a round is won). It is in the
  scripts' heap (`xheap.c`), whose objects lie where the PS2 had them as long as the port allocates nothing of its own there: two names interned
  for the screen shake setting had moved everything by 48 bytes, onto a box's flag. **Nothing of the port's may use `xmalloc` or `loadConstString`.**
- *The stack.* "Victory! Glory! Profit?" reads `_VsCpuGame`'s local record of the fights, so the port keeps that one in a global.
- *The save menu's list of things to draw.* "Unworldly Invasion" wants map word 3, which is the Woglinde's chapter screen (`Intermission` writes the
  chapter's number there), and 1 in a word that menu happens to draw from. The port gives the 1 while a chapter's screen is up; the
  other three chapters have other numbers.

**The work list.** `achievements_addresses.txt` beside `settings.ini`, written anew whenever the set loads (and `[ach] read` lines in the log):
each address the set reads, the first time it goes a way, with the variable and offset it landed in, or why it was refused. At load `rc_client`
reads every address once, so the owner's first login writes the whole list. A 4-byte read whose value lies among the port's own addresses is
marked "a pointer?".

## Tests

**With the real set, 2026-12-29** (the set and the tools stay in `.work/tools/achievements/`, not in git). `relay.py` serves the real set to a pretend
account and logs every unlock, so no test touches a real one. Seen, 64-bit on Linux: 74 of 74 active (the site's note included), no address
refused; in play on the story route (`legs.sh`) "Work in Progress", "Evading the U-TIC Organization", "Under Cover of Night", "Midnight
Intervention", "Lost in the Encryption"; "Unworldly Invasion" at its chapter screen, in both menus and the 32-bit build, not at two of the other
chapters' (`scene.py`). With the winning state written into the game's variables (`mini.py`): both drill rounds, "Victory! Glory! Profit?" at the
fourth round and not the third, "Queen of Cards" with every card and not one short. Against retroachievements.org itself (`site.py`), at the title
only, where nothing can unlock: login by token, the set, 0 of 73 unlocked. The v0.1.54 packages
unlock "Unworldly Invasion" against the relay on Linux, Windows and the Mac (the same run on v0.1.53 does not). Not seen: a real unlock.

**Every achievement of the set, 2026-12-29**: all 73 unlock against the relay, in the 32-bit build on Linux, and nothing in the client or the
address map had to be changed for it. None was reached by playing the game from its start; what the game did itself and what the test filled in:

- 19 boss fights (`boss_ach.py`, `bosses.sh`): the fight from the disc's own battle data, entered from a test battle with the party and levels
  set, the enemies brought to 1 HP, the turns and the rule played through the HUD; at the original and the fastest battle speed. With the rule
  broken 15 of them were tried too: not unlocked, but for one whose condition on the server is looser than its text.
- 4 for what a won battle brings (the same tool, `hook=`): the count or the drop set to one short, the last one through the game's own code.
- 4 story points and the fight in the Foundation's street: the scene before each one run to the one after it (`scene.py`, `boss_ach.py after=`,
  `real.py m_boss fair=1`), so that the room is the real one. Jumped straight into, they do not unlock: the room is then the test's.
- 19 collections and story flags (`flags.py`): the flags set in a chance order, nothing at one short, the unlock at the last. The set's lists of
  finds agree with `pm_progress_table.h` room by room.
- 6 Ether trees and the skill level (`menus.py`): the last one evolved or extracted in the open menu. 6 for Techs and 1 for the enemy list: poked.
- The part in the professor's room (`telos.py`): walked to and read, in both looks. The game of tag (`tag.py`): the guards' own chase for 1800
  frames; they are a little faster than she is (both speeds are the disc's), so the test moved her on along the ring when they came close.
- The rest as above: in play or with the winning state written in.

A run with a cheat on unlocks nothing (seen again in the street's fight with `one_hit`).

**Against the stand-in:**

`.work/tools/achievements/stub.py` answers `login2`, `achievementsets`, `startsession`, `awardachievement`, `ping` with a made-up set of six and
serves generated badges; `.work/tools/achievements/run.py password|token` runs the game headless in the room `menu` against it. Seen on
2026-12-25: login through the settings, the set loaded, "First steps" (300 frame changes of `FrameCount`) unlocked with `h=0`, the notice, the
Progress view, two achievements switched off for refused addresses, the token kept at 0600 and the next start logging in with it, the password
in no log. retroachievements.org was never contacted.

`.work/tools/achievements/run2.py saves|fight|away|lost|off|idle|shots` (LOG.mode of the stub: `slow` answers in 10 s, `drop`, `502`). Seen on
2026-12-25: a quicksave at 472 counts of the measured "Patience", 1072 later, 544 after loading it; a lost fight at 171 / 656, 233 after "Try
again"; delete, undelete and rename with the `.rach`; the server away at the start (one notice, the login again 30 s later, then 10 s answers:
no step of the game slower); lost in play with "First steps" unlocked meanwhile (one notice, sent at the 7th attempt once back, the count back
to 0); `enabled = 0`: no request and no thread (12 threads in xsg-gpu, 14 once on); presence off: the ping without `m=`; the title and the
Theater: idle, nothing sent; the pictures at 1440x1080 and 3440x1440.

`.work/tools/enemybook/ach_pause.py cheats|easy` (run2.py's stand-in). Seen on 2026-12-25: `one_hit` switched on in the menu room paused
the client with one notice, the measured count standing at 291; a quicksave then; the switch off (it never acted there): counting again;
the quicksave loaded: paused again, the count the save's 291 and standing. `difficulty = easy`: paused with one notice; `original`: counting
again. Not run: the randomizer and New Game+ pauses (the same path, `idle_reason`, read from the save), the 64-bit and Windows builds.

## Open

- **Compared with PCSX2:** not done. A save in the same room in both, the 32 MB read through `xsg_ach_read` against PCSX2's.
- **On Windows** (the release job's zip, its 64-bit `xsg.exe`, on t3box1 on 2026-12-25, against the stand-in): the login typed in Settings,
  the set, the session and an unlock (`AWARD 101`) through xsg-gpu's WinHTTP. Its token was first written to the program's own folder and its
  User-Agent said Linux (the Linux-built `achievements.c` took the backslashed `settings.ini` path for a bare name); both fixed by
  `on_windows()`, seen there after (the token beside `settings.ini`, "Windows" to the server). The token, the same day, after xsg-gpu
  took over `xsg.exe`'s DPAPI (`.work/tools/builds/t3box1`, runs `tour-ach*`): the login typed into `xsg.exe` kept a DPAPI blob (304
  bytes, starting `01 00 00 00`); the next start of `xsg.exe` logged in with it (`login2` with `t=`, no password), so did `xsg32.exe`
  with that file, and `xsg.exe` with one `xsg32.exe` had written; a plain-text file (as `xsg.exe` kept it before) logged in once and
  was written again encrypted, in both games. Neither the token nor the password in any log of the game, xsg-gpu or the stand-in.
  Not run: a file of another Windows user (it should ask for the login), a real account.
- Not run: a version 12 recording played into the new xsg-gpu (`gpustream.Player` is Windows-only).
- Not seen running: a test room's own trip to the title (its script skips the title, so the client goes on counting; the real title idles).
- The client's name for the User-Agent and its registration with RAdmin: the owner's.
