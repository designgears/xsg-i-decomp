# UI inventory: what (a)-(c) do not cover

Already captured: (a) end_print.c display list (PrintFunc/PrintFlush ids 0-17) + e_message.c eMessageDrawType01,
(b) TWIN_draw2 + EW_drawComoponent (field dialog), (c) ov01/menu.c menuPlStatPut/menuBatObjDraw/
menuKeyGuideDisp/objDmgNumDraw + battle_init.c monsNameDisp.

How to read this: "print list" means it goes through endPrintExtFunc, so (a) should already cover
the menu screens in main/menu_*.c, file.c (save/load), ether_tree.c, menu_shop.c, e_battle_win_open.c
(eBattleWin* item/ether battle windows, WindowDX/WindowSP), umn_procurator.c, umn_guno_data_base_get.c,
tsk_umn_{mail,plugin,simulation}_pas.c, task_umn_top_win.c and part of seisan. Rows below are draws that
**skip** the print list, or are only partly in it.

Draw-system key: FONT = direct xglFontPrint/xglFontPrintf/xglFontPrintDirectOT (font queue);
FONT-EXT = xglFontPrintExtFunc(callback) that pushes raw VIF/GS data into the font queue;
GS = raw sceVif1PkAddDirectDataN / GIF packets; GR = ov01 gr_gp_init.c grOpenSpr/grPutSpr/menuStatSprite;
EPD = end_print "direct" helpers called outside the list (endPrintDirectLine/Circle/Ribbon/FrameCopy,
endBackTexDraw); EW = EW widgets via twsys; XRG = ov12's own XrgPaint2D painter.

## Table

