"""How to play the game through, for the test player: what a player does at each stretch of the story besides walking it,
as data the routes read.  The level the party should have, what to buy and sell where, how to spend T.Pts, E.Pts and
S.Pts, the party and the tactics for each boss, and the errands, chests and doors on the way.

    import play_plan
    play_plan.steps(152, 197)             the steps from point 152 up to 197, in the order a player does them
    play_plan.steps(152, 197, full=False) only those the story needs (a quick run); full=True adds the 100% ones
    play_plan.level(173)                  the level the front line should have by then: {"front": n, "least": n}
    play_plan.BOSSES["cf9014"]            a boss fight by the scene it is fought in

The story points are the Log's (route.point(), pm_log.c log_point).  Names, ids, prices and figures are the game's
(.work/tools/log/plan/gamedata.py reads them from the disc's tables); the order, the levels and the tactics come from
walkthroughs and route notes, written up with their sources in .work/tools/log/play_guide.md.  Ids are packed as
PM_PACK (pm.h: category << 16 | id) so that route.shop_buy and the menu's commands take them as they are.

So far: points 146 to 197 (the U-TIC battleship's end, the Dock Colony, the Cathedral Ship and its boss, cf9014).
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

# The level the front line should have by a point: what the walkthroughs had there, and below which the fights ahead were
# lost (the test player met the Gargoyle at 14 to 16 and lost it seven times in seven).  "least": go no further below it.
LEVELS = [
    (146, {"front": 12, "least": 12}),   # Jr.'s part: he joins at 12, the Ambix fight is made for that
    (155, {"front": 14, "least": 13}),   # the Dock Colony: no fights, only the shop
    (170, {"front": 15, "least": 14}),   # into the Cathedral Ship: its first Gnosis hit for about 300
    (173, {"front": 17, "least": 16}),   # the center: Perun and Stribog on the way, the store's Gnosis in threes
    (175, {"front": 18, "least": 17}),   # the Gargoyle: walkthroughs at about 18; a challenge sets 19 as the most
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
}


# The steps, in a player's order.  point: from when it can be done (the Log's point); room: where; need: STORY or FULL.
# Optional keys: buy / sell [(packed id, count)], equip {member: [packed ids]}, spend {member: {...}}, party
# {"front": [...], "back": [...]}, boss (a key of BOSSES), keep (money to keep, G), check (what the route should look at).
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
           "point 301) has none of them: this is the only chance. Sell the Scrap Iron first",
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
}


# The bosses by the scene they are fought in.  Figures are the game's (enemies.csv); weak / resists as the U.M.N. names them.
BOSSES = {
    "cf1030": {
        "name": "Ambix", "point": 151, "hp": 1200, "level": 12, "kind": "Gnosis", "weak": [],
        "foes": [], "gives": "1,800 EXP, 62 T.Pts, 16 E.Pts, 50 S.Pts; Frame Repair Z (B-MAX Circuit rare, also stolen)",
        "party": "Jr., Mary and a soldier, all in A.G.W.S.: the story's",
        "danger": "every hit taken boosts it and it hits back (Counter-Boost); missiles and gun on all, a beam on one",
        "tactics": ["Break its boost device first with the soldier's slash, while Jr. and Mary Guard to gather AP",
                    "Then W-ACT with everyone; at about half HP it mends the device: break it again the same way"],
    },
    "cf9014": {
        "name": "Gargoyle", "point": 175, "hp": 3600, "level": 20, "kind": "Gnosis", "weak": ["Lightning", "Slash"],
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
        "levels": {"guides": 18, "most": 19},
    },
}


def steps(first, last, full=True):
    """The steps from point first to last in order; full=False leaves out what only 100% needs"""
    return [s for s in STEPS if first <= s["point"] <= last and (full or s["need"] == STORY)]


def spend(point):
    """What to spend the points on at this point: the latest plan at or before it"""
    plan = {}
    for p in sorted(SPEND):
        if point >= p:
            plan = SPEND[p]
    return plan
