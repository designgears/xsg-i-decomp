# The Log: the story's goal, side goals, and what can still be missed

Page `port/gpu/pcui/page_log.cpp`, the line over the field `port/gpu/pcui/hud_goal.cpp`, game side `port/runtime/pcmenu/pm_log.{h,c}`, table
`pm_log_table.h`. It only shows things; nothing the game does changes. The PS2 game has nothing like it and records no objective of its own: the only
place names it keeps are the save points' (`endou\savemap.bin`).

## The goals

The story point is `MenuScenarioNoGet()`, the last story flag set, with one exception (`log_point()` in `pm_log.c`): ev1902, after the first
Gnosis fight of Mission 3, sets flag 51, which also ends the Woglinde; from there until a later flag the Log takes the highest flag below 51. `.work/tools/log/goals.py` follows the scene scripts from where each event sets
the party down: for every point, the room whose script starts the event that sets the next flag. That room is a goal's `scene`. A point at which the
party only watches (a chain of scenes and fights) gets no title, and the goal before it stays. Stretches in a row with the same title are one goal on
the page.

The words are written for the Log from what is said at the end of the event before and at the start of the event after
(`.work/tools/log/ends.txt`, `said_all.txt`). Many events are films without text; there public walkthroughs were read for facts
(`.work/tools/log/guide.md`, facts only, nothing copied). Where they disagree with the scripts, the scripts win: the guides put the Drill Passport
on the Woglinde or on the Elsa, and Decoder 16 on the Woglinde or on the U-TIC battleship; the Log names no decoder's place, so neither is in its
words. No goal names a place, a person or a thing before the player has met it, and the goals that come later are not published at all.

`pmLogGoalScene()` gives the map the room the current goal leads to (-1: none); the map marks that room (`AREA_GOAL`).

A goal whose way leads through a room the story point does not show has a step (`steps[]`: its point, the flag that ends it, the room, the
words): while the flag is 0 the card, the page and the map give the step's room and words, and the card shows again when the flag is set. Point 158
sends Shion to fetch Ziggy (cf0580, Talk_npc7_2 sets 7015) before the colony; point 311 to the Foundation's hotel (cf2050; it sets the
2-bit 7123 to 2, so its high bit 7124 ends the step) before the Elsa, whose gangway turns the party back until then; point 326 to the
weapons' box (cf1881, 3076) before the Elsa.

A goal's `hint` is ours, for where the game itself never says how on: it is shown on the page only, after the goal's text, never over the
field. 146: cf1040's trapped corridor starts a fight each time it is crossed, and no line says that shooting its box stops it. 171: cf1430's lift
is jammed and cf1440's floor held up by things the Vaporizer breaks (ST1430 `broken(1)`, ST1440 Uwamono 82). Where the game's own talk gives the
clue (cf1050's soldiers on Door No. 3, Jr.'s words at the bodies) it is already in the talk log, and the Log adds nothing.

From the Elsa on, the goals were read again against the room scripts at the copied saves' points (`.work/progress/saves`):

| Goal | From |
|---|---|
| 141 Enemies aboard | cf0516: the Captain reads something huge in Hangar 2 ("Hurry up and go fight them!"); cf0670 shows the Auto-Techs. |
| 143 A tour of the Elsa | cf0510: the Captain asks Shion to show MOMO and Ziggy around; the tour's last stop is Shion's cabin (cf0600). |
| 146 The battleship | from SCE02037 Jr. is aboard; the objective is the mainframe on the bridge, whose place nobody knows yet. |
| 155 The Dock Colony | the Elsa puts in for repairs; the colony's rooms (cf1210 on) are open. |
| 158 Find the commander | SCE02040C "I'll go get Ziggy"; the airlock (ST0520 KickEvent 2) holds Shion back without him: step, below. |
| 162 Leave the colony | the Captain's choice on the bridge, "Want to depart soon?" (cf0510), sets flag 164. |
| 311 The Foundation | the Elsa is boarded only after the hotel night (ST1800, flag 7123); the party says so at her gangway. |
| 326 The Durandal | soldiers aboard (cf1751); the party's weapons are in the box in cf1881 (flag 3076): step, below. |
| 346 Back to the Foundation | after the dive the way over is the shuttle at the Durandal's Dock Area Station (cf1805). |
| 360 The Gnosis attack | the rescue counter (flag 7092, 13 residents) brings on the attack's boss: part of the story, not a side goal. |
| 362 Where is MOMO? | the evacuees are taken in at the Residential Area Station (cf1845). |
| 373 After MOMO | the Captain's line on the Elsa (cf0511) "Go to the Song of Nephilim" sets 374. |
| 389 The Proto Merkabah | the bridge (cf1713): the reactor has to be destroyed from inside; the Captain's "Go to Proto Merkabah" (cf0511) sets 390. |

