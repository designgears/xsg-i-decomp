# The new game's screen and New Game+ (PM_PAGE_NEWGAME)

Files: `port/runtime/pcmenu/pm_newgame.h` (the page, the ops, what can be kept), `pm_newgame.c`,
`port/gpu/pcui/page_newgame.cpp` (the screen); the hooks in `src/ov02/title.c` (`Title`) and `src/main/game.c` (`Game`).

## 1. What the original records at the end

Nothing but a save. After the credits (scene 9998, GameOver → GameEnd) the game offers a save; it is written with map 10
("Episode 1 End", `MAP_CLEAR`) and counts up `SaveData+0x14`, the saves made on map 10. The PS2 lists such a save as
"Clear data" and does not load it (file.c:2882). There is no clear flag in the story flags.

So the port takes **a save with map 10** (`PM_SAVEF_CLEAR`) as a finished game. An ordinary save near the end does not
count. Such saves come from the PS2 (imported) or from this port's own end of the game (`pm_save.c`, `PM_SAVE_CTX_CLEAR`).

## 2. Where it is offered

- The title's **New game** opens the new game's screen (`PM_SCREEN_NEWGAME`) and no longer starts ev1000 at once.
  "Start" has the focus, so that an ordinary new game is one more press: the difficulty as set, nothing kept.
- The section **New Game+** is there only when a clear data exists (`pm_save_clears`): a switch, the clear data to start
  from (the newest first), a preset (Everything / Only records / Own choice) and the seven things that can be kept.
- The save list (Continue) gives a clear data the action **New Game+** (`PM_NEWGAME_OFFER`): the title then opens the
  screen at once, with that clear data chosen.
- The title's second row says **Continue** whenever the save list holds anything, clear data too (`xsg_pm_save_listed`,
  title.c); its cursor starts there only when a save can be loaded. With no saves at all it is **Import save**.
- A clear data is saved after the ending, whose picture is nearly black: the save list and the screen show the heads of
  its attack line instead (`PartyShot`, page_save.cpp).
- The randomizer's rows (`pcui/page_random.cpp` `RandomRow`, `RandomSend`) stand between the difficulty and New Game+; its places are
  marked in `page_newgame.cpp`.

## 3. What is kept, and from where

All from the clear data's save image (`pm_save_image`), for the six people (ids 1 chaos, 2 KOS-MOS, 3 Shion, 5 Ziggy,
6 MOMO, 7 Jr.). Offsets: records at 0x10404 (0x180 each, `id - 1`), points at 0x13584 (0xA8 each), party state at 0x10078.

| choice | what |
|---|---|
| Levels and stats | record 0x00..0x1B and 0x1E..0x53 (level, HP, EP, stats); points 0x00..0x0B (experience) and 0x18..0x27 (what the levels gave) |
| Tech, Ether and skills | points 0x0C..0x17 (TP, EP, SP not spent) and 0x28..0xA7 (what was learned); record 0x82..0xAB (what is set); party 0x3C..0x13B (Tech Attack levels) and 0x140..0x187 (skill levels and points) |
| Items and equipment | record 0x5A..0x6F (equipped); the item, weapon, ammunition and accessory boxes (0x14684, 0x200 each) |
| Money | 0x15088 |
| A.G.W.S. and parts | records 17..32 whole; of the A.G.W.S. taken (party +0x2A, bit `id - 17`) only those a shop sells: 22, 26, 27 |
| Xenocards | the counts (0x15094, 38 bytes) and the deck (0x150BC, 40 bytes) |
| Enemy and progress records | the U.M.N. database: enemies met (+0x88) and analysed (+0x98) |

Presets: Everything = all seven; Only records = Xenocards and the enemy records.

## 4. What is never kept

What the story checks or gives, so that keeping it would skip or break a part of it:

- **Key items** (`evtBox`, 0x14E84): the Segment Address decoders, passports, cards and keys the scripts ask for with
  `getItem`/`checkItem`, and the errands' items.
- **The story's flags** (0x74, 0x10000 bytes): progress, doors, chests, the U.M.N. keywords, the errands and side fights.
- **Mails and the U.M.N. work** other than the database (+0x88, +0x98).
- **Who is in the party** (friend mask +0x28, battle line +0x30, leader +0x2C) and **who pilots what** (record 0x54, set by
  the story; Shion 17, chaos 24).
- **The A.G.W.S. the story gives and takes** (17, 18, 24), and flag 0x1C of the records (an A.G.W.S. flag).
- **The casino's and the Drill's prizes and counts** (0x15190), which are flags of their own minigames.
- Card flags outside the counts and the deck.

