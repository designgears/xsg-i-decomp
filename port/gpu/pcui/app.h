/* The native PC UI: what its pages share (pcui.cpp). */
#pragma once
#include <functional>
#include <string>

#include "art.h"
#include "icons.h"
#include "link.h"
#include "ui.h"

namespace pcui {

/* ------------------------------------------------------------- pages
   draw(body): the whole page, in the space under the header and over the hints. */
void PageParty(const R& body);
void PageItems(const R& body);
void PageEther(const R& body);
void PageTech(const R& body);
void PageSkills(const R& body);
void PageEquip(const R& body);
void PageAgws(const R& body);
void PageUmn(const R& body);
void PageProgress(const R& body);
void PageLog(const R& body);
void PageMap(const R& body);
void PageSave(const R& body);
void SavesFresh();              // its list starts afresh, as when the page is entered (the pause page's Load)
std::string SaveWhen(int year, int month, int day, int hour, int minute);   // "Today 21:40", "3 May 14:02", ...
void PageSystem(const R& body);
void PageHelp(const R& body);
void PageShop(const R& body);
void PageTheater(const R& body);
/* The randomizer's rows on the new game's screen (page_random.cpp): the switch alone, or with it on the seed and what is mixed too.
   RandomSend tells the game what was chosen, before that screen starts the game; RandomSays: in words, "" with it off. */
void RandomOpened();            // the screen opens: the switch starts off
int RandomRows();
void RandomRow(int i, const R& r, bool focus, bool over);
void RandomAct(int i);          // OK or a click on it
bool RandomSeed(int i);         // the seed's row: kAlt is a new one (RandomNew)
void RandomNew();
const char* RandomHelp(int i);
std::string RandomSays();
void RandomSend();
void PageNewGame(const R& body);
/* The Theater's Music tab (page_music.cpp): body under the head, head: the room beside the tabs.  Leaving it: tell, the
   game puts back what played before (PM_MUSIC_STOP); else it is only forgotten here (the screen has closed). */
void PageMusic(const R& body, const R& head);
void MusicLeave(bool tell);
/* System's Mods section (page_mods.cpp): its list and its detail; focus: the list has it (Back gives it up). */
void ModsPane(const R& list, const R& detail, bool& focus);
/* Progress's Enemies view (page_book.cpp): the enemy book in the space under the page's tabs. */
void ProgressBook(R b);
/* Its model over the whole screen: open, the page under it gets no input; drawn after the page, given the input unless `asked` (a
   question, the menu closing). */
bool BookLooking();
void BookLookDraw(bool asked);
/* The elements of a weakness or resistance, bits 0..7 (pm_book.h PmBookEntry.weak) */
extern const char* const kElements[8];
void PageSetup();                 // the whole window (setup.h)
void PageCrash();                 // the whole window (crash.h)

/* A page is told once when it becomes the current one (it was another one's turn, or the menu just opened). */
bool Entered();
/* The page handled "back" itself this frame (it left a level of its own): the shell does not close the menu. */
bool Back();                       // a page asks: true once when back was pressed; it is then taken
void CloseMenu();
/* Goes to another page (System from a hint, Equip from Party...). */
enum PageId { kPgParty, kPgItems, kPgEther, kPgTech, kPgSkills, kPgEquip, kPgAgws, kPgUmn, kPgProgress, kPgMap, kPgLog, kPgSave, kPgSystem, kPgHelp, kPages };
void GoPage(PageId id);
/* A file dropped on the window: PS2 saves to import (page_save.cpp). */
void SaveDrop(const std::string& path);
/* The Equip page with this thing (packed id) under the focus, in the first slot of `member` that takes it. */
void EquipWith(int member, int packed);

/* ------------------------------------------------------------- the party
   One member is current on every page about a character. */
extern int g_member;               // a party id
const PmCharsMember* Member(int id);        // from the Characters snapshot; never null (an empty one)
/* The members with a page of their own, in the party's order. */
int Members(int* ids);             // up to PM_CHARS
/* A column of portraits, the current one marked; the sub-shoulder buttons and clicks change it.  True when it changed. */
bool MemberColumn(const R& r);
/* Whose is it: every character has a colour of their own, the ground of their portrait wherever it is shown (menu,
   battle, turn order, saves).  Never for text, and never gold: gold is the focus. */
ImU32 Tint(int member);
/* A portrait's head in a rectangle of any shape, on their colour. */
void Face(int member, const R& r, float cut = 0, float dim = 0, float zoom = 1);
/* Clear data's picture: the heads of its attack line side by side, filling r.  It is saved after the end, whose own
   picture is nearly black. */
void PartyShot(const R& r, const PmSaveMember* m, int n);
/* The whole portrait, as tall as the rectangle, against its right side; it fades in from the left. */
void Figure(int member, const R& r, float a = 1);
/* The same standing in front of a block of their colour, whose left side slants by `slant`; both are cut to `block`
   (and its bottom right corner by `cut`).  h: the portrait's height. */
void FigureBlock(int member, const R& block, float slant, float cut, float h, float a = 1);
/* Plans the healing of the party with what is in the bag, asks, and does it (PM_ITEMS_HEAL). */
void HealParty();
bool AnybodyHurt();
/* HP and EP rows: label, figures, bar.  ghost: -1, or the value after an action. */
void HpEp(const R& r, int key, int hp, int hp_max, int ep, int ep_max, float ghost_hp = -1, float ghost_ep = -1, bool compact = false);

/* ------------------------------------------------------------- pieces */
const char* CatIcon(int packed);   // an inventory category's icon
const char* LookIcon(int look, int packed);    // the same from a PM_LOOK_*, for what is not in the bag
const char* ItemIcon(const PmItem& it);    // what the thing does, or what kind it is

/* People (or A.G.W.S.) to use something on: two columns of cards with their HP and EP, and what those would
   become.  *sel: the focused card, -1 while the focus is elsewhere; all: everybody is meant.
   Returns the card activated, -1: none.  A click activates one even without the focus. */
struct Target {
    int id = 0;
    const char* name = "";
    int hp = 0, hp_max = 0, ep = 0, ep_max = 0;    // ep_max 0: no EP row (an A.G.W.S.)
    bool can = true;
    float hp_after = -1, ep_after = -1;
};
int TargetGrid(const R& r, const Target* t, int n, int* sel, bool all, bool agws, bool clickable);
/* A row of small tabs of the page's own, turned with kAlt2. */
bool Views(const R& r, const char* const* names, int n, int* cur);
/* A small label on a coloured ground; returns its width. */
float Chip(float x, float y, const char* s, ImU32 ground, ImU32 ink);
/* `n` of `max` as small marks (an Ether's weight, an A.G.W.S.' load). */
void Pips(float right, float cy, int n, int max, ImU32 on, float size = 9);
/* A stat line: name, value now, and what it becomes. */
void StatRow(const R& r, const char* name, int now, int after, Look l = kPlain);
std::string AloudChange(int now, int after);   // its two figures as they are read aloud
/* A quiet heading over a block. */
void Heading(float x, float y, const char* s, float w = 0, float maxw = 0);   // maxw: the room of its words
/* "No ..." in the middle of an empty panel. */
void Empty(const R& r, const char* icon, const char* s);
/* The member ids in a bit mask, as small faces. */
void FaceRow(float x, float cy, float size, uint32_t mask, uint32_t strong);

/* ------------------------------------------------------------- questions over the page */
void AskYes(const std::string& title, const std::string& text, const std::string& yes, std::function<void()> fn, bool danger = false);
/* A quantity, 1..max; total(n) gives the line under it ("1,200 G"). */
void AskCount(const std::string& title, const std::string& verb, int max, std::function<std::string(int)> total, std::function<void(int)> fn);
void AskText(const std::string& title, const std::string& text, int max_bytes, std::function<void(const std::string&)> fn);
/* An empty field under a text; verb names its button.  secret: a password, shown as dots and wiped after fn. */
void AskField(const std::string& title, const std::string& text, const std::string& verb, bool secret, int max_bytes,
              std::function<void(const std::string&)> fn);
/* One of a few choices; fn gets its index.  dim: bits of the ones that cannot be chosen now. */
void AskChoice(const std::string& title, const std::vector<std::string>& choices, std::function<void(int)> fn, int first = 0, uint32_t dim = 0,
               const std::string& text = {});

std::string Clock(int seconds);    // 12:34:56

/* controls.cpp: a binding waits for a key (SDL_Scancode, down and up) or the gamepad buttons held (bits as PadInput's);
   false: none does. */
bool BindKey(int scancode, bool down);
bool BindPad(uint32_t held);

}  // namespace pcui
