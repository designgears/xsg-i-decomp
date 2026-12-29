# Translating the port's own words

The port has its own menus, messages, battle display and hints, on top of what the disc says. This page is about those.
The disc's texts (dialogue, item names, descriptions) are translated by a mod's `text/` (MODS.md, "text/: translations");
one mod can bring both.

## For players

Settings, Interface, **Language** (also in Essentials and on the first-start pages): "Same as the system" takes the
system's language when there is a file for it, else English. The list shows each language by its own name. It changes at
once. In `settings.ini`: `[display] language = auto`, `en`, or a file's code such as `de`.

## For translators

The files are gettext `.po`, one per language: `port/assets/lang/<code>.po` (shipped in every package as
`share/xsg/lang/`), or in a mod as `ui/<code>.po`, which adds a language or overrides texts of one. Any `.po` editor
(Poedit, Lokalize, a text editor) works.

```sh
python3 port/tools/xsg_lang.py new fr "Français"   # port/assets/lang/fr.po from the template, all empty
python3 port/tools/xsg_lang.py check               # placeholders, plurals, broken entries; unmarked texts in the source
```

An entry:

```po
#. %s: the items, "Med Kit x2, Revive"
#: port/gpu/pcui/pcui.cpp:489
#, c-format
msgid "Uses %s."
msgstr "Verbraucht %s."
```

- A text without a translation shows in English.
- Keep the placeholders (`%s`, `%d`, `%02d`). Their order may change: `%2$s ... %1$s`. A translation whose placeholders
  differ from the English ones is thrown out: the English shows, and the log says so once.
- Plurals: `msgid_plural` with `msgstr[0]`, `msgstr[1]`, ... as the file's `Plural-Forms` header says.
- `msgctxt` tells two uses of one short word apart ("month" May, "verb" Save).
- `#.` lines say what a text is where that is not clear from the text.
- The header's `X-Language-Name` is the language's name in itself, as the list shows it. The entries with the contexts
  `decimal mark` and `thousands mark` give the number format (`,` and `.` in German).
