/* The story's goals (pm_log.c), in the story's order.  from: the point (MenuScenarioNoGet) the party is given its say at, worked
 * out from the scripts (.work/tools/log/goals.py: the room whose script starts the event that sets the next story flag); scene:
 * that room.  A goal without a title is a stretch of scenes and fights the player only watches: the one before it stays.
 * Stretches in a row with the same title are one goal on the page.  The words are ours, written for the Log from what is said in
 * the scenes before and after (.work/tools/log/ends.txt); they name nothing the player has not met by then. */
static const Goal goals[] = {
    /* the simulator, the test of KOS-MOS */
    {1, 210, N_("The test run"), N_("The team is testing KOS-MOS in the simulator. Lead her through it and destroy the target drones.")},
    /* the tutorial's event sets flag 5 at once, so the points 2 to 4 never come (seen in route.py's first leg) */
    {5, 260, N_("The combat test"), N_("The program is running. Take KOS-MOS on through the simulator, clear the drones on the way and reach the test's checkpoint.")},
    /* the Woglinde */
    {10, 10, N_("Back to work"), N_("The test is over. Talk to the team in the lab, then head out.")},
    {12, 20, N_("Through the ship"), N_("Go on along the corridor outside the lab.")},
    {13, 30, N_("Through the ship"), N_("Keep going through the ship.")},
    {15, 40, N_("Through the ship"), N_("Go on to the hall ahead.")},
    /* the infirmary's door stays shut until Shion has the data from her room (ST0040 KickEvent 2), and its scenes play on the way
       through, no talk needed (seen in route.py's legs data to drill) */
    {19, 40, N_("The lieutenant's Realians"), N_("A lieutenant has asked Shion to look at his Realians. Get the data she needs from her room, then go to them through the hall's west door.")},
    {20, 60, N_("The lieutenant's Realians"), N_("The Realians are rejecting their new battle data. Talk to each of them and see what can be done.")},
    {21, 60, N_("The lieutenant's Realians"), N_("The Realians are seen to. Leave the infirmary; the lieutenant has a word for Shion on the way out.")},
    {22, 110, N_("Report to the bridge"), N_("Shion is late for her report on the bridge. Take the elevator up.")},
    /* her room's scene waits for the package (ST0040 entered(1): flag 7009, seen in route.py's leg catnap) */
    {23, 40, N_("The rest of the day off"), N_("The report is done, and Shion has the rest of the day off. Claim the package waiting for her at the A.G.W.S. hangar, then go back to her room.")},
    {25, 50, N_("Get some rest"), N_("Go back to Shion's room and turn in for the night.")},
    {26, -1, NULL, NULL},
    /* the Woglinde under attack */
    /* 35, 40, 49, 50 say where to go, in the words of the rooms' own people and switches (D5's partition switches, D4's
       survivor who tells of the hangar, KOS-MOS in cf0324): in play, texts that named no way on left a new player lost */
    {35, 351, N_("Escape the Gnosis"), N_("Gnosis are aboard, and Shion cannot fight them. Get away from the crew deck: when one gives chase, duck into a side room, and look for the partition switches.")},
    {36, 411, N_("Escape the Gnosis"), N_("Keep moving through the ship and stay out of the Gnosis' reach.")},
    {40, 381, N_("A way through"), N_("Debris and Gnosis block the way on. Look up the ladders, and listen to the people still here: one knows of something useful in the A.G.W.S. hangar.")},
    {41, 325, N_("A way through"), N_("Find the way into the next part of the ship.")},
    {43, 325, N_("Find a way off"), N_("Make your way through the ship toward a way off it.")},
    {49, 324, N_("Find a way off"), N_("The area ahead was wrecked in the fight with the Gnosis. KOS-MOS thinks it best to board an escape pod: find one.")},
    {50, 320, N_("Get to safety"), N_("Find an escape pod and get off the ship.")},
    {51, -1, NULL, NULL},
    /* the Pleroma */
    {103, 810, N_("Into the facility"), N_("Ziggy is on his own among U-TIC's guards. Get past them unseen and find the 100-Series Realian.")},
    {104, 840, N_("The 100-Series Realian"), N_("Search the cell blocks for the Realian U-TIC is holding.")},
    {105, 851, N_("The 100-Series Realian"), N_("Look for the Realian further into the cell block.")},
    {106, 840, N_("The master key"), N_("A master key is kept somewhere in this block. Find it and open the cell.")},
    {107, 851, N_("Out with MOMO"), N_("Get MOMO out of the cell block.")},
    {108, 851, N_("Out with MOMO"), N_("U-TIC is closing in on D Block from both sides. Keep moving.")},
    {109, 860, N_("The way out"), N_("Get through the lower passages toward a way out.")},
    {110, 820, N_("The way out"), N_("Head back up and get MOMO out of the facility.")},
    {111, -1, NULL, NULL},
    /* the Elsa */
    {115, 520, N_("Aboard the Elsa"), N_("Shion's group is aboard the Elsa now. Look around the ship and get to know the crew.")},
    {122, 620, N_("Aboard the Elsa"), N_("Look around the ship and talk to the people on board.")},
    {123, 520, N_("Aboard the Elsa"), N_("Look around the ship and talk to the crew.")},
    {124, 560, N_("The catapult deck"), N_("Something is wrong with the hatch on the catapult deck. Go down and take a look.")},
    {125, 520, N_("Report back"), N_("There was nothing wrong on the catapult deck. Go back and report.")},
    {126, -1, NULL, NULL},
    /* the Captain on the bridge (ST0516): "There's a huge reading coming from Hangar 2. It might be an enemy boss", "Hurry up and
       go fight them!"; cf0670: "The enemies are Autonomous Combat Terminals, known as Auto-Techs!" */
    {141, 740, N_("Enemies aboard"), N_("Enemies have come aboard the Elsa, and the Captain reads something huge in Hangar 2, maybe their boss. Go down and fight them off.")},
    {143, 600, N_("A tour of the Elsa"), N_("The Captain has asked Shion to show MOMO and Ziggy around the ship. The tour ends at Shion's cabin.")},
    /* the first say is at 151, already aboard (cf1780): "Our objective is the enemy mainframe" (SCE02037); cf1040: "your goal is
       the ship's bridge ... its location is currently unknown", "some areas are booby-trapped".  The traps (ST1040 KickEvent 0,
       1) start a fight at each crossing until the boxes that set them off (its broken(1), (2)) are shot, which nothing says;
       the doors' cards and switches the game's own lines point out */
    {146, 1030, N_("The battleship"), N_("Jr. is aboard the U-TIC battleship. The objective is its mainframe, on the ship's bridge, and where that is nobody knows yet."),
     N_("A trapped corridor starts a fight each time it is crossed, until the box that sets the trap off is shot.")},
    {152, -1, NULL, NULL},
    /* the Dock Colony */
    {155, 1210, N_("The Dock Colony"), N_("The Elsa has put in at a dock colony for repairs. Look around the colony.")},
    {158, 1210, N_("Find the commander"), N_("The commander has gone off alone into the colony, in uniform, and it is no place for a soldier. Go and find him.")},
    {159, 1210, N_("Find the commander"), N_("Look around the docks for the commander.")},
    {162, 510, N_("Leave the colony"), N_("The commander is back with the others. When you are done in the colony, tell the Captain on the Elsa's bridge that you are ready to leave.")},
    {163, -1, NULL, NULL},
    /* the Cathedral Ship */
    {170, 1420, N_("The Cathedral Ship"), N_("Explore the strange ship the Elsa followed through the gate.")},
    /* the way on is what the Vaporizer breaks: the box under cf1430's lift ("Something seems to be stuck underneath"), from the
       floor below, and the stone in cf1440 that holds its bridge up (ST1430 broken(1), ST1440 Uwamono 82) */
    {171, 1450, N_("Toward the center"), N_("Go deeper into the ship, toward its center."),
     N_("Where the way is blocked, look for something the Vaporizer can break: what jams a lift, a stone that holds up a floor.")},
    {173, 1510, N_("The heart of the ship"), N_("Go on to the device at the center.")},
    {175, -1, NULL, NULL},
    /* the Durandal, the Kukai Foundation */
    {303, 1850, N_("Aboard the Durandal"), N_("Look around the Durandal and meet the others.")},
    {304, 1870, N_("Aboard the Durandal"), N_("Have a look at your room. The rooms here are said to be very comfortable.")},
    {305, 1870, N_("Aboard the Durandal"), N_("Go on exploring the Durandal.")},
    {310, 1800, N_("MOMO is waiting"), N_("MOMO wants to go out. She is waiting at the shuttle launch.")},
    /* the Elsa is boarded only after a night at the hotel (ST1800, flag 7123): the party says so at her gangway */
    {311, 521, N_("The Kukai Foundation"), N_("Shion has had her night at the hotel. Go back to the Elsa.")},
    {315, -1, NULL, NULL},
    {326, 621, N_("The dive"), N_("Federation soldiers are all over the Durandal. Get to the Elsa, where the dive is being prepared.")},
    {327, -1, NULL, NULL},
    /* the Encephalon */
    {330, 2420, N_("Where are we?"), N_("Look around this place and find out where you are.")},
    {331, -1, NULL, NULL},
    {333, 2480, N_("Memories"), N_("Go on through the memories.")},
    {334, 2510, N_("Memories"), N_("Keep going and find Jr.")},
    {335, 2410, N_("Deeper in"), N_("Go on through this place.")},
    {337, 2450, N_("The door"), N_("Follow her to the door.")},
    {338, -1, NULL, NULL},
    /* the Kukai Foundation again */
    {346, 2040, N_("Back to the Foundation"), N_("The dive is over. When you are ready, take the shuttle at the Durandal's Dock Area Station over to the Foundation.")},
    {347, -1, NULL, NULL},
    {360, 2130, N_("The Gnosis attack"), N_("Gnosis are pouring into the Foundation, and residents are being left behind. Go over, get them to safety and fight the Gnosis off.")},
    {361, -1, NULL, NULL},
    {362, 1845, N_("Where is MOMO?"), N_("MOMO was left behind on the Foundation and has not come back. Take the train to the Residential Area, where the evacuees are taken in, and look for her.")},
    {363, -1, NULL, NULL},
    {373, 1210, N_("After MOMO"), N_("MOMO has been taken, and the Durandal has traced her signal. Go to the Elsa at the Dock Colony port and have the Captain take you after her.")},
    {374, 2860, N_("The Song of Nephilim"), N_("Board the Song of Nephilim.")},
    {375, 2870, N_("The Song of Nephilim"), N_("Make your way through the ship.")},
    {376, 2710, N_("The Song of Nephilim"), N_("Go on through the ship to its heart.")},
    {383, -1, NULL, NULL},
    {384, 2711, N_("The Song of Nephilim"), N_("Go on to the end of the ship.")},
    {385, -1, NULL, NULL},
    {389, 1210, N_("The Proto Merkabah"), N_("Shots from afar cannot touch the Proto Merkabah: the only way is to go in and destroy its reactor. When you are ready, go to the Elsa at the Dock Colony port.")},
    {390, 3150, N_("The Proto Merkabah"), N_("Get inside the Proto Merkabah.")},
    {391, 3170, N_("The Proto Merkabah"), N_("Fight your way to the top.")},
    {392, -1, NULL, NULL},
};