| # | Screen (player-facing) | Entry fn (file:line) | Draw system | Shows | How to reach |
|---|---|---|---|---|---|
| 1 | Choice / question menu (Yes/No, branch choices, scripted menus) | TMENU_create twsys_init.c:1735, TMENU_init :1597, TMENU_updateDefault :2060, TMENU_drawDefault :2408; Java side menu_2.c:150 (Java_xeno_util_Menu_create__) | EW (frame widget 1, cursor/sprite 5, labels 7/9/10; built at twsys_init.c:1667-1724); query lines via TMENU_addQuery :1823 / TMENU_addQuery2 tslider_create.c:164 | Window frame, optional query text (24px/line), item list, cursor | Any event choice in the field (scripts call xeno.util.Menu). Debug: SCRIPT_debugMenu script.c:1990, DB_vmSwitch script.c:1521 |
| 2 | Scene / caption window (the "Scene" message variant of TWIN) | TWIN_initScene tslider_create.c:285, TWIN_drawScene2 twsys_init.c:1383, TWIN_popScene :925; created at scene_1.c:57 and window.c:171 (kind 1) | EW, but its own draw routine, not TWIN_draw2 | Text window positioned per scene, used by Java scene "msg" field | Event scenes that use a Scene object. UNCERTAIN which events use kind 1 instead of kind 0 (CF) |
| 3 | Item-get popup ("Obtained X") | CreateEvtItemGetTask create_evt_item_get_task.c:257, taskItemGet :114 / taskEvtItemGet :237 -> createItemGetWin tslider_create.c:295 (TWIN_create2 + TWIN_initCF) | TWIN/EW through TWIN_draw2, so probably covered by (b); check its layout/position flags | Item name from GetItemName :286, count | Open a treasure box / pick up a field item symbol (MAP_updateUnitItemBox :593) |
| 4 | Numeric slider window | TSLIDER_create tslider_create.c:19, TSLIDER_drawDefault :137 | TWIN frame (EW) + FONT (xglFontPrintf of full-width digits :160) | Right-aligned number | Only used by debug stage select DB_stageSelect script.c:1612 (UNCERTAIN whether any shipped script uses it) |
| 5 | Pause screen | GameModePause game.c:2040 -> PauseMenu game_pause_disp.c:45; GamePauseDispBG :78, GamePauseDispCf :83, GamePauseDispEvent :90 | FONT-EXT (DrawShadow :6 = screen dim, DrawCredit :11 = textured credit/logo quad as GS) + FONT centered text (:85, :93, :95) | Darkened screen, "PAUSE" string, 2-line event-pause message, credit image | START during field/event (pad 0x800). The pause_mode switch picks the variant |
| 6 | Game Over / continue question | GameOver game_over.c:264, GameEnd :165, DrawBack :91, DrawImage :76, copyframe :116 | GS (frame-copy back image + alpha fade) + FONT at (32,32) | Frozen frame fading out; GameEndQuestion :226 / GameEndSaveQuestion :212 prompt | Party wiped in battle |
| 7 | Intermission screen | Intermission game_over.c:344 (text :386) | GS + FONT | Message D_004C0738 (UNCERTAIN: chapter-break / end-of-disc save prompt) | Called from scripts at story breaks (UNCERTAIN) |
| 8 | Disc change ("Insert disc 2") | GameDiskChange game_disk_change.c:93, drawbg :51 | GS bg + FONT (:134-140) | Disc-swap message, status line per tbl_4[], bottom prompt | Story point that switches discs (or tray opened) |
| 9 | Movie subtitles / skip prompt | GameMpeg2Play game_movie.c:280; caption parser caption_nextline :174, caption_getparam :197, caption_convert :259 | FONT: xglFontPrint(64,317)+xglFontPrintDirect(text) :351-352; skip prompt (96,200) :357 | Timed caption lines from caption file; skip confirm | Any FMV (GameMoviePlay :153) |
| 10 | Battle results (EXP / EP / SP, items, level ups, time bonus) | SeisanInit seisan_count_init1.c:1551, SeisanMain :1475, SeisanDisp :1481, tasks tskSeisanStatus :861, tskSeisanItem :541, tskSeisanButton :459, SeisanTimeEx :377, SeisanFadeMain :1274 | Mixed: print list (sprites/numbers) + FONT (:628 ordinal, :635 quantity, :1248/:1262 labels) + EPD (endPrintDirectRibbon :1486, FrameCopy :1718, endBackTexDraw :1720) | Per-character portraits, counting numbers, learned skills/ether (subSeisanHissatuCheck :1328, subSeisanEtherCheck :1356), item list, button prompt | Win any battle |
| 11 | Menu background blur/backdrop (all main menus, save/load, shop) | window_tex_load.c:504/562/608/836; file.c:3543 (endBackTexDraw), :3631; menu_shop.c:4403/4502; seisan :1718 | EPD (frame copy of the 3D scene + tinted back texture) | Blurred/darkened game frame behind menus | Open any menu. Needed for faithful backdrop, not a widget |
| 12 | Character menu 3D extras (status lines, spotlight circle) | tskCharLineField menu_para_pt_rate_get.c:4203 (endPrintDirectLine :4334/:4350), tskCharSpotLight :4356 (endPrintDirectCircle :4429); top menu menu_top_command_check.c:617-660 | EPD direct lines/circle | Animated lines/spotlight under character models | Main menu > Status/Character |
| 13 | Title screen | Title ov02/title.c:336 (particles :259, mipmap :93, copyframe :33) | GS (JPEG bg decoded via xglJpegDecode, particle sprites, TestEnv packets); no font calls | Title art, particles; options look baked into image + GS highlight (UNCERTAIN) | Boot, after logos. Load -> MenuFileMain(1) title.c:311 (file.c, print list = covered) |
| 14 | Boot logos + memory-card / HDD check messages | LogoFirst / logo flow ov02/logo.c:56-155; BootDisplay boot_display.c:6 | FONT at (0x10,0x40) + DirectOT | "No memory card", "no save data/insufficient space", continue prompts (D_00A10D30, D_00A11158, D_00A112F0...) | Boot without card / with a full card |
| 15 | HDD install screen | TitleHddInstall ov02/title_hdd_install.c (:45, :107, :149-171, :261, :309) | FONT + xglFontPrintf progress (:152/:156) + GS | Install title, progress %, size, errors | Title with PS2 HDD present (JP-only feature) |
| 16 | HDD message | xgl_hdd.c:82 | FONT | HDD status message | HDD error paths |
| 17 | UMN interface overlay (glow/scanline when entering UMN) | UmnInterface2Main ov02/umn_interface2.c:250, DrawUmnInterface2 | FONT-EXT -> GS quads (:241) | Fading interface frame effect | Open the UMN (save point/terminal) |
| 18 | UMN frame/backdrop | UmnMain tsk_umn_object_task_main.c:180, UmnMain2 :280 (FrameCopy :184-333) | EPD | Backdrop behind UMN top/mail/plugin/simulation screens (those screens themselves = print list) | UMN terminal |
| 19 | UMN Database / encyclopedia pages | tyaUmlDatabaseMain ov02/tya_uml.c:790, tyaUmlDispMain :463, tyaUmlDispType3 :442, disp_index :736 | FONT (:452-456, :742-749) + FONT-EXT GS images (:450/:457, texture_trans :286) | Database entry text (UML markup parsed :87-139), index list, embedded images | UMN > Database (also Guno database: umn_guno_data_base_get.c, print list) |
| 20 | Durandal Drill minigame HUD | init_drill.c (timer :755-780, DrillCrashFunc/DrillReturnFunc) | FONT | Elapsed / remaining seconds, labels | mini_game_no 15 (window_tex_load.c:700, MenuDrillCall) |
| 21 | Xenocard (card game) - everything | ov10, entry func_00A00338 (window_tex_load.c:683); CardHelpProc card_disp.c:952, help slides :205-761, CardDeckDisp card_fread.c:376, CardDispTxtSub :442, CardViewProc card_view_proc.c:52, CardOpenProc :505, deck check card_deck_chk.c, card_play_sound1.c (212 font calls), errors cgp.c:399 | FONT (heavy) + 3D/matrix card meshes | Board, hand, deck builder, card list, help pages, tutorial (card_tutorial.c:100), memory-card errors | mini_game_no 13 |
| 22 | Casino: slots / Nine game / poker | ov11 entry func_00A00070 (window_tex_load.c:687); slot_main mini_g.c:1665 (SlRealDraw :437, SlPayWindowPrint :554, SlRateTableDraw :695, SlResultDraw :762, SlHelpMode :1652), NineGameMain :2230 (DrawNgPanel :1997, NgHelpMode :2214), PokerMain :3434 (PoWindowMessage :2367, PoRateTableDraw :2599, PoResultLamp :3297), menu_mode :3942, sub_window :3840 | GS (DrawNonTextureBox :272, sprites) + FONT (30 calls) | Reels, pay table, coin windows, cards, help text, game select menu | mini_game_no 14. Prize exchange: cajino_get.c |
| 23 | AGWS/robot battle-sim minigame (UNCERTAIN name) | ov12 entry func_00A01EA8 (window_tex_load.c:679); rg_title.c:260, rg_help.c:208 (RgHelpDisp), rg_select_agws/robot/subcon, rg_disp_life/gauge_disp/gameinfo/wpn1p/wpn2p, rg_announce, rg_font.c + xrg_main_font.c:60 | XRG (xrg_paint2d.c GS, RgBxxPic sprites, own bitmap font); some FONT | Title, robot/weapon select, life/gauge HUD, weapon panels, announcer text, help pages | mini_game_no 12 |
| 24 | Battle: ATB / turn bar & face icons | menuATBObjDraw ov01/menu.c:1588, menuATBEnvMake, faceUVGet :2137 | GR | Turn order portraits | Every battle |
| 25 | Battle: Boost gauge | menuBoostObjDraw menu.c:1241, menuBoostObjDrawCha :1276, menuBoostObjDrawSel :1360, menuBoostDisp :1410 | GR | Boost meter, per-char boost select | Every battle |
| 26 | Battle: stock / critical / event-slot | menuStockObjDraw :2044 (menuStockBoost :1953); menuCritObjDraw :1546 (menuCritDispOn :1442) | GR menuStatSprite | Stock gauge; "Critical"/event bonus slot box | Battle (stock: hold; crit: event slot roulette) |
| 27 | Battle: event timer | menuEventTimerDisp :2293, menuEventTimerDispSub :2326 | GR | Timed-battle countdown | Timed boss battles |
| 28 | Battle: radar / map with items | menuMapDisp :1634, menuMapItemDisp :1710, menuMapItemDispSub :2166, menuMapHSet :1613 | GR | Mini radar, unit/item dots | Battle field (when enabled) |
| 29 | Battle: target lines, action cursor | menuTgtLineDisp :1737, menuActCurPut :3433; battle_init.c objCurDraw :5536, objDispCur :6134, curPutSub :6232 | GR / GS | Target arrows, selection cursor over units | Selecting targets |
| 30 | Battle: key-guide help text, guide frame, values | menuKeyGuideHelp :3004, menuKeyGuideVal :3115, menuGuideFrameDisp :2942, keyGideDisp :2924 | GR + menuFontPut :3392 | Help line for highlighted command, AP/cost values | Hover commands (partly in (c) via menuKeyGuideDisp; verify these subcalls) |
| 31 | Battle: stat panel prep / name plate | menuStatPreObjDraw :957, menuStatNamePut :2804, menuStatIconPut :2770, menuApBarPut :2703, menuBpBarPut :2728 | GR | Party panel textures, AP/BP bars | Probably called from menuPlStatPut (c); check |
| 32 | Battle: tutorial / control help | battleCtrlHelp battle_init.c:876 (UNCERTAIN: sets flag; pages likely via eBattleWinOpen4/eBattleWinPageCheck4 e_battle_win_open.c:717/786 = print list) | print list | Paged tutorial windows | First battles |
| 33 | Battle: encounter transition / fade | encountEffDisp ov01/entry_first_init.c:755, encEffObjDraw :1343, fadeObjDraw :968 | GS | Screen-shatter/fade (effect, not text) | Battle start |
| 34 | Battle: special-weapon panel | spWepDispOn battle_init.c:4736, transWepInDraw :4861 | 3D model (UNCERTAIN UI) | Weapon swap visual | Scenario battles |

