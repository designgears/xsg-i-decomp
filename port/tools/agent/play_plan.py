"""How to play the game through, for the test player: what a player does at each stretch of the story besides walking it,
as data the routes read.  The level the party should have, what to buy and sell where, how to spend T.Pts, E.Pts and
S.Pts, the party and the tactics for each boss, and the errands, chests and doors on the way.

    import play_plan
    play_plan.steps(152, 197)             the steps from point 152 up to 197, in the order a player does them
    play_plan.steps(152, 197, full=False) only those the story needs (a quick run); full=True adds the 100% ones
    play_plan.level(173)                  the level the front line should have by then: {"front": n, "least": n}
    play_plan.BOSSES["cf9014"]            a boss fight: by the scene it is fought in where that is known, else by name
    play_plan.spend(330)                  what to spend T.Pts, E.Pts and S.Pts on first, member by member

The story points are the Log's (route.point(), pm_log.c log_point).  Names, ids, prices and figures are the game's
(.work/tools/log/plan/gamedata.py reads them from the disc's tables); the order, the levels and the tactics come from
walkthroughs and route notes, written up with their sources in .work/tools/log/play_guide.md.  Ids are packed as
PM_PACK (pm.h: category << 16 | id) so that route.shop_buy and the menu's commands take them as they are.

So far: points 146 to 197 (the U-TIC battleship's end, the Dock Colony, the Cathedral Ship and its boss, cf9014) and
303 to 388 (the Durandal, the Kukai Foundation, the Encephalon, the Gnosis attack, the Song of Nephilim).
"""

ITEM, KEY, WEAPON, AMMO, ACC = 1, 2, 3, 4, 5       # pm.h PM_CAT_*
CHAOS, KOSMOS, SHION, ZIGGY, MOMO, JR = 1, 2, 3, 5, 6, 7   # the game's party ids (pm_items.c, spec/items.md)
STORY, FULL = "story", "full"                      # needed by the story, or only for 100% (every chest, door, errand)


def pack(cat, n):
    return cat << 16 | n


# The things this part of the plan names: (packed id, name, price in G).  Prices are the shops' undiscounted ones.
MED_KIT = pack(ITEM, 1)
MED_KIT_S = pack(ITEM, 2)
REVIVE = pack(ITEM, 10)
CURE_ALL = pack(ITEM, 12)
NEURO_STIM = pack(ITEM, 14)        # clears "Lost" (the Gargoyle's), as Cure-All does
SCRAP_IRON = pack(ITEM, 39)        # sells for 100 G; nothing uses it
NAVY_GLOVES = pack(WEAPON, 2)      # chaos, Phys Atk +5, 240 G
METAL_ROD = pack(WEAPON, 25)       # MOMO, Phys Atk +5, 200 G
MSP89SX = pack(WEAPON, 43)         # Ziggy's missile pod (all enemies, Hit), 1,200 G
AXE11AG = pack(WEAPON, 71)         # A.G.W.S. axe, attack 20, Slash, W-ACT, 600 G
STYLISH_ARMOR = pack(ACC, 4)       # body, Phys Def +18, chaos / Shion / MOMO / Jr., 580 G
D_UNIT_V3 = pack(ACC, 12)          # body, Phys Def +20, KOS-MOS, 620 G
VOLG20 = pack(ACC, 21)             # body, Phys Def +16, Ziggy, 420 G
SPACE_HELMET = pack(ACC, 48)       # head, Phys Def +4, chaos / Shion / MOMO / Jr., 340 G
GUARD_PENDANT = pack(ACC, 77)      # teaches PDEF Guard (the Gargoyle's claw lowers Phys Def), 300 G
COAT_FIRE = pack(ACC, 34)          # chest in cf1420: Fire-20 (the Gargoyle's lance is Fire)
CLOCK_SHIELD = pack(ACC, 80)       # chest in cf1450: Slow Guard
MAGICAL_HAT = pack(ACC, 57)        # chest in cf1500: head, Phys Def +4, Lost Guard
TUNED_CIRCUIT = pack(ACC, 142)     # chest in cf1440 behind Svarozic: A.G.W.S. Agility +1
COMMANDERS_CREST = pack(ACC, 99)   # the Gargoyle's rare drop and steal: AP +1 each turn
# the middle: the Durandal's shop (6) and the shops of the Foundation and the Elsa from point 362 (11 and 12)
RIDER_GLOVES = pack(WEAPON, 3)     # chaos, +7, 160 G
PLATINUM_ROD = pack(WEAPON, 26)    # MOMO, +7, 380 G
ROOK505 = pack(WEAPON, 46)         # Jr., 800 G
WORK_GLOVES = pack(WEAPON, 4)      # chaos, +9, 80 G
MITHRIL_ROD = pack(WEAPON, 27)     # MOMO, +9, 520 G
SAIFAR45 = pack(WEAPON, 48)        # Jr., 1,200 G
LM11VX = pack(WEAPON, 87)          # A.G.W.S. lance, attack 46, Slash, W-ACT, 2,400 G
GRD20AG = pack(WEAPON, 90)         # A.G.W.S. grenades, attack 40, Fire, W-ACT, 2,000 G (Rianon Se is weak to Fire)
BATTLE_GEAR = pack(ACC, 5)         # body, +24, chaos / Shion / MOMO / Jr., 850 G
D_UNIT_V4 = pack(ACC, 13)          # body, +30, KOS-MOS, 960 G
VOLG30 = pack(ACC, 22)             # body, +28, Ziggy, 680 G
RUBY_SUIT = pack(ACC, 8)           # body, +30, 1,200 G
D_UNIT_V5 = pack(ACC, 14)          # body, +38, KOS-MOS, 1,400 G
VOLG40 = pack(ACC, 23)             # body, +36, Ziggy, 880 G
RUBY_HELMET = pack(ACC, 51)        # head, +6, 600 G

