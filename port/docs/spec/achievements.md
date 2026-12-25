# RetroAchievements: a design

Built on 2026-12-25 after this design, see `../ACHIEVEMENTS.md`; tested only against a local stand-in, nobody at the site contacted. What differs
from below: rcheevos is fetched at a pinned commit (`port/rcheevos.cmake`), not vendored; the page is a third view of Progress; a variable of an
overlay that is not loaded reads as zeros rather than being refused, as `rc_client` switches off an achievement for good at its first refused read.

Read on 2026-12-24 at the source: docs.retroachievements.org (`general/recomps-and-decomps`, `developer-docs/game-identification`,
`general/faq`), the rcheevos wiki (`rc_client-integration`), `consoleinfo.c` and `LICENSE` of rcheevos (MIT). The game's own page answers
automatic readers with 403; that its set has 73 achievements and 520 points comes from a search result.

## What is allowed

| | |
|---|---|
| Casual mode, existing set | allowed, "no approval process required". The page names no date; "since December 2026" is not confirmed there |
| Hardcore, leaderboards | not for ports. `rc_client` has hardcore on by default: `rc_client_set_hardcore_enabled(client, 0)` right after creating it |
| The set | as it is. No conditions in our code, no game number in our code |
| User-Agent | the same on every request, `Name/1.2.3 (Windows 11)`, one slash, no spaces. Unknown names get a warning achievement until RAdmin has registered them (a message on their site: **the owner's to send**) |
| Login | password once, then only name and token are kept |

## The hard part: the set reads PS2 addresses

`rc_client` asks through one callback: `read_memory(address, buffer, n)`, 0..0x1FFFFFF is the PS2's RAM, 0x2000000..0x2003FFF its scratchpad.

| PS2 address | in the port | how |
|---|---|---|
| 0x338600..0x99D910, the program's variables | elsewhere (0x404..0x413) | by name: `config/symbols/main.txt` gives PS2 address and size, `xsg.sym` the port's address. **Measured on build `progress`: 1547 of 1558 variables have the same name in both; the 11 others are 292 bytes.** The build writes the table |
| 0xA00000.., the overlay (battle, U.M.N., minigames) | elsewhere | the same with `ov01.txt`.. of the overlay that is active; the port knows which |
| above that: work memory, loaded files | the same address: the port maps the 32 MB there | directly, if the game's allocator hands out the same places. **Not checked** |
| scratchpad | mapped at 0x70000000 | directly |
| code | not live | answer "cannot be read" |

- **A trap:** the port also loads the PS2 program into those 32 MB. An address without a table entry would read a dead copy and look right. Every
  address in the program's range that is not in the table has to be refused.
- **5.1 MB of the range belong to no named variable**, nearly all of it (0x4DC814..0x998540) one stretch in `.bss`. Refused until somebody needs it.
- **Layout.** Both are 32-bit little-endian, so most structures agree. What is in a save agrees to the byte, or PS2 saves would not load:
  story flags, boxes, mails, party, items, money. Risky: structures with 128-bit members, the script machine's objects, the battle's. A build step
  compares the sizes of every variable in both programs and refuses the ones that differ.
- **Pointers** hold the port's addresses. A set that follows one gets nonsense. They have to be turned back into PS2 addresses when read, but
  0x40400000..0x413A0000 is also what the floats 3.0 to 11.6 look like: it cannot be guessed from the value. The debug information says which words
  are pointers; only those are turned back.
- `.lex` and script data live in loaded files. Achievements rarely ask for them.

**Which addresses matter?** At the start `rc_client` reads every address of the set once. Logged against the table that is the exact work list, and
it switches off by itself what cannot be read. Nobody knows this list before the owner logs in once.

### Testing the mapping

1. Without network: one save, loaded in PCSX2 and in the port, standing in the same room. PCSX2's 32 MB against 32 MB read through our callback.
   Every difference is explained or refused. Four places: field, battle, menu, a minigame.
2. Then with the set: the work list above, and five or so easy achievements by hand.
3. In the test runs always with the network answered by a stub, so that no test ever unlocks something on an account.

## How it fits in

- **The game process** runs `rc_client` (C, reads the memory where it is), `rc_client_do_frame` once a vblank, also in fast-forward; `rc_client_idle` in menus.
- **xsg-gpu** does HTTP (WinHTTP; libcurl on Linux) and the pictures, through a small ring in the shared block. The game process stays off the network.
- **Which game:** `rc_hash` of the owner's disc: name and contents of the program that SYSTEM.CNF starts. A disc with a patched program has another
  hash and possibly no set; then the page says so.
- **Never while no real game runs:** the Theater, test rooms and the title set story flags too. There the client only idles, or it would unlock the story.

### What goes over the network

| when | what |
|---|---|
| "Log in" | name and password, once |
| every start with it on | name and token |
| the game starts | the disc's hash, then the set comes back |
| an achievement | its number |
| while playing | a sign of life after 30 s, then every 2 minutes, with the set's line on what the player is doing |
| badges | pictures, kept on disk |

With the setting off: nothing at all. The token goes into its own file beside `settings.ini`, not into it (people post that file), encrypted for the
Windows user (DPAPI); on Linux readable by the owner only. A session has to start online; unlocks made while the line is down are sent later, but only
until the program closes.

### The page

"Progress" gets a second tab, "Achievements", only when it is switched on: login or name, unlocked / total, points, the list (unlocked, open, cannot
be read here), what the chosen one asks for. Hidden behind the same "Show everything", as many names give the story away. An unlock is our own notice with
the badge, no sound by default. Rows for the system page: `achievements.enabled` (off), `achievements.notices` (on), `achievements.presence` (on).

### The port's own features in casual mode

| | |
|---|---|
| quicksave, loading | allowed. The client's progress is stored beside the save (`rc_client_serialize_progress`) and put back; NULL for a save without it |
| retry of a lost fight | the same as loading: put back what it was before the fight |
| fast-forward, battle speed | allowed; the client has to run every vblank, or it miscounts time |
| third-person camera | nothing forbids it. It changes nothing the set reads, except perhaps the game camera's own variables |
| 120 pictures a second | no effect: the game stays at 60 |

## Licence

rcheevos is MIT: into `port/third_party/` with its licence and a line in THIRD_PARTY.md. No assets of theirs.

## The work

If I do it, judged from tonight's page (first file to first running build 22 minutes, most of it reading and tooling): client, HTTP, login and page 1 to 1.5 hours; the
address table with its checks 1 hour; the comparison with PCSX2 1 to 2 hours, and that is the uncertain part. Waiting for the build and run queues comes
on top. The owner's part: log in once, write to RAdmin, and play; proving all 73 takes a whole playthrough.

**Risk:** if the set leans on battle structures behind pointers, many boss achievements ("only Jr. acts", "no boosts") need the pointer work first.
The story, box and Segment Address ones read the save's variables and should work at once.

## For the owner to decide

1. Is it wanted at all, with an account and a connection at every start?
2. May the client be registered in his name with RAdmin, and what is it called?
3. Is PCSX2 with his disc available for the comparison?