## Debug / test-only (skip or low priority)
- Debug menu GameModeDebugMenu game.c:2572, SCRIPT_debugMenu script.c:1990, DB_vmSwitch :1521, DB_stageSelect :1612 (TMENU/TSLIDER).
- Debug camera text game_init_camera.c:167-198 (FONT); xglFontDebugPrintf (719 call sites) everywhere.
- Test harnesses that show screens: main/endou_test.c (eMessageDraw :2371, endPrintDirectLine :1952), main/yajima_test.c,
  ov01/matuzawa_test.c / yamamoto_test.c / debug_entry.c, ov11/tanaka_test.c, ov12/nisimori_test.c.

## Notes
- EW widgets are only ever created by twsys (twsys_init.c:793-823 TWIN, :1667-1724 TMENU). Covering
  EW_drawComoponent fully (frame_put :985, sprt_put :863, mask_put :735, label_put :1143, set_clip :926)
  covers TMENU and TSLIDER frames as long as the TMENU_drawDefault positioning (x/y+16, query block
  queryLineCount*24+12) is reproduced.
- No dedicated "Now Loading" screen found (grep for loading strings: none); loads are behind fades or the
  map stays frozen. UNCERTAIN.
- Mini-game dispatch is in window_tex_load.c:669-700 (mini_game_no 12/13/14/15); they are entered from
  the menu layer (UMN plugin/simulation menus probably; UNCERTAIN where mini_game_no gets set).
- Title flow: ControlEntry control_entry.c:60 -> LogoFirst (ov02) -> loop Title(); New Game ->
  TitleGameInit, Load -> MenuFileMain(1), HDD -> TitleHddInstall (title.c ~:580-600).
- Save/load memory-card messages in file.c go through the print list (covered); boot-time card checks
  (logo.c) do not.
- Ether tree (ether_tree.c) and shop/AGWS tuning (menu_shop.c, menu_agws_para_set.c) are print-list users,
  but menu_shop.c also does FrameCopy/endBackTexDraw (row 11).