/* Rooms one door from each goal's room (.work/tools/log/near.py): many goal rooms start their event the moment they are
   entered, so the warning before a point of no return is given next door as well.  cf0680 for Hangar 2 (cf0740): the
   decks whose finds goal 141 closes begin there, and from cf0730 the way back is up a lift. */
/* A goal's first part, while its flag is clear: where the game's own talk sends the party before the goal's room */
static const Step steps[] = {
    /* SCE02040C: "I'll go get Ziggy"; the airlock (ST0520 KickEvent 2): "we have to go get Ziggy first, right?"; he is on the
       bed in cf0580, and his talk there (Talk_npc7_2) sets 7015 */
    {158, 7015, 580, N_("The commander has gone off alone into the colony, in uniform, and it is no place for a soldier. Shion is taking Ziggy along: he was seen around Cabin 1.")},
    /* cf1751: "Looks like our priority is to find our weapons", "too dangerous going unarmed!"; the box in cf1881 sets 3076 */
    /* the hotel (cf2050) sets 7123 to 2 after the night (its high bit, 7124); until then the Elsa's gangway turns the party back,
       so the place is the hotel.  ST2030: "The building with the sign that says, "OUR TREASURE" is the hotel." */
    {311, 7124, 2050, N_("Spend some time at the Foundation and stay the night at its hotel, the building with the sign that says \"OUR TREASURE\". Then go back to the Elsa.")},
    {326, 3076, 1881, N_("Federation soldiers are all over the Durandal, and it is too dangerous to go unarmed. Get the weapons back first, then go to the Elsa, where the dive is being prepared.")},
};

