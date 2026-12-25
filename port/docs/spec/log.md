# The Log: the story's goal, side goals, and what can still be missed

Page `port/gpu/pcui/page_log.cpp`, the line over the field `port/gpu/pcui/hud_goal.cpp`, game side `port/runtime/pcmenu/pm_log.{h,c}`, table
`pm_log_table.h`. It only shows things; nothing the game does changes. The PS2 game has nothing like it and records no objective of its own: the only
place names it keeps are the save points' (`endou\savemap.bin`).

## The goals

The story point is `MenuScenarioNoGet()`, the last story flag set. `.work/tools/log/goals.py` follows the scene scripts from where each event sets
the party down: for every point, the room whose script starts the event that sets the next flag. That room is a goal's `scene`. A point at which the
party only watches (a chain of scenes and fights) gets no title, and the goal before it stays. Stretches in a row with the same title are one goal on
the page.

The words are written for the Log from what is said at the end of the event before and at the start of the event after
(`.work/tools/log/ends.txt`, `said_all.txt`). Many events are films without text; there public walkthroughs were read for facts
(`.work/tools/log/guide.md`, facts only, nothing copied). Where they disagree with the scripts, the scripts win: the guides put the Drill Passport
on the Woglinde or on the Elsa, and Decoder 16 on the Woglinde or on the U-TIC battleship; the Log names no decoder's place, so neither is in its
words. No goal names a place, a person or a thing before the player has met it, and the goals that come later are not published at all.

`pmLogGoalScene()` gives the map the room the current goal leads to (-1: none).

## What can still be missed

From the Progress page's tables (`spec/progress.md`): `pm_progress_closing(later)` counts the finds and Segment Addresses that can be had now and are
lost for good at point `later`. For a goal, `later` is the point where the player next has a say: what is lost in the chain of scenes between counts
too. Things that the simulator keeps are never counted as lost.

The warning comes once per goal, when the party comes into the goal's room or a room one door from it (`nears[]`, from the doors the minimap reads:
`.work/tools/log/near.py`), the field is the player's, and something would be lost. It names the two places with the most.

By the tables, goals 106, 141 (25 things), 326, 346, 362 and 391 (69: the end) close something; the others close nothing that is not kept by the
simulator.

## Side goals

Shown only once the player could know of them: Segment Addresses found and not opened (with the Segment File; whether the decoder is had, or lost),
emails that can still be answered (the Progress page's count), the drill, the casino and Xenocard with prizes left (once seen), and finds that only
the simulator still has. A note over the field when a Segment Address is found or opened. Errands, optional bosses and the prizes by name are not in
it yet: their flags are not known.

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

## Checked

Seen running, from copies of saves (`.work/tools/log/look_log.py`, `.work/progress/saves`): points 10, 25 (Woglinde), 110 (Pleroma), 115 and 162
(Elsa), 174 (Cathedral Ship), 373, and 391 with its warning. The goals of the other stretches follow from the scripts only.