## What can still be missed

From the Progress page's tables (`spec/progress.md`): `pm_progress_closing(later)` counts the finds and Segment Addresses that can be had now and are
lost for good at point `later`. For a goal, `later` is the point where the player next has a say: what is lost in the chain of scenes between counts
too. Things that the simulator keeps are never counted as lost.

The warning comes once per goal, when the party comes into the goal's room or a room one door from it (`nears[]`, from the doors the minimap reads:
`.work/tools/log/near.py`), the field is the player's, and something would be lost. It names the two places with the most.
Goal 141's room is cf0740 (Hangar 2); one door from it is cf0730, whose ways back (to cf0710 and cf0720) are at the top of its lifts, so
`nears[]` adds cf0680 for it: the first of the decks whose 24 finds close there, where the way back is still a plain walk.

By the tables, goals 25 (1: the Woglinde's cf0120), 50 (1: Segment Address 7's prize while Decoder 7 is not taken), 106 (1), 141 (24: the
Elsa's cf0680, 0690, 0700 while the Gnosis are aboard), 326 (1), 346 (3), 362 (3) and 391 (69: the end) close something; the others close nothing
that is not kept by the simulator. The tables have boxes, things lying about and Segment Addresses; `closing_more` (pm_log.c) adds the rest
that can be lost: the prize of the crew's game of tag on the Woglinde (cf0100 `Touch_npc23`, flag 7040, until 35), errands that end
(`errands[].until`: only Tony's map, at 125: Tony stands in cf0620 only from flag 123 until 125, `npcset_1` and `npcset_2`), and emails whose answer runs out (`pm_umn_closing`: received, answerable, deadline at or before
the next point; the deadlines are in `umn.md`). `.work/tools/guide/closing_gifts.py` lists every gift of a room script whose rooms all
close and are not in the simulator: the others are the story's own (the M.W.S. package, the drill passport, keys, Decoder 7, which is
counted with its Segment Address). `.work/tools/guide/errand_rooms.py` shows when the errands' rooms can be entered: Tom's doll is also in
cf2240 and cf2241, the ring's woman in cf2041, Mintia in cf2041 and Great Joe in cf1883, so none of them is lost. The page names the side goal
and the emails over the finds, or, where those sentences do not fit its box (larger text), one short sentence that lists all three; the
note over the field adds them as sentences of their own and grows to eight lines. The mail lists are the disc's: `pm_umn_closing` reads
them itself when the menu has not yet and the disc is free, so a warning in the field counts the emails before the menu was ever opened.
`.work/tools/log/missable.py` lists them, and finds none that can still be had later.

The U-TIC battleship's finds are not lost after the Ambix (point 152), though walkthroughs count them so: by the scripts' doors and
flags (`.work/progress/windows.py`) its rooms can be entered again from the Durandal's cf1780 (entrance 1 leads to cf1040) at
151 to 170, 303 to 326 and 346 to 360, and the simulator has them from 162. The U-TIC Card is a find of its own (cf1020's box,
or cf1029's), and Decoder 16 behind its door in cf1050 can be had after the Ambix: played from point 158 (the card taken from
cf1020, soldier 2 still about) and 303, the card opens the door (flag 6015) and cf1110's box gives Decoder 16 (flag 3236), with
no hang (`.work/tools/log/plan/d16_test.py`, pictures in `.work/shots/log/`). Players of the PS2 game report a hang there; the
scripts show no cause and the original was not run, so the Log warns of nothing.

## Side goals

