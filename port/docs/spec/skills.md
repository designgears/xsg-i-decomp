# Skills (page `skills`, PM_PAGE_SKILLS)

PS2 source: `src/main/menu_skill.c` (all of it), `src/main/menu_1.c` (`MenuSortSet` 0x10 / 0x40, `MenuSkillEquip`, `MenuSkillEquipCheck`).
Game side: `port/runtime/pcmenu/pm_skills.h/.c`. Test: `port/tools/agent/tests/test_pm_skills.py`.
Values quoted from the disc were read from the US ISO (`skilldat.bin`, `batdat.bin`).

## What the PS2 page shows

- **Characters**: the same list as Tech Attacks (menu_skill.c:1303; see tech.md), with the status card.
- **S.Lv** (`PartyDataGet() + 0x140 + id - 1`, 1..5) and **S.Pts** (`dataPlChaGet(id) + 0x14`), :703.
- **The three set skills** (record + 0xA6), :829.
- **Extract**: three tabs (head, body, other; the accessory's +0x0A: 1, 0, 2) of accessories: name, S.Lv and S.Pts needed, skill name and
  effect. Grey when it cannot be extracted now (:1005).
- **Set**: every extracted skill, a mark on the ones that are set, the effect text.

### Which accessories

`MenuSortSet(0, 16, tab + 256)` (menu_1.c:1682): ids 1..128, at least one **in the inventory** (an equipped one does not count), with a
skill (+0x0E), and nothing at all while the party's equipment is stolen (flag 0x3F9). 70 accessories hold a skill. Who can wear the
accessory does not matter: KOS-MOS can extract from anything.

## State changes and their rules

1. **Extract** (:1475 the checks, a Yes/No question, :1533 the change). Needs all of: the accessory holds a skill; S.Lv >= the accessory's
   level; the character does not have the skill yet; S.Pts >= cost. -> `PM_SKILLS_EXTRACT`
   - `dataSkillLearnSet`: a bit at `dataPlChaGet(id) + 0x38`. It cannot be undone.
   - `SkillCharPointPlus(id, cost)` (:61): S.Pts -= cost, and the cost counts to the next skill level: the 64-bit counter at
     `PartyDataGet() + 0x148` goes down by it; at 0 the level goes up and what is over counts to the next one. At most one level per
     extraction. Levels take 200, 800, 1800 and 4500 S.Pts; 5 is the last.
   - **The accessory is kept.** Everyone can extract from the same single one.
2. **Set** (:1585): the skill goes in the first empty slot. With three set, the PS2 page did nothing (and played the OK sound). -> `PM_SKILLS_SET`
3. **Remove** (:1581): Circle on a set skill empties its slot; slots do not close up. -> `PM_SKILLS_REMOVE`
4. **HP / EP clamp**: the status card, drawn every frame, calls `calcTotalParaMenu`, which lowers the stored HP / EP to the current maximum
   (calc.c:343). So taking out HPMAX+15 or EPMAX+15 loses the HP / EP above the new maximum, and setting it again does not give them back.
   `settle()` does this once after 2 and 3 and returns the values.

No level, character or story condition on setting an extracted skill; the same skill cannot be in two slots.

The PS2 played sound 22 for an extraction, 1 for set / remove, 5 for a refusal. The ops are silent, except that the game's
`SkillCharPointPlus` itself plays sound 1 when the skill level goes up.

## Beyond the PS2 page

- `next` / `next_total`: the progress to the next skill level. The PS2 kept the counter but never showed it.
  The item "Skill Upgrade" raises the level without touching the counter, so `next` can be larger or smaller than expected
  after it: clamp a progress bar to 0..1.
- `PM_SKILLS_SET` with a slot, replacing or changing places. Every arrangement it can make was possible on the PS2 by removing and setting again.
- `state[]` says why a character cannot extract; the PS2 only said so for "already extracted".

## Surprises

- The same skill can come from two accessories at different prices: PDEF+4 costs 300 from Neo Armor alpha and 400 from Green Ring S,
  EDEF+4 likewise from Neo Armor beta and Orange Ring S.
- Red Ring S, Blue Ring S, Cobalt Ring S and Purple Ring S (112, 114, 115, 116) hold skills named "Reserve" (56, 58, 59, 60), and the PS2
  page lists and sells them like any other. Published as they are.
- The Set list computes a "level" per skill by using the skill id as an accessory id (:1042); it is never drawn. Ignored.

## Left out

The learn list is by accessory, not by skill: the UI can group by `skill`. No op answers "what would my max HP be with this skill": the
PS2 did not show that before setting either.

## Needs from the lead

- **pm.h's party ids are wrong.** They are 1 chaos, 2 KOS-MOS, 3 Shion, 4 unused, 5 Ziggy, 6 MOMO, 7 Jr.: `char_name_6` in
  .work/catalog.txt, and the tech tables agree (3 has Spell Ray and Shock Blade, 6 has MOMO's Kiss). The comment in pm.h says
  1 Shion, 3 MOMO, 6 chaos.
- Call `pm_skills_open()` before the first `pm_skills_publish()`: it reads `skilldat.bin` (392 bytes) into its own buffer once per run and
  points `SkillDataBuf` at it. Without it `ready` is 0 and extracting is refused.
- `pm_common.c` `jis()` has no entry for the symbols these texts use, they come out as `?`: 0x217B (circle), 0x2222 (square), 0x2224
  (triangle) in "W Special", Double Buster and the items' "Press .. at AP6" (they should be PM_GLYPH_CIRCLE / SQUARE / TRIANGLE), and the
  Greek row 0x2641, 0x2642 in "Neo Armor" alpha / beta.
- Sound 22 for an extraction, if the UI is to sound like the PS2.
