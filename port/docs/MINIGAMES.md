# The minigames

The A.G.W.S. Battle (ov12), Xenocard (ov10), the casino (ov11) and the drill (`cf0140`, `cf0160`) on a PC: their
buttons are the player's own, they can be played with the keyboard, a gamepad or the mouse, and all of them pause, open
the system screen and end for "Quit to title". Everything here is for `[display] ui = modern`; with `ps2` they look and
play as on the PS2.

Two ways, chosen per minigame:

| | the art | what the port draws |
|---|---|---|
| A.G.W.S. Battle | menus and gauges are gone, the machines and the town stay | all of it: title, controls, machines, weapons, the fight's display, pause, results |
| Xenocard | the main menu's background art and logo; the turning pack and the tutorial's pages show through windows | the main menu, the table, its START menu, the choice of the match, a match's end, deck building, the saved decks, the card viewer, card packs and the help whole; the tutorial's frame; elsewhere the player's button in each place the art has one, pages and sentences that name a button |
| casino | the pictures of the cards, reels, banners and illustrations; an illustration viewed whole | the menu, the exchanges, the slot machine, poker, the nine reels and the data viewer whole |
| drill | the scene | what each button does now |

## The A.G.W.S. Battle

`src/ov12` runs as ever and publishes `HudRg` (`port/runtime/hud_shared.h`) through `port/runtime/hud_agws.c`;
`port/gpu/ui/agws.cpp` draws it. The machine being chosen is the game's own model. The title's picture is decoded from
the disc's texture by `hud_picture.cpp` and freed when the minigame is left; it stands at the scene's left side (`ui.scene`), which in a
window wider than widescreen draws (32:9) is not the window's.

**Controls.** The PS2 steers with two sticks like a tank's levers. `[game] agws_controls = pc` (the standard) walks with
one stick or the keys and turns with the other stick or the mouse; `sticks` is the PS2's. The controls page of the
title switches between them.

| | keyboard and mouse | gamepad |
|---|---|---|
| walk | W A S D | left stick |
| turn | the mouse, or left and right | right stick |
| left / right weapon | left / right mouse button, or Q / E | L2 / R2 |
| weapon for both hands | middle mouse button, or R | R1 |
| boost: a tap is a dash, held it goes on | Shift | L1 |
| jump, turning to the opponent | Space | confirm (the bottom button; Nintendo: A) |
| brake | X or Ctrl | cancel (the right button; Nintendo: B) |
| throw a weapon away | F and the weapon's button | the top button and the weapon's |
| pause | P | START |