# Ethers (their ids, pm_ether.h), Tech Attacks (pm_tech.h ids: chaos 45.., KOS-MOS 53.., Shion 60.., Ziggy 76.., MOMO 83..)
# and skills (pm_skills.h) the plan names
MEDICA_ALL, MEDICA_REST, REVERT = 4, 8, 9
DOWN_FORCE, DEX_ETHER_LE = 19, 26
HEALING_DEW, LIGHTNING_WINGS = 28, 32
LIFE_SHOT, REFINE, STAR_WIND = 37, 41, 43
BODYGUARD, RECHARGE = 73, 74
HEAVENS_WRATH = 47                 # chaos: near, Slash and Lightning: both of the Gargoyle's weaknesses
R_BLADE = 53                       # KOS-MOS: near, Slash
LIGHTNING_BLAST = 60               # Shion: near, Lightning
LIGHTNING_FIST, CYCLONE = 77, 79   # Ziggy: far Lightning; near Slash
MAGIC_CASTER = 90                  # MOMO, only while Star Wind lasts: steals the rare item
PDEF_GUARD, LOST_GUARD, SLOW_GUARD, FIRE_20 = 9, 11, 14, 51
BOOST_1, JAMMING, DEX_ETHER_FA, FLAME_WINGS = 6, 7, 25, 31
MIRACLE_STAR, JUNK_BEAM, MISTY = 38, 42, 54
SPELL_RAY, THERMAL_BLAST = 61, 63   # Shion: far Beam; near Fire
X_BUSTER = 56                       # KOS-MOS: all enemies, Beam
HELL_FIRE = 82                      # Ziggy: near, Slash and Fire
STORM_WALTZ = 93                    # Jr.: all enemies, Pierce

# The level the front line should have by a point: what the walkthroughs had there, and below which the fights ahead were
# lost (the test player met the Gargoyle at 14 to 16 and lost it seven times in seven).  "least": go no further below it.
LEVELS = [
    (146, {"front": 12, "least": 12}),   # Jr.'s part: he joins at 12, the Ambix fight is made for that
    (155, {"front": 14, "least": 13}),   # the Dock Colony: no fights, only the shop
    (170, {"front": 15, "least": 14}),   # into the Cathedral Ship: its first Gnosis hit for about 300
    (173, {"front": 17, "least": 16}),   # the center: Perun and Stribog on the way, the store's Gnosis in threes
    (175, {"front": 18, "least": 17}),   # the Gargoyle: walkthroughs at about 18; a challenge sets 19 as the most
    # From here the levels are estimates: one or two below the most a challenge allows for each boss (Tiamat 27, Gigas 31,
    # Rianon Se 34, Simeon 37, Ein Rugel and Doppelwogel 39), and the chart's 20 before the Encephalon's forest
    (303, {"front": 19, "least": 18}),   # the Durandal and the Foundation: no forced fights
    (330, {"front": 21, "least": 20}),   # the Encephalon
    (337, {"front": 25, "least": 22}),   # Tiamat
    (360, {"front": 29, "least": 27}),   # the Gnosis attack: Wyrm, the two Gigas, Mintia (if MOMO leads)
    (375, {"front": 32, "least": 30}),   # the Song of Nephilim
    (376, {"front": 33, "least": 31}),   # Rianon Se
    (380, {"front": 36, "least": 34}),   # Simeon
    (384, {"front": 38, "least": 36}),   # Ein Rugel and Doppelwogel
]


