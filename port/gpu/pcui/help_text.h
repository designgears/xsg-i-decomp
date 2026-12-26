/* The native PC UI: every text of the Help page (page_help.cpp) and the fight's one-line meanings (ui/battle.cpp), in one
 * place and marked for the translation.  The facts are the game's, checked in its code, its data and
 * its battle tutorial; where each comes from is in port/docs/MENU.md, "Help".  The tutorial's own pages are not here:
 * they are read from the disc at run time (port/runtime/pcmenu/pm_help.h).
 *
 * A point's glyph is a PS2 button or badge (pm.h PM_GLYPH_*), drawn as the device in use has it bound; its act, one of
 * the port's actions (xsg_input.h kAct), shows the key or button bound to it now. */
#pragma once

#include "icons.h"
#include "pm.h"

#include "../xsg_input.h"
#include "xsg_lang.h"

#include <cstddef>
#include <cstdint>

namespace pcui {
namespace help {

/* One line of a topic: a picture, a short name, what it is */
struct Point {
    const char* icon;
    int glyph;          // 0: the icon
    uint32_t act;       // 0: none
    const char* name;
    const char* text;
    const char* ctx = nullptr;   // the name's context, where its English has another use too
};
struct Topic {
    const char* icon;
    const char* title;
    const char* lead;
    const Point* points;
    int n;
};
template <size_t N>
constexpr Topic Make(const char* icon, const char* title, const char* lead, const Point (&p)[N]) { return {icon, title, lead, p, int(N)}; }

/* ------------------------------------------------------------- fights */
constexpr Point kTurns[] = {
    {ic::kUsers, 0, 0, N_("The turn window"), N_("The row of faces at the lower right. The leftmost one acts now, the next one after it.")},
    {ic::kGauge, 0, 0, N_("Speed"), N_("An arrow on a face: that one is faster or slower than usual.")},
    {ic::kArrowsClockwise, 0, 0, N_("A new order"), N_("When the faces run out, the order is drawn up again. Who is not in it waits.")},
    {ic::kTarget, PM_GLYPH_DPAD, 0, N_("Targets"), N_("Left and right choose the enemy to attack.")},
};
constexpr Point kAp[] = {
    {ic::kLightning, 0, 0, N_("4 a turn"), N_("Every turn gives 4 AP. Nobody holds more than 6.")},
    {ic::kArrowRight, 0, 0, N_("Carried over"), N_("AP left at the end of a turn stays: attack once, and the next turn starts with 6.")},
    {ic::kHandFist, 0, 0, N_("Attacks"), N_("A normal attack takes 2 AP, a Tech Attack 6.")},
    {ic::kListBullets, 0, 0, N_("The sub-menu"), N_("Ether 4, Item 3, W-Item 6, Move 2, A.G.W.S. 4, Guard 2.")},
    {ic::kWarning, 0, 0, N_("Statuses"), N_("Some give 6 AP a turn; some halve what a turn gives.")},
};
constexpr Point kAttacks[] = {
    {ic::kHandFist, PM_GLYPH_SQUARE, 0, N_("Physical"), N_("As a rule, a physical attack. The panel at the lower left shows what each button does now.")},
    {ic::kSparkle, PM_GLYPH_TRIANGLE, 0, N_("Ether"), N_("As a rule, an Ether attack. Ether attacks' descriptions are red.")},
    {ic::kCrosshair, PM_GLYPH_CIRCLE, 0, N_("Subweapons"), N_("KOS-MOS's, a set number of times a fight.")},
    {ic::kStar, 0, 0, N_("Tech Attacks"), N_("Buttons in a set order, for 6 AP. The panel lists those open now.")},
    {ic::kRobot, PM_GLYPH_BIO, 0, N_("Enemy types"), N_("Bio, Mech or Gnosis, marked on the target. Some attacks work better on one type.")},
};
constexpr Point kBoost[] = {
    {ic::kGauge, 0, 0, N_("The gauge"), N_("Hits fill it. When it is full, the Boost count goes up by 1.")},
    {ic::kLightning, PM_GLYPH_R1, 0, N_("Boost"), N_("Hold it, then the button shown by a fighter: they act right after the one acting now.")},
    {ic::kShield, 0, 0, N_("On the enemy's turn"), N_("It works then too: the fighter acts once the enemy is done.")},
    {ic::kX, 0, 0, N_("Who can"), N_("A fighter with at least one Boost who is not in the turn window.")},
    {ic::kSlidersHorizontal, 0, 0, N_("Difficulty"), N_("The gauge fills faster on Story and Easy, slower on Hard and Expert.")},
};
constexpr Point kSlot[] = {
    {ic::kArrowsClockwise, 0, 0, N_("The slot"), N_("Left of the turn window. It moves a step after every turn: nothing, Critical, Boost, Points.")},
    {nullptr, PM_GLYPH_SLOT_CRITICAL, 0, N_("Critical"), N_("Half of all hits are critical. On an enemy's turn, the enemy's.")},
    {nullptr, PM_GLYPH_SLOT_BOOST, 0, N_("Boost"), N_("Hits fill the Boost gauge three times as fast.")},
    {nullptr, PM_GLYPH_SLOT_POINTS, 0, N_("Points"), N_("An enemy beaten gives 2, 4 or 10 times the E.Pts, T.Pts and S.Pts.")},
    {ic::kClock, 0, 0, N_("Plan for it"), N_("Every face in the turn window shows the slot its turn will get.")},
};
constexpr Point kCrit[] = {
    {ic::kTarget, 0, 0, N_("Critical hits"), N_("One and a half times the damage. One hit in ten, as a rule.")},
    {ic::kFire, 0, 0, N_("Weaknesses"), N_("A hit with an element the target is weak to is always critical, for double damage or more.")},
    {ic::kEye, 0, 0, N_("Finding them"), N_("Analyze shows an enemy's weaknesses; a damage number marked Weak found one.")},
    {ic::kShield, 0, 0, N_("Resistance"), N_("A quarter, half, three quarters or all of the damage taken off. Some enemies absorb it.")},
    {ic::kSparkle, 0, 0, N_("Elements"), N_("Beam, Spirit, Lightning, Fire and Ice; and Pierce, Slash and Hit.")},
};
constexpr Point kMenu[] = {
    {ic::kShield, 0, 0, N_("Guard"), N_("Less damage, and the AP stay for a Tech Attack.")},
    {ic::kSwap, 0, 0, N_("Move"), N_("To the front or the back row. The back takes less from some attacks and has no near ones.")},
    {ic::kPackage, 0, 0, N_("W-Item"), N_("Two of the same item at once, on the whole party, for 6 AP.")},
    {ic::kSignOut, 0, 0, N_("No escape"), N_("There is no command for it: only an item or an Ether made for it.")},
    {ic::kHeart, 0, 0, N_("After a fight"), N_("Statuses end with it. HP and EP stay as they are.")},
};
constexpr Point kAgws[] = {
    {ic::kUser, 0, 0, N_("Pilots"), N_("Set on the A.G.W.S. page. Not KOS-MOS or Ziggy.")},
    {ic::kRobot, 0, 0, N_("Calling it"), N_("A.G.W.S. in the sub-menu, where a fight allows it. The turn ends.")},
    {ic::kCrosshair, 0, 0, N_("Its attacks"), N_("The AP vary with the weapons. W-ACT, the same weapon on both arms, takes 6.")},
    {ic::kX, 0, 0, N_("Aboard"), N_("No items and no Ether. Leaving the machine ends the turn.")},
    {ic::kWarning, 0, 0, N_("Its HP"), N_("Once it reaches 0, it cannot be repaired in that fight.")},
    {ic::kWrench, 0, 0, N_("Weapons"), N_("Three slots and a load of 3; a large weapon counts 2.")},
};

/* ------------------------------------------------------------- statuses: their kinds, as the chips' icons show them
   (ui/battle.cpp StatIcon; port/runtime/hud.c stat_kind).  Names that have other uses get the context "status"
   ("Down": stats lowered, not a unit fallen; "Stop": the status, not the slot machine's button). */
constexpr Point kBad[] = {
    {ic::kPause, 0, 0, NC_("status", "Stop"), N_("No turns, so it does not wear off by itself: a cure ends it."), "status"},
    {ic::kEye, 0, 0, N_("Sleep"), N_("No turns until a hit wakes it.")},
    {ic::kClock, 0, 0, NC_("status", "Slow"), N_("Half as long again between turns."), "status"},
    {ic::kSkull, 0, 0, N_("Poison"), N_("HP or EP lost after each of its turns.")},
    {ic::kArrowDown, 0, 0, NC_("status", "Down"), N_("Attack, defense, accuracy or evasion lowered."), "status"},
    {ic::kLock, 0, 0, N_("Seal"), N_("Some attacks, the Ether or Boost cannot be used.")},
    {ic::kArrowsClockwise, 0, 0, N_("Confused"), N_("Acts by itself.")},
};
constexpr Point kGood[] = {
    {ic::kArrowUp, 0, 0, NC_("status", "Up"), N_("Attack, defense, accuracy or evasion raised."), "status"},
    {ic::kWind, 0, 0, N_("Haste"), N_("A quarter or half less time between turns.")},
    {ic::kLightning, 0, 0, N_("AP"), N_("6 AP a turn instead of 4.")},
    {ic::kShield, 0, 0, N_("Guard"), N_("Less damage of a kind, no critical hits, or no statuses at all.")},
    {ic::kHeart, 0, 0, N_("Revive"), N_("Back on its feet once after a K.O.")},
    {ic::kPlus, 0, 0, NC_("status", "Double"), N_("The next heal, Ether or status is twice as strong or lasts twice as long."), "status"},
};
constexpr Point kStatusRules[] = {
    {ic::kClock, 0, 0, N_("Turns left"), N_("The number on a chip counts its own turns. At 1 it ends with the next one.")},
    {ic::kFirstAidKit, 0, 0, N_("Cures"), N_("Many cures take off a whole group at once, the good statuses in it too.")},
    {ic::kRobot, 0, 0, N_("A.G.W.S."), N_("Getting in or out ends every status.")},
    {ic::kHeart, 0, 0, N_("The fight's end"), N_("Ends them all.")},
};

/* One line for a status chip in the fight (the target's box), by its kind (HUD_ST_*) */
constexpr const char* kStatusLine[] = {
    "",                                              // OTHER: its name says it
    N_("No turns until it is cured."),                   // STOP
    N_("Longer between turns."),                         // SLOW
    N_("Loses HP or EP after each turn."),                     // POISON
    N_("A stat lowered."),                               // DOWN
    N_("Some commands sealed."),                         // SEAL
    N_("Acts by itself."),                               // CONFUSED
    N_("No turns until hit."),                           // SLEEP
    "",                                              // CURSE: its name says it
    N_("A stat raised."),                                // UP
    N_("Shorter between turns."),                        // FAST
    N_("6 AP a turn."),                                  // AP
    N_("Takes less, or is protected."),                  // GUARD
    N_("Revives once after a K.O."),                     // REVIVE
    N_("Twice the effect, once."),                       // DOUBLE
};
/* After a status's line, from the count beside its chip, "Ends after ...": ui/battle.cpp (a plural pair) */
/* The Analysis window's weaknesses, in one line */
constexpr const char* kWeakLine = N_("A hit with one of these is always critical: double damage or more.");

/* ------------------------------------------------------------- growing */
constexpr Point kPoints[] = {
    {ic::kSparkle, 0, 0, N_("E.Pts"), N_("Ether: evolve one into the next, or give one to somebody else.")},
    {ic::kStar, 0, 0, N_("T.Pts"), N_("Tech Attacks' power, speed and wait, and HP, EP and every stat but AGL.")},
    {ic::kKey, 0, 0, N_("S.Pts"), N_("Skills: draw one out of an accessory to keep it.")},
    {ic::kCoins, 0, 0, N_("Where from"), N_("Enemies beaten, more under the slot's Points, and some items.")},
    {ic::kLock, 0, 0, N_("The limit"), N_("9999 of each.")},
};
constexpr Point kEther[] = {
    {ic::kListBullets, 0, 0, NC_("an Ether set", "Set"), N_("Only a set Ether can be cast. Each has a weight; 12 in all."), "an Ether set"},
    {ic::kTreeStructure, 0, 0, N_("Evolve"), N_("E.Pts open the next Ether in its tree. The first one stays.")},
    {ic::kUsers, 0, 0, N_("Give"), N_("Somebody else learns it; the giver pays half its E.Pts.")},
    {ic::kDrop, 0, 0, N_("EP"), N_("Casting takes EP.")},
    {ic::kFirstAidKit, 0, 0, N_("Outside fights"), N_("Some healing Ethers work from the menu too.")},
};
constexpr Point kTechs[] = {
    {ic::kListBullets, 0, 0, N_("Six slots"), N_("The first two take fast (HI) Tech Attacks only.")},
    {ic::kArrowUp, 0, 0, N_("Level"), N_("More power, step by step.")},
    {ic::kWind, 0, 0, N_("Speed and Wait"), N_("Speed from LW to HI, once; Wait from A2 to A1 to A0.")},
    {ic::kBookOpen, 0, 0, N_("New ones"), N_("They come with levels and with the story.")},
};
constexpr Point kSkills[] = {
    {ic::kKey, 0, 0, N_("From accessories"), N_("Wear one that has a skill and draw it out with S.Pts. The accessory stays.")},
    {ic::kArrowUp, 0, 0, N_("Skill level"), N_("How strong a skill can be drawn out. Levels 2 to 5: 200, 800, 1800, 4500 S.Pts.")},
    {ic::kListBullets, 0, 0, N_("Three slots"), N_("A skill works while it is set.")},
};

/* ------------------------------------------------------------- the field */
constexpr Point kMap[] = {
    {ic::kMapPin, 0, xsginput::kLargeMap, N_("Large map"), N_("The minimap in the corner; its key, or a click on it, opens the large one.")},
    {ic::kTarget, 0, 0, N_("Radar"), N_("People and enemies near by. \"Enemies alerted\" when one has seen you.")},
    {ic::kPlanet, 0, 0, N_("Area map"), N_("The menu's Map page: the rooms seen, joined at their doors.")},
    {ic::kFlag, 0, xsginput::kGoal, N_("Current goal"), N_("What the story wants next.")},
};
constexpr Point kRooms[] = {
    {ic::kWarning, 0, 0, N_("Traps"), N_("A fight that starts on one begins with its effect: Slow or Stop, +Critical, +1 Boost or Skill Lock.")},
    {ic::kFloppyDisk, 0, 0, N_("Save points"), N_("To save. Some items work only there or at an EVS point.")},
    {ic::kMonitor, 0, 0, N_("EVS points"), N_("The Simulator and the mini-games start there.")},
    {ic::kFirstAidKit, 0, xsginput::kQuickHeal, N_("Quick heal"), N_("Heals the party while you explore: Ethers first, then items.")},
};
constexpr Point kUmn[] = {
    {ic::kEnvelope, 0, 0, N_("Mail"), N_("Letters; some can be answered, some bring attachments.")},
    {ic::kDatabase, 0, 0, N_("Database"), N_("The Gnosis beaten and analyzed, and the story's keywords.")},
    {ic::kMonitor, 0, 0, N_("Simulator"), N_("Training areas, from an EVS point.")},
    {ic::kPlug, 0, 0, N_("Plug-ins"), N_("What the U.M.N. can do so far.")},
    {ic::kLock, 0, 0, N_("When"), N_("With Shion in the party, outside a few closed stretches of the story.")},
};

/* ------------------------------------------------------------- the PC version */
constexpr Point kSaving[] = {
    {ic::kFloppyDisk, 0, 0, N_("Autosave"), N_("In each new room at most once a minute, and as a cutscene starts.")},
    {ic::kDownloadSimple, 0, 0, N_("Quicksave"), N_("F5 saves in the field; F9 loads it.")},
    {ic::kPlay, 0, 0, N_("Continue"), N_("The title's Continue opens the newest save, whatever kind.")},
    {ic::kFolderOpen, 0, 0, N_("Saves"), N_("The menu's Saves page saves, copies and names them; Load on the pause screen.")},
};
constexpr Point kSpeed[] = {
    {ic::kWind, 0, xsginput::kFastForward, N_("Fast-forward"), N_("Everything faster while it is held.")},
    {ic::kRobot, 0, 0, N_("Auto battle"), N_("L3, or 1: the party fights by itself.")},
    {ic::kGauge, 0, 0, N_("Battle speed"), N_("Faster fights: Settings, Gameplay.")},
    {ic::kSignOut, PM_GLYPH_TRIANGLE, 0, N_("Skip a cutscene"), N_("Hold it.")},
};
constexpr Point kExtras[] = {
    {ic::kEye, 0, 0, N_("Camera"), N_("Third person, turned with the mouse or the right stick: Settings, Gameplay.")},
    {ic::kImage, 0, xsginput::kPhotoMode, N_("Photo mode"), N_("A free camera for a picture.")},
    {ic::kImage, 0, xsginput::kScreenshot, N_("Screenshot"), N_("The scene without the menus and prompts.")},
    {ic::kBookOpen, 0, 0, N_("Progress and Log"), N_("What is left to find, the enemies met, and the story so far.")},
    {ic::kKeyboard, 0, xsginput::kPauseMenu, N_("Controls"), N_("Every key and button, on the pause screen.")},
};

/* The tabs, and their topics in order */
enum Group { kFights, kStatuses, kGrowing, kField, kPc, kTutorial, kGroups };
constexpr const char* kGroupName[kGroups] = {N_("Fights"), N_("Statuses"), N_("Growing"), N_("Field"), N_("On PC"), N_("Tutorial")};
constexpr Topic kFightTopics[] = {
    Make(ic::kClock, N_("Turns"), N_("Who acts when."), kTurns),
    Make(ic::kLightning, N_("AP"), N_("What a turn can do."), kAp),
    Make(ic::kHandFist, N_("Attacks"), N_("Three buttons, in chains."), kAttacks),
    Make(ic::kSparkle, N_("Boost"), N_("Act out of turn."), kBoost),
    Make(ic::kDisc, N_("Event slot"), N_("A bonus that comes around."), kSlot),
    Make(ic::kTarget, N_("Criticals"), N_("Weak spots and elements."), kCrit),
    Make(ic::kListBullets, N_("Sub-menu"), N_("What else a turn can do."), kMenu),
    Make(ic::kRobot, N_("A.G.W.S."), N_("The machines the party can fly."), kAgws),
};
constexpr Topic kStatusTopics[] = {
    Make(ic::kSkull, N_("Harmful"), N_("Red chips."), kBad),
    Make(ic::kShieldStar, N_("Helpful"), N_("Green chips."), kGood),
    Make(ic::kClock, N_("How they end"), N_("Turns, cures and the rest."), kStatusRules),
};
constexpr Topic kGrowingTopics[] = {
    Make(ic::kCoins, N_("Points"), N_("What a fight gives besides EXP."), kPoints),
    Make(ic::kSparkle, N_("Ether"), N_("Spells, set and evolved."), kEther),
    Make(ic::kStar, N_("Techs"), N_("Tech Attacks, made stronger."), kTechs),
    Make(ic::kKey, N_("Skills"), N_("Drawn out of accessories."), kSkills),
};
constexpr Topic kFieldTopics[] = {
    Make(ic::kMapPin, N_("Maps"), N_("Where you are, where to go."), kMap),
    Make(ic::kCrosshair, N_("In the rooms"), N_("What is there to use."), kRooms),
    Make(ic::kRadio, N_("U.M.N."), N_("Shion's network, in the menu."), kUmn),
};
constexpr Topic kPcTopics[] = {
    Make(ic::kFloppyDisk, N_("Saving"), N_("Saves made for you, and by you."), kSaving),
    Make(ic::kWind, N_("Speed"), N_("Less waiting."), kSpeed),
    Make(ic::kSparkle, N_("More"), N_("What the PC version adds."), kExtras),
};

/* The tutorial tab */
constexpr const char* kTutorialFight[2] = {N_("First fight"), N_("A.G.W.S.")};
constexpr const char* kTutorialNone = N_("The battle tutorial could not be read from the disc.");
constexpr const char* kTutorialPage = N_("Page %d of %d");
constexpr const char* kPrevPage = N_("Previous page");
constexpr const char* kNextPage = N_("Next page");

}  // namespace help
}  // namespace pcui