These keys are the fight's only (`[keyboard_agws]`, with rows of their own in the system screen under Controls): the same
key can do something else in the rest of the game. xsg-gpu writes the actions held, and how far the mouse has moved,
into `HudBack`; `hud_agws.c xsg_rg_controls_read` turns them into the robot's own commands. While a fight is on, the
window has the mouse (SDL's relative mode); a pause, a table, the system screen or another window give it back.
`[mouse] turn_speed` is how far a movement turns.

**The sights** are drawn on the point the game aims at. Too far to the side they stop at the edge of what can be aimed
at, and the orange marker points to the opponent. A green wedge per weapon says it has the target; it is dark while the
weapon reloads.

**Widescreen.** The fight had bars because its camera window was one pixel short of the whole picture
(`xglCameraSetWindow` clamps to 511), and the renderer only widens whole ones (`native.cpp WideMargin`).
`rg_draw.c _FullScreenStudio` sets the whole. With two players the screen is split in the middle of the 4:3 picture and
stays 4:3: the first of the two views is half as wide as the picture, so `native.cpp` looks for the one beside it
before it takes the picture's width.

**Two players** need a gamepad: with one, it is the second player's, and the first has the keyboard and mouse. With two
gamepads the one connected last is the second player's, and stays so while the other one is pulled and plugged in again
(the game pauses when either goes, STAGE10_INPUT.md). A match of Xenocard's "2P Battle" shares them out the same way
(`xsg_marks_two`, in either look: `hud_marks.c` sends the marks for a 2P match even when the modern table has none to
show); the decks before it are chosen by the first player.

## The casino's poker

With `display.ui = modern` poker is a PC screen (`port/gpu/ui/poker.cpp`) over the whole window: the five cards large in a
row, the payouts, the coins and the bet or prize, the question of the moment with its choices, and the keys at the
bottom. The game still plays every step (`mini_g.c PokerMain`); at the end of each frame `xsgPokerHud` copies what the
screen needs into `HudPoker` (`hud_shared.h`): the cards (53 the back, 54 none), how far each falls in while dealt, the
held ones, the cursor, the question (`ask`, from the step) and its choice, the hand won, the rates and the double-up.
The game's text window and its foot are off then (`PoWindowMessage`, `xsgCasinoFoot`), so nothing is drawn twice.

The pictures are the disc's: the 54 cards and the table are read from the game's memory (`xsg_xtx_pictures`,
`hud_picture.cpp`, from each sprite's TEX0 and rectangle) and sent as UI images `HUD_PK_PICTURES + card`, table at `+ 64`.
Images from `0x100` up go through the picture network (`ui/art.cpp`): shown at once as they are, then replaced by the
network's four-times picture, worked in one thread and kept in the cache folder (`art2_<hash>.rgba`). The renderer asks
for the pictures again by counting up `HudShared.casino_art` when one is missing (after a renderer restart), and lets
them go five seconds after the table is gone.

The mouse: a card is held or let go by clicking it, the Draw button draws, the question's rows answer
(`GPU_MOUSE_UI_CASINO`: cards 0..4, 5 Draw, 10 + a choice); "Back to the casino" when the coins are out. Hover only
lights things up. Rules, odds, payouts, sounds and the hidden royal flush are the game's own.

## The casino's menu, exchanges and slot machine

With `display.ui = modern` these are PC screens too (`port/gpu/ui/casino.cpp`), over the whole window, from `HudCasino`
(`hud_shared.h`), which `mini_g.c xsgCasinoHud` fills at the end of each frame from the mode the casino is in:

- the menu: its four places where the lobby has them (the exchange above, slots left, poker right, the way out below), so
  the pad's directions go where they point; each has its part of the lobby's painting. The chosen one's list opens under
  it: the exchange's three, or the four stakes in coins a bet (slots) and a round (poker). The wallet shows coins and money.
- the coin exchange: the four offers with their prices (a dimmed price says the money is short), Back; a purchase rises
  off the wallet as +coins and -G.
- the prize exchange: eight prizes of the list at a time with their costs, a scroll bar, and the one under the cursor
  with its description and Take.
- the slot machine: the five lines with their bets (three at most, - and + beside each), the reels as the game turns
  them (the six pictures of each that `SlRealDraw` draws, at its offset), the lines bet on drawn over them and the won
  ones framed, the pay table from the game's rates (doubled under Double Score), the bet, the win, the mode with the
  bonus time left, the Spin / Stop / Take all button, the prize banners (New Reel, Double Score, Nine Reel, Time Bonus),
  and the help (triangle).
- the nine reels (`NineGameMain`, mode 6): the nine windows of O and X three by three as `DrawNgPanel` turns them (three
  pictures of each at its offset), a gold frame on a reel stopped on an O and a red one on an X, the lamp under each
  that can still be stopped, the multiplier from x2 to x512 lit up to the streak, the pay (the slot's win times 2 to the
  streak), the time left, Spin / Take all and Gets down, and the PS2's help page with the O and X pictures.
- the data viewer (`VW_SamMode`, mode 5): the illustrations owned in a list of eight with a scroll bar, and the one under
  the cursor with its picture (`ViewSamTex`, the disc's 4-bit picture with its own 16 colours), title and what it is.
  Viewing one (triangle) is the game's own picture, whole, with the port's keys at the foot.

The game's own text on them (`xglFontPrint`, HudPrint) is not drawn while one is up, nor its foot or the slot's help
(`xsgCasinoFoot`, `SlHelpMode`, `NgHelpMode`). The pictures come as poker's do (`xsgCasinoPictures`): the reels' nine,
the four banners and the nine reels' X and O from the slot's textures, the lobby and the two exchange paintings, as UI
images `HUD_CA_PICTURES` on; the data viewer's picture (`xsgViewerPicture`) each time the cursor moves to another.

The mouse (`GPU_MOUSE_UI_CASINO`, `mini_g.c xsgCasinoHit`): 20 + a place and 30 + a row of the menu, 40 + an offer
(44 Back), 50 + a prize row and 58 Take, 70 + a line, 85 / 90 + a line its - / +, 77 Spin, 80 + the reel that stops next,
100 + a reel of the nine (a turning one stops), 109 Spin / Take all, 110 Gets down, 120 + a row of the data viewer.
A click on a place or a row chooses it and confirms; on a prize row or a viewer row it chooses, on the chosen one it
takes or views. With the mouse the slot's Spin / Stop button carries its word alone, centred; "Bet on a line" shows under it
only while no line is bet.

## Xenocard's screens

With `display.ui = modern` a match's table, deck building and the card game's other screens are PC screens
(`port/gpu/ui/xenocard.cpp`, `xenodeck.cpp`, `xenoslots.cpp`, `xenoview.cpp`, `xenopacks.cpp`, `xenohelp.cpp`) from `HudXenocard` (`hud_shared.h`), which `src/ov10/xsg_card_hud.c xsgCardHud` fills each frame of
`CardMainProc`. The game plays every rule; these show where things stand and press the game's buttons.

- the table: the opponent's hand face down along the top, both fields (battle 2 x 2 in the middle, standby at the
  player's left, situations at the right with the turns they have left), the turn's seven phases between them, the
  player's hand along the foot, each side's deck, hand, junk and lost counts and the junk's top card at the left, and
  the card under the cursor or the pointer read in full at the right: picture, name, type, attribute, attack type, HP,
  ATK, cost, requirements and text (the fields as `card_fread.c CardDisp` draws them on the PS2's card: + 0x10 cost,
  + 0x12 HP, + 0x13 attack type, + 0x14 ATK). The game's questions ("End this phase?", the hand to keep) are its own
  words in a box whose button lines are buttons. The junk piles open to look through (the cursor's circle on one, or a
  click). A card of the opponent's hand is never sent unless the game shows it (a 2P table turned to them, a hand strip
  of theirs to choose from), and a card's name and record go out only when it is owned or face up.
- deck building (fase 7 step 11): the cards' list as the game's window has it, with its type (L1 / R1) and attribute
  (L2 / R2, battle cards only) filters as tabs, each row its picture, type, HP and ATK, copies owned and in the deck;
  a card not found yet is "?????" with its back, as on the PS2; the card read in full in the middle; the deck at the
  right with its count of 40, what it still needs in words, its battle / event / situation and H R G M U counts, and
  its rows with a + each. The game's reasons for refusing a press (CardErrorList) show for as long as it shows them;
  "Exit deck building mode?" is its own box. The PS2's editor has no sorting, so neither has this.

- the main menu (fase 1, `card_play_sound1.c`): Game, Card, Help and Exit as rows over the game's own background art
  and logo (Change BG still turns it), the open one's submenu beside it, and the game's guide line for the row under
  the cursor (CardPlayTMessList 50..) in a panel at the foot. The game's cursor (MenuNo_1, SubNo_2) is the screen's; a
  click on a row sets it and presses circle. The PS2's button cards, their labels and the turning card are not drawn.

- the START menu of a match (flow request 6, `NewCMPGameModeExit`): a box of its four rows (Help, Options, End
  Phase, Game Over) and the options as pairs to choose between (1P and 2P Manual / Auto, the turn indicator and auto
  spin On / Off), with the game's guide line for the row or option under the cursor (CardPlayTMessList 70..78). A
  click on a row or on the option's other word presses circle there.
- a match's end (flow request 3..5, `CaedGameWinMode`): "You Won!" in a lit band, or "You Lost" turning to "GAME
  OVER" when the game's own wait says so; in 2P the winner's line ("Player 1 wins"). The prize the game prints
  ("Congratulations!", "Your prize is 1 Card Pack #1.") stands in a panel beneath, then Continue.
- loading and saving a deck (fase 7 steps 5 and 13, the exhibition's and the tournament's deck): the five saved decks
  as tiles with their counts and a fan of their battle cards, the chosen one's cards at the right (the game's second
  window), the card read in full between; the game's lines lead the screen, its questions ("Is this deck okay?") are
  its own box.

- the card viewer (fase 3): every card in the game's order, nine rows at a time as its window has them, those not found
  yet face down as "?????"; how many are found of all, with the game's Complete once every card is owned; the card
  under the cursor read in full.
- card packs (fase 2, `CardOpenProc`): choosing, the packs owned stand on a shelf at the left and the game's own pack
  turns in a lit window in the middle (its 3D, so no art of the pack is copied); the game's words for it ("Open
  Starter Set?", "Number of packs: 1") and the button to open it at the right. Opened, the pack's cards come out one
  after another and turn face up, the rare one (drawn first in a starter set or a pack) with a gold shine, a card the
  collection did not have marked NEW; the copies past three the game sells are said in its own box.
- the help (helpState, `card_disp.c CardHelpProc`): the index as the categories and the chosen one's topics; a page
  with its category, its place among the category's pages, its title, the game's text set for a wider column (its line
  ends were for the PS2's narrow box; a blank line ends a paragraph; the terms it colours are gold) and a window onto
  the game's picture for it. In a match the same.
- the choice of the match (fase 10 the tournament, 11 an exhibition; step 4, `card_play_sound1.c`): an exhibition's
  opponent on a plate with its deck face down (a name too long for the title's size, "13) Attack of the Gnosis", at a
  head's, whole also at text size 150), or the tournament's five rounds with those won ticked and the next one
  framed in gold; the game's question under them ("Select an opponent. Is this ok?", "Entering the second round.",
  "Exit game?" with its prize), its keys buttons a click presses. Only those take a click: on the PS2 screen any click
  was CIRCLE, so a stray one started the match.
- the tutorial (fase 12): its pages are the game's pictures with the text in them, shown whole; below them the page's
  number, a bar of all of them and the keys.

A button the help names inside a coloured term ("START Button") is unmarked first, so it reads as the player's own
button as the others do. The game's words after a button ("Circle Button: Select") are cut to the button itself, with
no space before the colon (`xsg_card_hud.c xsgTidyButtons`), so the help's list of keys reads as one: the key, then what
it does. The pack's count on the PS2 ran on into the stack after its two digits ("1 素"); the port ends
the string after them, in both looks. The card viewer read its keys from the PS2's address of the pad (0x490DBC), which
is not the pad on the PC, so its cursor never moved by keys; the port reads the pad's repeat there, in both looks. The
"Load deck?" asked before deck building is the deck screen's question box, as the others are.

The font's `#` escapes (`##` a `#`, `#XY` a glyph of its page) are kept in what the game prints, so a pack's name
reads "Card Pack #1" as on the PS2, not "#821".

The mouse (`GPU_MOUSE_UI_XENOCARD`): on the table a place is zone * 16 + index of `cgp.c CGPCursor2Area` (a click
puts the cursor there and presses circle), 200 + side a junk pile, 256 + side * 64 + k a card in it. In deck building
1000 + a list row (left click adds, right click takes out), 1200 + a deck row (takes out), 1300 + its + (adds), 1400 +
a type tab, 1410 + an attribute tab, 1420 + the page arrows (list up, down, deck up, down); the wheel over a list
scrolls it. 1430 + a START menu row, 1440 + option * 2 + word; 1450 + a saved deck (another one moves the cursor there,
the chosen one again asks "Is this deck okay?"), 1460 + a row of its cards. 1500 + a row of the card viewer (the cursor
goes there; the wheel scrolls). 1700 + a pack kind of the shelf (another kind chooses it, the chosen one opens), 1720 the
pack to open, 1722 + the arrows (left, right), 1730 + a card of the pack opened (looks at it). 1800 + a help category,
1810 + a topic (opens its page). 1900 + a row of the main menu, 1910 + a row of its open submenu. Card pictures (224 x 160, from the disc's card textures) are UI images `HUD_XC_PICTURES` + id, sent while
xsg-gpu asks for them (`HudShared.xeno_want`), dropped after 12 s unseen. A picture dropped is not asked for again for
0.3 s, and not until it is drawn again: the game forgets it sent one only when it sees the bit clear, and a bit cleared
and set again within one of its frames was never seen so. It then never sent that picture again (Lv 1 Shion, card 0,
stayed blank in the hand: the cursor's card is 0 on the screens before a match, where it was asked for and dropped).

## Pictures with buttons in them: `HudMarks`

`port/runtime/xsg_marks.h` is for art that stays. Once per frame the game says, in the 4:3 picture's 1440 x 1080:

| | |
|---|---|
| `xsg_mark_key` | a button of the art: its ground is covered and the player's own stands there. A click presses it |
| `xsg_mark_text` | a sentence of the art that names a button, written anew |
| `xsg_mark_panel`, `xsg_mark_line` | a page of the port's own, line by line: the keys, a tab, what they do |
| `xsg_mark_foot` | what a button does now, in the black border beside the picture, or along its lower edge at 4:3 |

`port/gpu/ui/marks.cpp` draws them, `port/runtime/hud_marks.c` publishes them. Xenocard's are in
`card_play_sound1.c xsgCardMarks`, the casino's in `mini_g.c xsgCasinoFoot`, `SlHelpMode` and `NgHelpMode`, the drill's in
`init_drill.c xsgDrillPlay`.

SELECT opens Xenocard's help. On a gamepad that button is the system screen's, so the left stick's click opens the help
too, and the prompts show it (`ui.cpp PromptPs2`). A pad's button in a lit line (`hud.cpp Lit`) has its outline passes
drawn dark (`ui.cpp PadButton`): drawn white they filled the holes of its symbol, so View and Menu were blank blobs.

Texts the game prints itself need nothing: `hud.c` turns the font's button symbols, "SELECT Button" and "Directional
Buttons" into the player's own.

## Differences from the PS2

- Xenocard's tutorial also turns its pages with confirm, left and right, and ends with cancel.
- In the casino's menu, cancel goes to the way out. So it does in Xenocard's main menu, and a second cancel on Exit leaves. The data viewer scrolls with the arrows, not only with a stick.
- The drill is worked by holding confirm or the left mouse button as well as SQUARE, and the movement keys turn the view.
- A.G.W.S. Battle: choosing the weapons goes straight to the fight, without the window that asked again. Its pause can be
  left for the settings or the title.
- Two of Xenocard's files no longer run over the next one (`.work/tools/oldbugs/fixedloads.py` lists every load into a
  fixed address with the disc's sizes). atac_b.bin, the effect of attack code 3, loads 0x400 higher (`cgp.c
  CARD_EFFECT_STRIP_TRAVEL_3`): it overwrote 0x380 bytes of the direct attack's atac_a.bin, palette entries 40 to 255 of
  its last frame. That frame uses entries 0 to 7 only, so it looked the same; the colors were wrong only in memory.
  m_help.xtx loads 0x10 higher on the title (`card_play_sound1.c CardTitleInit`): its header took the last four
  texels of the Card button's picture, which then were transparent.
- Left as they are, as nothing shows: menu.bin (the main menu's picture, 0x10050 bytes) is overwritten from 0x4000 on by
  line1-4.lex and line.xtx, but its rows 31 to 66 are empty; the casino's music Umnmode.swd lands over Minislot.sed
  and .swd, which were sent to the sound chip before and are read again each time.

## Leaving

"Quit to title" (`pm_system.c`) presses the field's reset chord, which none of the minigames looks for. Each ends when
`xsg_pm_title_asked()` says so, and the field takes the chord: `rg_main.c _IsEndOfMode`, `CardMainProc`, `MiniG_Main`.
The drill is a field scene, which looks for the chord itself.

## Testing

`.work/tools/mini.py ROOM NAME -- STEPS` drives a room (`robot`, `xenocard`, `casino`) and photographs it. The drill has
no room: `field`, then `xsg_room_go = 140`, and `save.hit` of the drill's map unit set to 1 (`MapUnit + 0x7a4`) starts it
without the talk before it; the drill hall is scene 160. `.work/tools/miniquit.py` leaves for the title. The agent's buttons stand for the gamepad; `ui:KEY=Q`, `ui:KEYUP=Q`,
`ui:TURN=300`, `ui:FIRE=1` and `ui:CEASE=1` are the keyboard and the mouse in the fight.

Keys sent that way reach the game only with `debug.input_test=1:KEY:Pause:1` (SDL's input on, headless) and
`debug.agent_keys=1`: while the agent is connected its pad replaces the player's (`sdk.c scePadRead`), so without it
every key is dropped and a title looks stuck. The mouse's clicks are kept either way. `g.ui("ok")` is the PC menu's
button, not the game's: the minigames' own screens take CIRCLE (Space, Return).

What a test can set: the A.G.W.S. HUD's `rg` (`hud_agws.c`) holds each side's armor as life x 10 at `rg + 0xF1C + 40 *
side`; the machine's body has life and its maximum as floats at `RgBody + 0x10`, which a scan for that pair finds (the
machine tables hold the armor x 10 as well, so 115 is not a life). Xenocard's match is ov10's `D_00A4FA10` (a bss
symbol; ov01 has a data symbol of the same name), phase at `+0x59B4` (11 while playing), the sides at `+0x45C` and
`+0x2F08` with their decks (40 s16, -1 empty) at `+0x58`: an empty deck loses at its next draw, SQUARE ends a phase.
Its prize packs count in `evtBox` items 0x35 and 0x36; the casino's coins are at `SaveWork + 0x50`. `SaveWork` is SaveData + 0x15190, set in `MiniG_Init`
(mini_g.c): the disc's data held the PS2's address, which the host's data kept as a plain number, so coins and prizes
went to memory outside SaveData and no save kept them (fixed in `hours9`).
`.work/tools/time/` (agws.py, xenocard.py, casino.py, drill.py) are runs to an end of each, with these; `poker.py NAME
[mouse|pad] [size=WxH]` plays a round of poker by keys, by clicks alone or by the pad (pad also loses a double-up and
runs out of coins). `casino2.py NAME menu|slot|pad [size=WxH]` goes through the modern menu, exchanges and slot machine by
clicks or by the pad; its spins win, by a debug poke of the reels' strips. `drillall.py NAME` drills each of the drill's five boxes (map units 3..7, fixed in the scene) and
takes the round's prize, the Drill Passport. `xenomenu.py NAME pad|mouse` tries Xenocard's main menu, its back and mouse.