def level(point):
    """The level the front line should have at this point of the story"""
    want = LEVELS[0][1]
    for p, lv in LEVELS:
        if point >= p:
            want = lv
    return want


# Where to train when below the level: rooms with fights the party wins and that give much for each
TRAIN = {
    170: "cf1450's lower part, between its doors to cf1440 and cf1460 (route_hunt.train): Gnosis in twos and threes; the "
         "groups of five Fairies (180 HP each, weak to Pierce, they absorb Lightning) give 500 EXP and Ether Packs",
    330: "the Encephalon's forest, before the church: the chart's place to reach 20",
    360: "come to the attack at the level, trained in the Encephalon (until 346); whether the attacked city's Gnosis come "
         "back when a room is entered again is not checked yet",
    375: "the Song of Nephilim's towers (whether their fights come back is not checked yet)",
}


# The steps, in a player's order.  point: from when it can be done (the Log's point); room: where; need: STORY or FULL.
# Optional keys: buy / sell [(packed id, count)], equip {member: [packed ids]}, spend {member: {...}}, party
# {"front": [...], "back": [...]}, boss (a key of BOSSES), keep (money to keep, G), check (what the route should look at).
# room None: a place the sources name without its scene.  The points of the Song of Nephilim's bosses are guesses from
# the Log's goals (375 to 384).
STEPS = [
    # ---- the U-TIC battleship's end (Jr., Mary, a soldier)
    {"point": 146, "room": "cf1110", "need": FULL,
     "do": "Open the door the U-TIC Card opens (the fifth passage) before the Ambix fight, and take Decoder 16 from its chest. "
           "On the PS2 the card used after the story has moved on hangs the game (a known fault of the original), so this "
           "is the only safe time; Segment Address 16 (Stim DX) on the Woglinde needs the decoder",
     "check": "whether the port hangs when the card is used after point 152 (the Log keeps the room open later)"},
    {"point": 146, "room": "cf1070", "need": FULL, "do": "Segment Address 11 (Decoder 11 from the Pleroma): Coat·Ice"},
    {"point": 146, "room": "cf1060", "need": FULL, "do": "The chests: Tech Upgrade Z, Ether Upgrade S (and the rest of "
                                                             "cf1040 to cf1090: Upgrades A, Cure-All, Frame Repair A)"},
    {"point": 151, "room": "cf1030", "need": STORY, "boss": "cf1030",
     "do": "Fill Jr.'s HP first: nobody in this fight can heal him"},
    # ---- the Dock Colony (points 155 to 162)
    {"point": 158, "room": "cf1240", "need": STORY,
     "do": "The colony's shop (shop 4). Its weapons and armor are sold nowhere else, and the colony's later shop (from "
           "point 301) has none of them: this is the only chance (the Durandal sells better ones from 303, so only the "
           "Cathedral Ship needs them, and 100% for having had each). Sell the Scrap Iron first",
     "sell": [(SCRAP_IRON, 99)],
     "buy": [(STYLISH_ARMOR, 3), (D_UNIT_V3, 1), (VOLG20, 1), (MSP89SX, 1), (NAVY_GLOVES, 1), (METAL_ROD, 1),
             (GUARD_PENDANT, 3), (SPACE_HELMET, 3), (AXE11AG, 2), (REVIVE, 10), (NEURO_STIM, 6)],
     "equip": {SHION: [STYLISH_ARMOR, SPACE_HELMET], CHAOS: [STYLISH_ARMOR, SPACE_HELMET, NAVY_GLOVES],
               MOMO: [STYLISH_ARMOR, SPACE_HELMET, METAL_ROD], KOSMOS: [D_UNIT_V3], ZIGGY: [VOLG20, MSP89SX]},
     "keep": 4700,   # with the Cathedral Ship's 1,300 G in chests: the 6,000 G the Durandal's investment mail asks for
     "check": "the A.G.W.S. tuning: the next frame and generator (VX01-F03 / G03, AG02-F03 / G03) for the units owned, "
              "if the money allows after the list; the A.G.W.S. axes go on the AG-02 for the Gargoyle"},
    {"point": 158, "room": "cf1240", "need": FULL,
     "do": "Talk to Tom in the shop and hear out the story of his doll: a choice at the Kukai Foundation later needs it"},
    {"point": 158, "room": "cf1270", "need": FULL,
     "do": "Segment Address 2, behind the shop: Robot Part Body (its decoder comes later; the room stays open)"},
    {"point": 158, "room": "cf1220", "need": FULL,
     "do": "The clinic: talk to everyone (Luty; the woman outside asks for a Fish Detector, an errand of the Kukai "
           "Foundation)"},
    {"point": 162, "room": "cf0510", "need": STORY,
     "do": "Before telling the Captain to leave: the shopping done, and saved. Leaving closes the colony until point 303"},
    # ---- the Cathedral Ship (points 170 to 175)
    {"point": 170, "room": "cf1420", "need": FULL, "do": "Chest: Coat·Fire (Fire-20)"},
    {"point": 170, "room": "cf1410", "need": FULL, "do": "Chests: Nightwalker (head, Sleep Guard), Bio Sphere, Antidote"},
    {"point": 171, "room": "cf1440", "need": FULL,
     "do": "Svarozic (1,500 HP, weak to Ice and Slash, absorbs Fire) guards the chest with the Tuned Circuit; break the "
           "object on the stairs for the bridge to it. Drops Tech Upgrade S (Z rare)"},
    {"point": 171, "room": "cf1450", "need": FULL,
     "do": "With MOMO walking the field: the shelf at the top of the stairs glows; examined, MOMO learns Star Wind (Ether) "
           "and Magic Caster (Tech), which steal the Gargoyle's Commander's Crest",
     "check": "the room: the chart puts the shelf in the city streets before the store"},
    {"point": 171, "room": "cf1460", "need": STORY,
     "do": "The store: Perun (1,500 HP, weak to Spirit and Slash, absorbs Beam and Lightning) stands in the way. The "
           "garden's Hydra gives Decoder 15 when beaten; the Flower Seed lies beyond it (Luty's flower: FULL)"},
    {"point": 171, "room": "cf1470", "need": FULL,
     "do": "The store's back rooms: 100, 200 and 500 G, Med Kit MAX, Med Kit DX, Upgrades A; Segment Address 13 is at the "
           "back (Samurai Heart, its decoder comes later; the ship is in the simulator from point 301)"},
    {"point": 171, "room": "cf1450", "need": FULL,
     "do": "The ring round the center: Stribog (1,500 HP, weak to Fire and Slash, absorbs Ice) guards the chest with "
           "Decoder 9; Clock Shield, Rejuvenator, 500 G, Revive, Cure-All"},
    {"point": 173, "room": "cf1500", "need": STORY,
     "do": "The office between the lift hall's floors (on the way to its safeties): Magical Hat (Lost Guard) and Frame "
           "Repair Z. A quick run takes the hat too: Shion wears it against the Gargoyle"},
    {"point": 173, "room": "cf1540", "need": FULL,
     "do": "Segment Address 9 (Decoder 9 from Stribog's chest): Robot Part Left Arm, the Professor's errand"},
    {"point": 173, "room": "cf1490", "need": STORY,
     "do": "Before the lift up from the hall: the level (TRAIN: back in cf1450 is the nearest) and the points (SPEND). "
           "The ship's save points do not heal: Ethers and Ether Packs do"},
    {"point": 173, "room": "cf1510", "need": STORY, "boss": "cf9014", "party": {"front": [SHION, CHAOS, MOMO],
                                                                                "back": [KOSMOS, ZIGGY]},
     "equip": {SHION: [MAGICAL_HAT, GUARD_PENDANT], CHAOS: [GUARD_PENDANT], MOMO: [GUARD_PENDANT, COAT_FIRE]},
     "do": "The Gargoyle (BOSSES['cf9014']), behind the door at the foot of the inner lift. Save at the foot, HP and EP "
           "full, the party and its equipment set first"},
    # ---- the way to the Durandal (176 to 197): scenes, then ev3000
    {"point": 176, "room": None, "need": FULL,
     "do": "Keep 6,000 G for the investment mail in the Durandal's hangar (point 303 on): the best answer pays 12 times"},
    # ---- the Durandal (points 303 to 310)
    {"point": 303, "room": None, "need": STORY,
     "do": "The investment mail in the hangar's waiting room: 6,000 G. Shijima pays 72,000 G, Hamilton 48,000 G, Alkimia "
           "24,000 G and F-BSHOT. Shijima when KOS-MOS already has F-BSHOT (from the earlier supply mail), else Alkimia. "
           "The money comes by mail after MOMO is found in the park; save before answering",
     "keep": 6000},
    {"point": 303, "room": "cf1880", "need": STORY,
     "do": "The Durandal's shop (shop 6), after the investment: its armor is the next step up from the Dock's",
     "buy": [(BATTLE_GEAR, 4), (D_UNIT_V4, 1), (VOLG30, 1), (RIDER_GLOVES, 1), (PLATINUM_ROD, 1), (ROOK505, 1),
             (REVIVE, 5)],
     "equip": {SHION: [BATTLE_GEAR], CHAOS: [BATTLE_GEAR, RIDER_GLOVES], MOMO: [BATTLE_GEAR, PLATINUM_ROD],
               JR: [BATTLE_GEAR, ROOK505], KOSMOS: [D_UNIT_V4], ZIGGY: [VOLG30]},
     "check": "ROOK505 takes RK280 rounds (400 G, the same shop): Jr.'s old gun may be the better one until then"},
    {"point": 303, "room": "cf1860", "need": FULL,
     "do": "The armory, opened by the Armory Key from cf1870's chest: MSS540 and Decoder 5 (Segment Address 5, in the "
           "Encephalon)"},
    {"point": 303, "room": None, "need": FULL,
     "do": "The Game Room's chest: the Casino Passport. In the park, the Pink Bug's story (ask for it, don't break it) "
           "leads to Decoder 1 (Segment Address 1 is on the roof of the Foundation's inn)"},
    # ---- the Kukai Foundation, first visit (314 to 326)
    {"point": 314, "room": None, "need": FULL,
     "do": "On the private beach, the snake charmer's mail wants a reply at once: \"Durandal\""},
    {"point": 314, "room": None, "need": FULL,
     "do": "The errands before the night at OUR TREASURE (sleeping moves the story on): the Robot Academy's quiz (five "
           "right: PM Card C); the Fish Detector (2F of the dry cleaner's, a white suit) for the woman outside the Dock "
           "clinic, then fishing on the beach for the Engagement Ring, which the bar's sad woman pays with Decoder 8; "
           "Segment Address 3 behind the dry cleaner's dresser (its decoder comes from the Encephalon); Tom's doll story "
           "comes back as a choice here"},
    {"point": 314, "room": "cf2040", "need": FULL,
     "do": "The Foundation's chests: Wooden Idol (cf2040), Swimsuit (cf2050), Battle Gear (cf2200), Rune Crystal "
           "(cf2240), Decoder 13 (cf2070 / cf2210, the bakery's roof: Segment Address 13 is in the Cathedral Ship, by "
           "the simulator)"},
    {"point": 314, "room": "cf2120", "need": STORY,
     "do": "The A.G.W.S. shop (shop 8): the 04 frames and generators for the units in use. Only if a boss plan uses "
           "A.G.W.S. before point 362"},
    # ---- the Encephalon (330 to 346)
    {"point": 330, "room": None, "need": STORY,
     "do": "Train to 20 before the church (TRAIN). Spend the points (SPEND) before Tiamat: Jr. should have Storm Waltz"},
    {"point": 330, "room": "cf2510", "need": FULL,
     "do": "Decoder 3 in Bunnie's house: lure her out with an S. Carrot Juice on the stump (the forest's four carrots), "
           "then go in unseen. Decoder 12 (cf2480, the waterway's chest), PM Card D (cf2490), PM Card E (cf2470)"},
    {"point": 330, "room": "cf2570", "need": FULL,
     "do": "Segment Address 5 (Decoder 5 from the Durandal's armory): Double Buster. Segment Address 15, by the subway's "
           "gate (Decoder 15 from the Cathedral Ship's Hydra): Angel Ring (cf2580). Parts of the Encephalon close at "
           "337 and the rest at 346"},
    {"point": 330, "room": "cf2420", "need": FULL,
     "do": "The Encephalon's chests: Ruby Helmet and Coat·Sword (cf2420), Blade Soul (cf2460), Blue Topaz (cf2500), Veil "
           "and Red Topaz (cf2530), Venom Block (cf2540), Star Hat (cf2550), Defense Shield and Guard Cleaner (cf2560)"},
    {"point": 337, "room": None, "need": STORY, "boss": "tiamat",
     "do": "Tiamat, after the church: save there, Feb heals the party"},
    # ---- the Foundation again, and the Gnosis attack (346 to 373)
    {"point": 346, "room": None, "need": FULL,
     "do": "Anything left of the first visit's errands: the Foundation closes from 360 to 373 but for the attacked city"},
    {"point": 360, "room": None, "need": FULL,
     "do": "The attack: get all 13 residents to safety (Iron Man, OUR TREASURE, East 6, the laundry, the bakery) for "
           "the full result; the safe in OUR TREASURE (its code is given in the game); the Wyrm flees, so beat it the "
           "first time it is met (the enemy book); with MOMO walking the field Mintia appears (BOSSES['mintia']: her "
           "Dark Scepter is only to be had here)"},
    {"point": 360, "room": None, "need": STORY, "boss": "gigas",
     "do": "The two Gigas, after the rescue"},
    {"point": 362, "room": "cf2050", "need": STORY,
     "do": "The Foundation's shop from point 362 (shop 11; also the Dock's from 362 and the Elsa's from 372): the gear for "
           "the Song of Nephilim. Its A.G.W.S. shop (12): LM11VX and GRD20AG, the 05 frames",
     "buy": [(RUBY_SUIT, 4), (D_UNIT_V5, 1), (VOLG40, 1), (RUBY_HELMET, 4), (WORK_GLOVES, 1), (MITHRIL_ROD, 1),
             (SAIFAR45, 1), (GRD20AG, 2)],
     "equip": {SHION: [RUBY_SUIT, RUBY_HELMET], CHAOS: [RUBY_SUIT, RUBY_HELMET, WORK_GLOVES],
               MOMO: [RUBY_SUIT, RUBY_HELMET, MITHRIL_ROD], JR: [RUBY_SUIT, RUBY_HELMET, SAIFAR45],
               KOSMOS: [D_UNIT_V5], ZIGGY: [VOLG40]}},
    {"point": 362, "room": None, "need": FULL,
     "do": "After the attack: the three finds that come back (the Iron Man bar, a dumpster, the dry cleaner's desk); "
           "take them before Captain Matthews takes the Elsa out (373)"},
    # ---- the Song of Nephilim (375 to 388)
    {"point": 375, "room": "cf2760", "need": FULL,
     "do": "The towers' finds: Decoder 14 (cf2760, tower 1's 5th floor), Decoder 17 (cf2830, tower 3's 3rd floor; Field "
           "Ring there too), Decoder 2 from the Asura 27 fight (tower 2's 3rd floor), Neo Armor α (cf2770), "
           "Defibrillator Vest and Neo Armor β (cf2790), Cross and Soldier's Honor (cf2800); Segment Address 12 "
           "(Decoder 12 from the Encephalon): W Hammer Rod (cf2810). The ship closes at 389"},
    {"point": 376, "room": None, "need": STORY, "boss": "rianon_se", "do": "Rianon Se (tower 2's first floor)"},
    {"point": 380, "room": None, "need": STORY, "boss": "simeon", "do": "Simeon, in Albedo's game room"},
    {"point": 384, "room": None, "need": STORY, "boss": "ein_rugel", "do": "Ein Rugel, then Doppelwogel"},
]