Shown only once the player could know of them: Segment Addresses found and not opened (with the Segment File; whether the decoder is had, or lost; where it is hidden, by place, once the party has been there: `PmProgressSegment.decoder_area`, and the area map marks its room),
emails that can still be answered (the Progress page's count; how many goals the first deadline leaves, counted by title so that no title to come is told, and what the answers cost), the errands and optional fights below, the drill, the casino and Xenocard with prizes
left (once seen; the drill's and the casino's by name, and how many come later in the story), and finds that only the simulator still has. A note
over the field when a Segment Address is found or opened and when an errand begins or ends ("New side goal: ...", "Side goal done: ...").

Errands and fights by the flags their room scripts set (`.work/progress/src/scene_stNNNN.evt.java`; `.work/tools/log/errands.py` lists every
script that sets a flag and hands out an item, Ether, Tech or money):

| Side goal | Begun | Done | Until | From |
|---|---|---|---|---|
| Tony's map | 7005 = 1 or key 9 (Hazardous Area Map) held | 7038 | 125 | cf0620 Tony (walks about); the Captain hands the map (cf0510/0516 npc1, `Talk_npc1_3` from 124 while 141 is clear); item 3 |
| Luty's flower | 7131 >= 1 (2 bits, counted up by trips on the Elsa) | 7136 | | cf1220, cf0511, cf1210; item 44 |
| The Engagement Ring | 7165 (fished up, cf2020) | 3228 | | cf2040/2041, the woman in the Iron Man; key 23 |
| Great Joe | (no flag: he waits for Jr. as leader) | 3135 | | cf1880..1883; Soul Rhapsody, Magnum Joe |
| Mintia | (no flag: she is there while 8095 is 0) | 8095 | | cf2041, cf2180; Dark Scepter |
| Destroy Runner | | 7166 | | cf2120, the quiz; key 38 |
| Tom's doll | 7127 (Tom tells of it, cf1240) | 7137 | | cf2100: an unseen spot (npc20) behind crate id 36; breaking 36 puts up the doll (id 17), and breaking that clears the spot's talk, so it is searched first; the Pink Bug; 7156 then 7157: its photo by email (mail 76, cf2030's line 3) |
| The Professor's junk | 3400 >= 1 (4 bits: his talks, counted) | 3399 | | cf2110 TalkHak2, the junk destroyed |
| Robot parts | 3400 >= 1 | 3305 | | cf2110 `robo()`: keys 57+58 (arms, 3302: the Throni Blade), 60+61 (legs, 3304), 56 (head, 3301), 59 (3303), all (3305); with the counter at 5 the Professor sighs for his assistant on cf2110's line 7 (3155), which puts Scott in the Iron Man (cf2040 npc21, until 3156); Scott's talk runs on into the giant robot's scene |

Shop gear: one line for each shop that sells weapons or accessories no other shop sells and nothing else gives (no box, drill
or casino prize, enemy drop, or a script's `addItem` / `addItemWin`), naming the pieces the party has neither in the bag nor
worn (`pm_shop_held`, A.G.W.S. included), by the game's names. It shows from the point the shop can first be reached, with how
many goals are left while it can ("Only until the next goal is done."), and for good once it no longer can ("No longer sold").
Not before, which would tell of places to come, and not in a game whose boxes, shops or drops are mixed. The table is
`pm_shop_only.h`, made by `.work/tools/guide/shop_only.py` from the exported tables, the scene scripts, `pm_shop_where.h` and
`.work/progress/windows.py`: a shop can be reached at a point when a room that opens it then is reached by that flood and open
by the Progress page's stretches for the room (the flood alone has the Dock reachable from the Elsa at 115; the stretches alone
the Elsa open to the end of the Song). Eight shops have such gear: 1 on the Woglinde (20 to 103: the Uniform), 2 and 3 on the
Elsa (115 to 392), 4 in the Dock Colony (158 to 170: six pieces), 12 on the Elsa and the Foundation (362 to 383), 13, 14 and 18
(389 to 392); every other shop's gear is sold by another shop too or had another way. A title naming two places does not fit a row of the list at text
size 150: those say "Sold only in two places" and name them in the text. Seen at text size 150 with the Dock's six pieces
(point 158): `.work/shots/guide/ship_door3_10_shops_t150.png`.
The goal at whose end such a shop closes counts its missing pieces in "Can be missed soon", in the note before a point of no
return and never says "You can go on" (`gear_closing`; seen at point 162, "Leave the colony", text sizes 100 and 150).

A fight is listed only once won (nothing records that one was met). Casino prizes are `data\tanaka\CASINO.res` (51, the name at 4 in each
124-byte entry) against the bought bytes at SaveData + 0x15190; 0, 1 and 36..38 can be bought again and are left out; 39..49 come at point 389, 50
at 391 (`init_shpmenu`). The drill's prizes are the Progress page's finds of the drill with no area.

Not named: the Fish Detector is key 71, taken at the cleaners (cf2090/2091/2230) and asked for by the fishing in cf2020;
no script hands it back, so it is the start of the Engagement Ring and shows as that. The wife who tells of it (cf1210
Talk_npc17_1) only counts her talks. No room script of Hammer's gives or takes an item or sets a flag of its own, so his
trades, if there are any, are not in the scripts. Flag 8108 (cf1440/1449, an Ether Tech) is still unknown. Mercurio-A guards
a Segment Address and shows as that.

Played by walking and talking (`.work/tools/side/side.py`, legs `tony`, `tom`, `robot` and `robot2`, `door_early`, `door_late`,
`merk1` to `merk3`; pictures in `.work/shots/side/`): Tony's map at point 124 (asked, the Captain's map, handed in: 7038, the note, the
Log's warning before and "Done" after), Tom's doll at 314 (the crates, the doll, the note, mail 76 on cf2030's line 3), the robot's head,
the Professor's sigh, Scott and the last scene at 391 (3305, the note), Segment Addresses 7 (point 42), 1 (391), 6 and 17 (Proto
Merkabah, 390; decoder 17 set by hand, it is the Song of Nephilim's), cf3070's data and cf3090's switch and monitoring room. Each closed
on the Log and gave its note at the moment its flag was set.

Played after them (legs `luty1`, `luty2`, `ring`, `joe`, `mintia`, `quiz`, `junk1`, `junk2`, `hammer`, `mails`, `mails_answer`,
`mail6`, `mail6_later`), each with its note on the field and the Log's list before and after:
- Luty's flower: at 304 her talk takes the seed (7131 1, "New side goal"); from 314 the trips count: a ride with the Captain
  (cf1210 npc20) first only sets 7086 (Talk_npc1_1), the next "Yes, please" (Talk_npc1_DOCK) counts one and clears it, so two counted
  trips are four rides; her middle talk at 2 (7135), her last at 3 (7136, "Side goal done"). The handing over at 314 was set by hand.
  Her seed (cf1460, 8117) is in a room open from 170 to 303, but the same pickup is in cf1469, the Cathedral Ship's rooms in the
  simulator from 301 (`spells[]`), so it is no more lost at 303 than the finds there; not walked to (its lift was not ridden).
- The Engagement Ring, the Destroy Runner quiz and the Professor's junk at 314; Great Joe at 303 and Mintia at 360 with Jr. and
  MOMO made the leader by hand (the party's leader id, SaveData + 0x10078 + 0x2C), each fight won with the one-hit cheat.
- The Professor's junk takes shots only on the visit a robot part is brought (his counter 1 to 2 as the room starts, the units
  given their call numbers only then); his line 7 by the exit turns Shion back until the tenth is broken, so it cannot be left
  half done; the robot's arms were given by hand (keys 57, 58).
- Hammer: at 314 the helm's talker (cf0511 npc2) is Tony; his talk changed no flag and no key item.
- The emails: mail 2 (Miyuki's "Secret Email") comes on crossing cf0070's line 4, mail 6 (Vector's "Tracking Cooperation
  Request") on cf0060's line 2, from the drill save (22). The answer is kept in bits 4 and 5 of the mail's first byte (SaveData +
  0x10304 + 2n), as the answer + 1: "I Read Your Secret Email" stored 0x13, "I Will Help You" 0x17; Shion's reply goes into the box.
  Mail 11 ("Here's a Sprinkle", the Sprinkle) came on cf0110's line 2 with 23 set by hand, and mail 21 ("I Would Appreciate Your
  Help", Vector) on cf0540's line 5 at 122 with mail 6's answer put in by hand. The second answers were not tried.

## Over the field

Top left, under where the fast-forward chip goes, clear of the radar, the skip prompt and the toasts. Only while the field is the player's: the game
counts frames in a row in which `pm_save_safe` holds (no event, talk, fight, minigame, window or loading) and says so after half a second; while the
game loop stands still (`xsg_pm_vblank`) it says the field is not. A show that is due waits for that; one cut short by an event comes again.

| `[game] log_goal` | |
|---|---|
| `change` | the goal for about six seconds when it changes and after a load |
| `always` | the same, then its title stays, small |
| `off` | only on J (or `[game] log_button`) |

J (unless the game has it bound) or the button shows it at any time; again, it goes. `[game] log_warnings` and `[game] log_sides` switch the
warnings and the side goals. The minimap shares a corner only if it is set to the top left; then the two should be stacked (the goal under the map).

The page's top panel says what to do now: the goal's title large, a pin with its place, its text (the panel grows to hold it, up to four
lines; the field's card, narrower, up to six). Beside it, when something would be lost
(`closing`), "Can be missed soon" with each place and how many; otherwise, with `log_warnings` on, "You can go on" and "Nothing here can be
missed by going on with the story."

## Checked

Played from the New Game screen to the damaged Elsa (point 141) by `tools/agent/route.py` (`TODO.md`, "The story, played"); each
leg checks the goal at its end. Right as they were: points 1, 10, 12, 13, 22, 35, 40, 41, 49, 50, 103, 104, 106, 110, 115, 122, 123,
124, 125 and 141. Changed after the play:
- 2 to 4 (the simulator's test fights) are one goal, "The combat test", from point 5.
- 19 to 21: Shion first fetches the data from her room (the infirmary's door stays shut until then), talks to each of the six Realians, and on the way
  out the lieutenant has a word for her.
- 23: the package at the A.G.W.S. hangar is needed (her room's scene waits for flag 7009), so the goal names it.
- Mission 3 showed "Get to safety" (point 51) from its start: see `log_point()` above.
Point 15 "Go on to the hall ahead" still shows for a moment after the hall is reached, until flag 17. In the order played, ev1280 (flag 36)
came after point 42 and the scenes after ev1310's fight set 37 to 49 at once, so goals 36 and 43 were not seen.

Seen running, from copies of saves (`.work/tools/log/look_log.py`, `.work/progress/saves`): points 10, 25 (Woglinde), 110 (Pleroma), 115 and 162
(Elsa), 174 (Cathedral Ship), 373, and 391 with its warning. The goals of the other stretches follow from the scripts only.

From the route's saves (`.work/tools/log/log_round.py`: the card, the Log and the Map pages): 141 in Hangar 2 with its warning (24 on the Elsa;
the card said "Repairs" before), 143, 151 on the battleship (the card still said to get inside it), 158 (the card had nothing of Ziggy; now the
step, and the map's way-to-go circle leads off the bridge). The goals from 158 to 334 were read against the routes that play them
(`route.py`, w1-play's `route_hunt.py`, w1-bugs' `route_middle.py`); 311 and 326 were changed. cf1050's talks (`.work/tools/log/talk_probe.py`)
come into the talk log (the leader's, the sitting soldier's, Jr.'s at the bodies). The soldier lying behind them (npc3: his talks end with
"It looks like he passed out.", flag 6020) was not reached: CIRCLE takes the nearest talker in a 60-degree cone within 1.12 (`checkTalk`),
and every way in tried stopped at (-0.63, 2.59), where the leader is nearer; the frozen original (`.work/original`) does the same.

`.work/tools/log/look_log2.py` (point 326, 1440x1080) goes through the real input paths: J as an SDL key event, the mouse as SDL motion and button
events (`[debug] input_test` move / click; the renderer's `menu_test_set` MOVE / CLICK drives only the game's own UI, not this menu), the gamepad
as a virtual pad's buttons; and the errand notes, Luty's flags set by hand. Seen: J brings the card back; the Log tab, the Side goals view and a
row take clicks; the shoulders change the page, north the view, the d-pad the row; "New side goal: Luty's flower." and "Side goal done: Luty's
flower." over the field; the Log's rows in System > Gameplay. The side goals' check counts frames since the last one: the game loop does not run
on every vblank, and a check on `xsg_frame % 30` never came.