## 5. Joining later

`Game()` gives everyone the disc's records at every start of a game: `entryFirstInit` (func_A22628) → `dataPlUnitInit`,
all 32 records and the 16 points. A load then puts the save's over them (`GamePopSaveDataUser`); a New Game+ puts the
kept parts over them right there (`xsg_newgame_records`, called in `Game()` after `func_A22628`). Writing them at the title
is too early: they would be set anew.

After that nothing in the story writes a record: joining (`setFriend` → `PartyFriendOn`) sets one bit of the friend mask;
`setPartyData` writes only the battle line and the leader (party +0x00..+0x0B, +0x2C, +0x30..; checked in all scripts of
`.work/progress/raw.txt`); learning an Ether or skill sets a bit (`dataEtherLearnSet`, `dataSkillLearnSet`) and a special
Tech its slot (`dataSpecLearnSet`), all of which do nothing a second time. So someone who joins later brings the kept
growth, and gets nothing twice. The kept people come in with full HP and EP at the first frame of the field
(`CharactorAllRecovery`, `AgwsAllRecovery`, which need the field's tables).

## 6. Rounds and saves

- The header of a save of this port has `round`: 0 for a first game, 2, 3, ... for a New Game+ (the clear data's round
  + 1). The save list marks such saves "New Game+ N".
- A New Game+ never writes over its clear data: a save over a clear data is refused while a New Game+ is played, and the
  new game's saves are new files.
- A normal new game runs the original's numbers: `xsg_newgame_begin` only logs the difficulty, and nothing is copied.
- The difficulty is the setting `game.difficulty`, set by the screen before the start.

## 7. What the story hands a strong party

Read in the room scripts (`.work/progress/src`, `.work/tools/log/errands.txt`, `who_says.py`):
- Items the story takes or checks for (`checkItem`, `removeItem`) are all key items, which are never kept. Money is taken
  only by the drill (cf0160, 200 G), which checks the purse first.
- A.G.W.S. given again: `setTakeAgws` / `resetTakeAgws` touch only the story's A.G.W.S. 17 and 18 (cf0322, cf0510, cf0516,
  cf0691, cf0701, cf1800, cf9005, cf9012, cf9013). Their taken bits are not kept; their records (fitted parts) are, so
  being given one again only sets its bit.
- Joining (`setFriend`) sets one bit and `setPartyData` only the battle line and the leader, so the parts without Shion
  (ST0701: Ziggy and MOMO) run with their kept records.
- The fights the party cannot win (battle event bit 1, the party cannot hurt the enemy: cf0320/0321 with 29, cf0381,
  cf0382, cf0411..0413 with 13) end by fleeing (cf0320 `EOB_Escape` sets 3031) or, with bit 0x10, by a loss the story goes
  on from; strength does not change either. Other no-result fights: 24 (cf9025), 40 (cf9014), 104 (cf9012).
- Fights that turn at a share of HP are the enemies' own scripts (`cmdHpPerGet`); a strong party may kill an enemy before
  the turn. The room scripts never read a fight's result (their EOB methods go on), so the story goes on as after a win.

## 8. State of checking

Seen running (Linux, 2026-12-25): the screen at 1440x1080, 1920x1080 and 3440x1440; the offer from the save list; a
round 2 from a clear data with everything kept, through the first fights with the kept levels and HP (Shion 42, 959 HP),
the autosaves marked round 2 and loaded (camp menu); chaos joining in cf0510 (flag 141 set, `npcset_4`) at level 44 with
full HP; a plain new game with the disc's numbers (Shion level 1, 80 HP). Tools: `.work/tools/log/look_ng.py`,
`join_ng.py`, `watch_org.py`, `save_levels.py`; `port/tools/agent/playthrough.py NAME newplus:FILE`.

Seen running (Linux, 2026-12-25, `ng_starts.py`, `ng_round3.py`, `ng_look2.py`): each thing kept alone, from one run of nine
starts: only its part differs from a plain start (A.G.W.S. records equal the clear data's but for the current HP, which the
first field frame fills; the taken mask keeps 22 and 26, not the story's 17, 18 and 24); "Only records" keeps the cards
and the enemy records only; a round 3 on Hard from a clear data marked round 2, through the screen, saved by hand in
cf0510 (header round 3) and loaded with the kept levels; the title's Continue with only a clear data, and its party
picture in the list and on the screen.

Not checked: Windows; the PS2's own clear data of a later round (the round 2 one is a copy with its header's round set);
a New Game+ played to the end; the fights of section 7 played with a strong party (read only).