# What to spend the points on first, in this order, until they run out.  "tech": (tech, what): "speed" makes it HI
# (it goes in a HI slot, the first press of a turn), "wait" one step less, "level" one level; "ether": learn, set, or
# pass on (a known Ether given to another member costs half its price); "skill": learn from the equipped accessory with
# S.Pts and set.  Whatever is left of the T.Pts goes on HP, then STR (grow.spend does that).
SPEND = {
    170: {
        CHAOS: {"tech": [(HEAVENS_WRATH, "speed"), (HEAVENS_WRATH, "wait"), (HEAVENS_WRATH, "level")],
                "ether": [HEALING_DEW, LIGHTNING_WINGS], "skill": [PDEF_GUARD]},
        SHION: {"tech": [(LIGHTNING_BLAST, "speed"), (LIGHTNING_BLAST, "level")],
                "ether": [MEDICA_ALL, MEDICA_REST, REVERT], "skill": [LOST_GUARD, PDEF_GUARD]},
        MOMO: {"tech": [(MAGIC_CASTER, "speed")], "ether": [STAR_WIND, LIFE_SHOT, REFINE, ("from", SHION, MEDICA_ALL)],
               "skill": [PDEF_GUARD]},
        KOSMOS: {"tech": [(R_BLADE, "speed"), (R_BLADE, "level")], "ether": [DOWN_FORCE, DEX_ETHER_LE]},
        ZIGGY: {"tech": [(CYCLONE, "speed"), (LIGHTNING_FIST, "level")], "ether": [RECHARGE, BODYGUARD]},
    },
    # the Encephalon and Tiamat: Shion and Jr. are its forced pair
    330: {
        SHION: {"tech": [(SPELL_RAY, "speed"), (SPELL_RAY, "level")], "ether": [BOOST_1, MEDICA_ALL, REVERT]},
        JR: {"tech": [(STORM_WALTZ, "speed"), (STORM_WALTZ, "level")], "ether": [MISTY]},
        MOMO: {"tech": [(MAGIC_CASTER, "level")], "ether": [MIRACLE_STAR, ("from", SHION, MEDICA_ALL)]},
        CHAOS: {"tech": [(HEAVENS_WRATH, "level")], "ether": [FLAME_WINGS]},
        ZIGGY: {"tech": [(HELL_FIRE, "speed")]},
    },
    # the Song of Nephilim: Fire for Rianon Se, Ethers and anti-Mech ones for Simeon, Misty for Ein Rugel's spells
    362: {
        KOSMOS: {"tech": [(X_BUSTER, "speed")], "ether": [DEX_ETHER_FA]},
        SHION: {"tech": [(THERMAL_BLAST, "speed"), (THERMAL_BLAST, "level")], "ether": [JAMMING]},
        MOMO: {"ether": [JUNK_BEAM, MIRACLE_STAR]},
        ZIGGY: {"tech": [(HELL_FIRE, "level")]},
    },
}