static const struct { short scene, room[6]; } nears[] = {
    {10, {20}}, {20, {10, 30}}, {30, {20, 40}}, {40, {30, 50, 60, 120}}, {50, {40}}, {60, {40, 140, 160}}, {110, {120}},
    {250, {240, 241}}, {260, {240, 241}}, {320, {330, 410}}, {324, {322}}, {325, {180, 330, 411, 412, 413}},
    {351, {360, 370, 381, 382, 400}}, {381, {200, 390, 411, 412, 413}}, {411, {190, 320, 321}}, {510, {520}},
    {520, {510, 530, 540, 590, 600, 610}}, {521, {511, 531, 541, 591, 601, 611}}, {560, {550, 650}}, {600, {520}},
    {620, {570, 580, 630}}, {621, {571, 581, 631}}, {740, {730, 680}}, {810, {820}}, {820, {810, 811, 830, 831, 870, 890}},
    {840, {830, 831, 850, 851, 852}}, {851, {840, 860}}, {860, {811, 830, 831, 850, 851, 852}}, {1030, {1050}},
    {1210, {520, 521, 1211, 1220, 1240}}, {1420, {1410, 1430}}, {1450, {1440, 1460, 1480}}, {1510, {1490, 1520}},
    {1800, {521, 2160}}, {1845, {1805}}, {1850, {1770}}, {1870, {1750}}, {2040, {2030, 2060}},
    {2130, {2020, 2030, 2070, 2120, 2160, 2170}}, {2410, {2440, 2450, 2510}}, {2420, {2430}}, {2450, {2410, 2550}},
    {2480, {2440, 2470, 2490, 2540, 2560}}, {2510, {2410, 2500}}, {2710, {2870}}, {2860, {521, 2870}},
    {2870, {2710, 2711, 2720, 2740, 2770, 2790}}, {3150, {3010}}, {3170, {3160}},
};