- Game names stay as they are (the word list below).
- The entries with the context `list separator` (", ") and `search words` (what Find in the settings also knows, your
  language's own words, lower case, separated by spaces) are your language's, not translations word for word.
- What stays English everywhere: the credits, the names of keys and pad buttons (on every key cap, the on-screen
  keyboard's Shift and Space too: they are not marked and have no entries; its Delete and Done are words, translated),
  `settings.ini` and the log. The boxes
  shown when the game has to stop (the renderer missing or crashed, the game already running) use the chosen language.
- Stat names follow the disc: the disc names Strength, Vitality, Ether Attack, Ether Defense, Dexterity and Evasion,
  and while those are English, the stat words the port adds beside them (Agility, Weight, Load, the items' figures, the
  A.G.W.S. stats) stay English too, so a list is in one language. Translate them anyway: they show once a mod's `text/`
  translates the disc's stat names.

Letters: the interface's font (Barlow) has Latin letters: Western, Central and Eastern European languages draw. Others
(Greek, Cyrillic, Chinese, Japanese, Korean) need a font in a mod's `fonts/` (MODS.md); only the letters the language
uses are added. When letters are missing the Language row says which. Lines of Chinese and Japanese wrap between any two
letters.

## Words and tone

The same choices in every language, so the pages read as one. German (`de.po`) is the example to follow.

- **Names that stay as they are:** Ether, A.G.W.S., U.M.N., EVS, Boost, Tech, Skill(s), Gnosis, Segment File,
  Segment Address, Drill, Xenocard, HP, EP, AP, T.Pts, E.Pts, S.Pts, G (the money), Xenosaga Episode I, Redux, every person,
  place and ship (KOS-MOS, Shion, Durandal, Kukai Foundation...), and what the disc names (items, techs, enemies).
- **Tone:** the player is spoken to as a friend (German "du", French "tu", Spanish "tú", Italian "tu", Brazilian
  Portuguese "você"). Short plain sentences, sentence case (only the first word and names capitalized, as the English
  does), no exclamation marks. Buttons and hints are what happens: German uses the infinitive ("Speichern", "Schließen").
- **The recurring words, as German has them:**

  | English | German | | English | German |
  |---|---|---|---|---|
  | Party | Gruppe | | Settings | Einstellungen |
  | Items, Key items | Items, Schlüssel-Items | | Essentials | Das Wichtigste |
  | Equip | Ausrüsten | | Interface | Oberfläche |
  | Accessories | Zubehör | | Controls | Steuerung |
  | Upgrades | Verbesserungen | | controller, stick, trigger | Controller, Stick, Trigger |
  | Progress | Fortschritt | | D-pad | Steuerkreuz |
  | Map | Karte | | Achievements | Erfolge |
  | Log | Logbuch | | Cheats | Cheats |
  | Saves | Spielstände | | Theater (the cutscene player) | Kino |
  | Save point | Speicherpunkt | | cutscene | Zwischensequenz |
  | Clear data | Clear-Daten | | disc image | Disc-Image |
  | Quit | Beenden | | renderer | Renderer |
  | Quit to title | Zum Titelbildschirm | | email | E-Mail (Mail when short) |
  | About | Über | | Auto battle | Auto-Kampf |
  | Shop, Buy, Sell | Laden, Kaufen, Verkaufen | | coins | Münzen |

- **Short words with two meanings** have a context: "Load" (a save) and `weight` "Load" (what a character carries),
  `verb` "Save", `month` "May", `row` "Back" (the formation's back row, not the button), `slider minimum` "Off" (a
  slider at its lowest, whose gender may differ from a switch's). Read the `#.` notes: they say where a text stands and
  what its placeholders hold.
- **Sentences around pictures:** where a key cap or a button's picture stands in a sentence, the sentence is whole
  and `%s` marks the picture ("%s or %s", "%s and the weapon's button"); move the `%s` where your language wants it,
  or number them (`%2$s`).
- **Numbers:** the `decimal mark` and `thousands mark` entries; plurals as the `Plural-Forms` header says, even where
  English has one form for both ("%d lost"); dates keep their placeholders, reordered with `%3$02d.%2$02d.%1$04d`.

## The pretend language

`python3 port/tools/xsg_lang.py pretend mods/pretend/ui/xx.po` writes a language where every letter is accented, every
text 40% longer and in brackets: put it in a mod (with a `mod.ini`) and choose it, to find texts that are cut off (no
closing bracket) or not marked (no accents).

## For programmers

`port/runtime/xsg_lang.h`, `lang.c` (both processes, C, no library), `port/gpu/pcui/lang_ui.cpp` (xsg-gpu: the font's
letters, `TS`). A text is marked where it stands, in English:

```cpp
Hint(kOk, _("Change"));                                   // translated now
static const char* const kTabs[] = {N_("Items"), ...};    // a table: marked; _(kTabs[i]) where drawn and measured
C_("verb", "Open")                                        // a short word with a context
TF(buf, sizeof buf, "%s has %d HP", name, hp);            // C: snprintf of the translation
TS("Saved %s.", file.c_str())                             // C++: the same as a std::string
TNS(n, "%d item", "%d items", n)                          // plurals (TFN in C)
{NN_("%d file", "%d files"), ...}                         // a table's plural pair: TFN(b, size, n, t.one, t.many, n)
{NC_("search words", "rebind remap"), ...}                // a table's text with a context: C_("search words", t.words)
s += xsg_lang_sep() + name;                               // lists: the language's separator, never ", " by hand
StatWord(N_("Agility"))                                   // xsg-gpu: a stat word, English while the disc's are (link.h)
// TR: a note for the translator, on the line before the mark
```

Every count gets a plural pair, also where the English says the same for one and many. A box shown when the game stops
calls `xsg_lang_poll()` first (the settings may not be read yet) and writes the log in English before it translates.
`xsg_lang_system()` finds "auto": `GetUserDefaultUILanguage` on Windows; `LANGUAGE`, `LC_ALL`, `LC_MESSAGES`, then on
the Mac CoreFoundation's preferred languages (opened at run time, nothing linked), then `LANG`.

Never glue a sentence from parts; never use a text as a key (compare, sort and remember by the English or an id); measure
what is drawn. `python3 port/tools/xsg_lang.py extract` collects the marks into `port/assets/lang/xsg.pot`, `merge` brings
the languages up to date (texts gone from the source are kept at the end as `#~`), `check` also lists texts that look
like screen text but are not marked (exceptions: `port/tools/xsg_lang_allow.txt`). The reader is fuzzed by
`.work/tools/translate/fuzz/run.sh` under ASan and UBSan.

Also marks: `pm_deny(...)` (the menu's "can't" lines), `XSG_ISO_SAY(...)` (the disc check's messages). Texts in log
calls and key or pad names are skipped by `check`. The game side's words that go into the disc's own texts (`pm_words`,
"HP", "Lv"...) stay English: those texts are translated by a mod's `text/`. The disc's place names and move tags are
looked up in the catalog as they are drawn, so a `.po` may translate them too. Game-side texts travel to xsg-gpu in
fixed fields (`PM_NAME`...): a translation longer than the field is cut, at a whole letter. Tab bars fit their texts:
`Tabs()` narrows its padding, then the texts, and `TabsEnd()` says where the bar ends, for what is drawn after it.