# The bosses: by the scene they are fought in where that is known, else by name.  Figures are the game's (enemies.csv);
# weak / resists as the U.M.N. names them.  "most": the highest level a challenge allows for the fight (a measure of it,
# not a target).
BOSSES = {
    "cf1030": {
        "name": "Ambix", "point": 151, "hp": 1200, "most": 12, "kind": "Gnosis", "weak": [],
        "foes": [], "gives": "1,800 EXP, 62 T.Pts, 16 E.Pts, 50 S.Pts; Frame Repair Z (B-MAX Circuit rare, also stolen)",
        "party": "Jr., Mary and a soldier, all in A.G.W.S.: the story's",
        "danger": "every hit taken boosts it and it hits back (Counter-Boost); missiles and gun on all, a beam on one",
        "tactics": ["Break its boost device first with the soldier's slash, while Jr. and Mary Guard to gather AP",
                    "Then W-ACT with everyone; at about half HP it mends the device: break it again the same way"],
    },
    "cf9014": {
        "name": "Gargoyle", "point": 175, "hp": 3600, "most": 19, "kind": "Gnosis", "weak": ["Lightning", "Slash"],
        "foes": [{"name": "Oudogogue", "count": 2, "hp": 1000, "weak": ["Slash"],
                  "does": "heals the Gargoyle (about 600) and hits the whole party"}],
        "gives": "7,400 EXP, 140 T.Pts, 120 E.Pts, 60 S.Pts; Silver Crown (Max EP +15%), Commander's Crest rare (25%); "
                 "each Oudogogue 800 EXP, 50 T.Pts, 50 E.Pts, Frame Repair A (Z rare)",
        "party": "Shion, chaos and MOMO in front (Medica All on all three), KOS-MOS and Ziggy behind; MOMO may take the AG-02 "
                 "with two AXE11AG and the Tuned Circuit",
        "danger": "attacks on the whole party from all three (about 100 to 130 each); Hell Lance (Fire, 150 to 200 on one); "
                  "Obsidian Claw lowers Phys Def; the Gargoyle casts Lost (no Ethers: Neuro Stim or Cure-All, the healer "
                  "first)",
        "tactics": ["Kill the two Oudogogues first: chaos's Heaven's Wrath (Slash), they have 1,000 HP and heal the boss",
                    "Then steal the Commander's Crest with MOMO's Magic Caster (Star Wind first)",
                    "Then Heaven's Wrath and W-ACT on the Gargoyle; Shion casts Medica All whenever two are below half",
                    "Boost the healer when the whole party is low; never attack from the critical slot (the flame) when a "
                    "turn of healing is due",
                    "KOS-MOS's Down Force lowers its Phys Atk if she is in front"],
    },
    "tiamat": {
        "name": "Tiamat", "point": 337, "hp": 6400, "most": 27, "kind": "Gnosis", "weak": [], "foes": [],
        "gives": "15,600 EXP, 180 T.Pts, 160 E.Pts, 120 S.Pts; B-MAX Circuit, Revenge Power rare (10%)",
        "party": "Shion and Jr. (the story's), MOMO third for the steal",
        "danger": "Ruin Earth, on the whole party, comes right after Shion's turn; it has to be beaten twice (it heals once)",
        "tactics": ["Shion's first turns: Boost 1 on Jr. and MOMO",
                    "Keep a Boost ready to act before Ruin Earth when it is next after Shion",
                    "Jr. after Shion, Spell Ray after Jr.; MOMO steals the Revenge Power with Magic Caster"],
    },
    "gigas": {
        "name": "Gigas", "point": 360, "hp": 2800, "most": 31, "kind": "Gnosis", "weak": [],
        "foes": [{"name": "Gigas", "count": 2, "hp": 2800, "weak": [],
                  "does": "one of them KOs a member outright at low HP"}],
        "gives": "each 7,800 EXP, 120 T.Pts, 100 E.Pts, 60 S.Pts; Spirit, Soul rare (50%)",
        "party": "chaos and MOMO in front (the chart), with Shion healing",
        "danger": "two at once, STR 100 each; the one with the KO Ether",
        "tactics": ["Kill the one that casts the KO Ether first", "chaos's Heaven's Wrath on each; Medica All between"],
    },
    "mintia": {
        "name": "Mintia", "point": 360, "hp": 7777, "most": 40, "kind": "Gnosis", "weak": [], "foes": [],
        "optional": True,
        "gives": "22,000 EXP, 12,000 G, 160 T.Pts, 240 E.Pts, 200 S.Pts; Penguin Rod, Craft Apron rare (10%); MOMO's "
                 "Dark Scepter (only here)",
        "party": "MOMO must walk the field in the attacked city for her to appear",
        "danger": "fast (AGL 18, DEX 80, EVA 50); Beam, Lightning, Fire and Ice do half",
        "tactics": ["Physical and Spirit attacks", "She is there only while the attack lasts (360 to 373): save first"],
    },
    "rianon_se": {
        "name": "Rianon Se", "point": 376, "hp": 5600, "most": 34, "kind": "Gnosis", "weak": ["Fire"], "foes": [],
        "gives": "20,000 EXP, 160 T.Pts, 160 E.Pts, 40 S.Pts; Boost Pack, Shield Armor rare (10%)",
        "party": "Jr. and MOMO (the chart) with a Fire attacker: Ziggy (Hell Fire), Shion (Thermal Blast) or KOS-MOS "
                 "(Dex Ether Fa); A.G.W.S. with GRD20AG",
        "danger": "Ice does nothing to it",
        "tactics": ["Boost 1 on two members first", "Fire on every turn: Hell Fire, Thermal Blast, Flame Wings, GRD20AG"],
    },
    "simeon": {
        "name": "Simeon", "point": 380, "hp": 8400, "most": 37, "kind": "Mech", "weak": [], "foes": [],
        "gives": "32,000 EXP, 220 T.Pts, 200 E.Pts, 180 S.Pts; B-MAX Circuit, Fast Circuit 25 rare (25%)",
        "party": "Ether users: MOMO, Shion, KOS-MOS",
        "danger": "VIT 100 (physical hits do little); the four elements do half; a big attack (Aird E) on the member the "
                  "camera zooms in on",
        "tactics": ["Non-elemental Ethers (Miracle Star) and Spirit; Junk Beam and Jamming to slow it",
                    "Guard with the member the camera singles out before Aird E"],
    },
    "ein_rugel": {
        "name": "Ein Rugel", "point": 384, "hp": 3600, "most": 39, "kind": "Gnosis", "weak": [],
        "foes": [{"name": "Doppelwogel", "count": 1, "hp": 4400, "weak": [],
                  "does": "the next fight: Beam and Lightning do a quarter, EVA 60"}],
        "gives": "Ein Rugel 24,000 EXP, Master's Pendant rare (10%, steal it); Doppelwogel 24,000 EXP, Samurai Heart, "
                 "Gemini Clock rare (10%)",
        "party": "Jr. (Misty), MOMO (Star Wind and Magic Caster), Shion healing",
        "danger": "Confusion, Stop and Sleep (the guards a guide sets for it); Lightning and Ice do a quarter to Ein Rugel",
        "tactics": ["Misty on it first to stop its spells", "MOMO steals the Master's Pendant",
                    "Doppelwogel: no Beam or Lightning"],
    },
}


def steps(first, last, full=True):
    """The steps from point first to last in order; full=False leaves out what only 100% needs"""
    return [s for s in STEPS if first <= s["point"] <= last and (full or s["need"] == STORY)]


def spend(point):
    """What to spend the points on at this point, member by member: the latest plan's picks first, then those of the
    plans before it (a pick already bought is the caller's to skip)"""
    plan = {}
    for p in sorted((p for p in SPEND if p <= point), reverse=True):
        for who, kinds in SPEND[p].items():
            for kind, picks in kinds.items():
                have = plan.setdefault(who, {}).setdefault(kind, [])
                have += [x for x in picks if x not in have]
    return plan
