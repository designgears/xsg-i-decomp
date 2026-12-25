/*
 * The settings schema of the PC port: the one list of every setting that
 * settings.ini holds (port/docs/MENU.md, "settings.ini reference").
 *
 * Included by both processes as an X-macro, so the key names, defaults and
 * value lists cannot drift:
 *   - xsg (32-bit game, C):     port/runtime/settings.c
 *   - xsg-gpu (64-bit, C++):    port/gpu/menu/cfg.cpp (the menu's table)
 *
 * XSG_SETTING(key, legacy_env, default, values, live, description)
 *   key          "section.name": [section] name = value in settings.ini
 *   legacy_env   the XSG_* variable this replaced (only for the deprecation
 *                warning: the environment no longer sets anything), or 0
 *   default      the value when settings.ini has none ("" = off / unset)
 *   values       "a|b|c", a range "lo..hi", or 0 (free text / number)
 *   live         1: applies at once (from the menu); 0: after a restart
 *   description  one line for the menu and the docs
 *
 * Sections [display] [renderer] [game] [audio] [gamepad] [overlay] are user
 * settings; [debug] holds developer switches (traces, captures, test hooks).
 * [keyboard] and [gamepad] also carry free-form binding entries
 * (STAGE10_INPUT.md), which are not listed here.
 */

/* ---- display (xsg-gpu, live) */
XSG_SETTING("display.fullscreen", "XSG_GPU_FULLSCREEN", "1", "0|1", 1, "Borderless fullscreen (F11 and Alt + Enter toggle).")
XSG_SETTING("display.window_scale", "XSG_GPU_SCALE", "3", "1..5", 1, "The window's height when not fullscreen: 480, 720, 900, 1080 or 1440 lines.")
XSG_SETTING("display.present", "XSG_GPU_PRESENT", "mailbox", "mailbox|fifo|immediate|auto", 1,
            "Swapchain present mode (fifo = vsync; replaces XSG_GPU_VSYNC=1).")
XSG_SETTING("display.frame_rate", 0, "original", "original|60|120|144|165|240|display|unlimited", 1,
            "Pictures a second: the game's own (30 mostly), or others drawn between them (native renderer). The game's speed stays what it is; it is seen one of its pictures later.")
XSG_SETTING("display.hdr", 0, "0", "0|1", 1, "HDR output, when the screen is in HDR mode (otherwise SDR, as before); the interface stays at paper white, lamps and spells of the new renderer go brighter.")
XSG_SETTING("display.hdr_white", 0, "auto", "auto|100|140|200|250|300|400|500", 1, "HDR: paper white in nits, how bright white of the picture and the interface is. auto: the system's SDR brightness.")
XSG_SETTING("display.hdr_peak", 0, "auto", "auto|400|600|800|1000|1500|2000|4000", 1, "HDR: the brightest a highlight may be, in nits. auto: what the screen reports.")
XSG_SETTING("display.hdr_format", 0, "auto", "auto|scrgb|hdr10", 1, "HDR: how it goes to the screen. auto: scRGB where the driver offers it, else HDR10.")
XSG_SETTING("display.aspect", "XSG_GPU_ASPECT", "4:3", "4:3|16:9|stretch", 1, "Display aspect ratio.")
XSG_SETTING("display.scale_mode", "XSG_GPU_SCALEMODE", "fit", "fit|integer", 1, "Fit the window or integer scaling.")
XSG_SETTING("display.filter", "XSG_GPU_FILTER", "linear", "linear|nearest", 1, "Blit filter.")
XSG_SETTING("display.ui", "XSG_GPU_UI", "modern", "modern|original", 1, "The game's interface: modern (native PC menus, saves and HUD, at any resolution) or original (the PS2's 2D).")
XSG_SETTING("display.prompts", 0, "auto", "auto|xbox|playstation|nintendo|keyboard", 1, "Button prompts in the modern UI (auto: the connected controller, or the keyboard).")
XSG_SETTING("display.prompt_style", 0, "default", "default|white|outline", 1, "How the gamepad's buttons are drawn (Kenney's Input Prompts, CC0): in colour, white, or as outlines.")
XSG_SETTING("display.ui_motion", 0, "1", "0|1", 1, "Motion in the modern UI: lists that come in, the focus' trail, bars that fill (0: everything stands still).")
XSG_SETTING("display.widescreen", 0, "auto", "auto|0|1", 1, "Widescreen (native renderer): the 3D scene drawn wider, the PS2 2D in the centre. auto: as wide as the window, up to 24:9; 1: up to 16:9; 0: off (display.aspect).")
XSG_SETTING("display.crt", "XSG_GPU_CRT", "off", "off|scanlines|consumer|trinitron|pvm|shadow", 1, "CRT filter style (the picture as on a tube TV).")
XSG_SETTING("display.crt_strength", "XSG_GPU_CRT_STRENGTH", "100", "0..100", 1, "CRT filter strength (percent).")
XSG_SETTING("display.crt_interlace", "XSG_GPU_CRT_INTERLACE", "1", "0|1", 1, "CRT: one beam per field line, blending odd and even lines as an interlaced TV.")
XSG_SETTING("display.crt_scanlines", "XSG_GPU_CRT_SCANLINES", "-1", "-1..100", 1, "CRT scanline darkness (percent; -1: the style's).")
XSG_SETTING("display.crt_mask", "XSG_GPU_CRT_MASK", "-1", "-1..100", 1, "CRT phosphor mask strength (percent; -1: the style's).")
XSG_SETTING("display.crt_halation", "XSG_GPU_CRT_HALATION", "-1", "-1..100", 1, "CRT halation, the wide glow (percent; -1: the style's).")
XSG_SETTING("display.crt_bloom", "XSG_GPU_CRT_BLOOM", "-1", "-1..100", 1, "CRT bloom, bright areas spreading (percent; -1: the style's).")
XSG_SETTING("display.crt_curvature", "XSG_GPU_CRT_CURVATURE", "-1", "-1..100", 1, "CRT screen curvature (percent; -1: the style's).")

/* ---- renderer (both processes, at start) */
XSG_SETTING("renderer.gs", "XSG_GS", "gpu", "gpu|soft|both", 0,
            "GS backend: gpu (xsg-gpu, the menu), soft (software GS, no window/menu), both (compare).")
XSG_SETTING("renderer.native", "XSG_GPU_NATIVE", "1", "0|1", 1, "Native Vulkan renderer (NATIVE_RENDERER.md).")
XSG_SETTING("renderer.engine", 0, "classic", "classic|new", 1, "classic: the native renderer over the PS2 graphics emulation; new: being built, it does not draw everything yet.")
XSG_SETTING("renderer.resolution", 0, "exact", "exact|auto|50|67|75|100|141|200", 1, "New renderer: the scene's size in percent of the window's height and width. auto: up to 200, as much as the graphics card has time and memory for; exact: 448 lines times native_scale, as the PS2 rounds.")
XSG_SETTING("renderer.antialiasing", 0, "1", "0|1", 1, "New renderer: edges smoothed in the finished picture where the resolution is 100 or less (above that the samples do it).")
XSG_SETTING("renderer.native_scale", "XSG_GPU_NATIVE_SCALE", "auto", "auto|1|2|3|4|5|6|7|8", 1, "Native renderer: 448 lines times this. auto: what the window's height needs.")
XSG_SETTING("renderer.native_edge_fx", "XSG_GPU_NATIVE_EDGE_FX", "1", "0|1", 1, "Native renderer: the characters' own drop shadows at native resolution (0: on the PS2 GS, coarse, also on the characters where the shadow's volume crosses them).")
XSG_SETTING("renderer.lighting", "XSG_GPU_LIGHTING", "ps2", "ps2|perpixel", 1, "Character lighting: the PS2's per-vertex, or the same lights per pixel (native renderer).")
XSG_SETTING("renderer.sky", 0, "enhanced", "original|enhanced", 1, "Skies and stars: original (the PS2's pictures), or enhanced (clouds and stars drawn at your resolution, native renderer).")
XSG_SETTING("renderer.ao", 0, "0", "0..100", 1, "New renderer: how much darker it gets in corners, under furniture and at feet, in percent. 0 = off.")
XSG_SETTING("renderer.light_quality", 0, "full", "small|full", 1, "New renderer: how finely renderer.ao is worked out. small: for graphics cards that are short of time.")
XSG_SETTING("renderer.shadows", "XSG_GPU_SHADOWS", "0", "0..100", 1, "Real shadows from the scene's key light (native renderer, shadow map): strength in percent, 0 = off.")
XSG_SETTING("renderer.shadow_angle", "XSG_GPU_SHADOW_ANGLE", "40", "0..85", 1, "Shadow light lean from the game's overhead light (degrees).")
XSG_SETTING("renderer.shadow_azimuth", "XSG_GPU_SHADOW_AZIMUTH", "135", "0..359", 1, "Shadow light direction around the vertical (degrees, world space): one sun for the whole scene.")
XSG_SETTING("renderer.vulkan_overlays", 0, "0", "0|1", 0, "1: let overlay and capture tools (Steam, GOG Galaxy, XSplit, OBS, RTSS, ...) hook the renderer's Vulkan calls. Off by default: they slow every draw.")
XSG_SETTING("renderer.gpu", "XSG_GPU_DEVICE", "", 0, 0, "Vulkan GPU index (blank: the discrete one); the log lists them.")
XSG_SETTING("renderer.ssaa", "XSG_GPU_SSAA", "1", "1|2|4|8|16", 0, "Super-sampling of the PS2 graphics emulation (what the native renderer does not draw). Costs memory; 1 is right with the native renderer.")
XSG_SETTING("renderer.texture_filter", 0, "smooth", "original|smooth", 1, "New renderer: smooth gives textures mipmaps and 16x anisotropic filtering (floors and walls far away stand still); original samples them as the PS2 does.")
XSG_SETTING("renderer.textures", 0, "original", "original|enhanced", 1, "New renderer: enhanced shows the models' textures at four times their size, made on this PC in the background and kept in the cache folder.")
XSG_SETTING("renderer.texture_dump", 0, "0", "0|1", 1, "New renderer: 1 writes each model texture once, when it is first drawn, into textures_written beside the mods folder, for texture packs (MODS_TEXTURES.md).")
XSG_SETTING("renderer.ssaa_textures", "XSG_GPU_SSAA_TEX", "0", "0|1", 0, "Super-sampled textures (SSAA >= 2).")
XSG_SETTING("renderer.hires_scanout", "XSG_GPU_HIRES", "0", "0|1", 1, "High-resolution scanout (SSAA >= 4).")

/* ---- game */
XSG_SETTING("game.fps_limit", "XSG_FAST", "60", "60|30|120|uncapped", 1,
            "Vblank rate = game speed; uncapped replaces XSG_FAST=1.")
XSG_SETTING("game.modified_disc", 0, "0", "0|1", 0, "1: accept program files (SLUS, overlays) that differ from the US release but keep its size, e.g. a fan translation that patches text in place.")
XSG_SETTING("game.agws_controls", 0, "pc", "pc|sticks", 1, "The A.G.W.S. Battle: pc (keys and mouse, or a stick to walk and one to turn) or sticks (the PS2's: both sticks as a tank's levers).")
XSG_SETTING("game.text_speed", 0, "normal", "normal|fast|instant", 1, "How fast dialogue text types out: normal (the original), fast (3x), instant (a line at once).")
XSG_SETTING("game.text_auto", 0, "0", "0|1", 1, "1: a page of dialogue or of the combat tutorial goes on by itself after the time it takes to read it (R1 while somebody talks).")
XSG_SETTING("game.text_auto_speed", 0, "normal", "slow|normal|fast", 1, "How long text_auto leaves a page: 17 (slow), 25 or 43 (fast) letters a second.")
XSG_SETTING("game.battle_speed", 0, "normal", "normal|fast|fastest", 1, "Fights: what is only watched (attacks, Ether, the enemies' turns) at the original pace, twice (fast) or three times it (fastest). Menus, choosing a move and texts keep theirs.")
XSG_SETTING("game.turbo_speed", 0, "3", "2|3|4|8|uncapped", 1, "Fast-forward speed while Tab is held (or toggled).")
XSG_SETTING("game.turbo_button", 0, "none", "none|l3|r3", 1, "A gamepad button that fast-forwards like Tab (it is taken from the game).")
XSG_SETTING("game.turbo_toggle", 0, "0", "0|1", 1, "1: Tab switches fast-forward on and off instead of while held.")
XSG_SETTING("game.movies", "XSG_MPEG", "1", "0|1", 1, "Play the FMV movies.")
XSG_SETTING("game.unfocused", 0, "pause", "pause|mute|run", 1, "While the window is in the background: the game stands still, only its sound is off, or it goes on.")
XSG_SETTING("game.uncensored", 0, "0", "0|1", 1, "Uncensored 3039C scene: plays uncensored/3039C_un.pss in place of the disc's 3039C.pss.")
XSG_SETTING("game.uncensored_subs", 0, "1", "0|1", 1, "English subtitles at the top of the screen in the uncensored 3039C (its picture has the Japanese release's subtitles).")
XSG_SETTING("game.uncensored_dir", 0, "", 0, 1, "Folder holding 3039C_un.pss (empty: the uncensored folder in the install root, else <game_dir>/uncensored).")
XSG_SETTING("game.progress_hints", 0, "0", "0|1", 1, "On coming into an area, say when something is still to be found there.")
XSG_SETTING("game.progress_show_all", 0, "0", "0|1", 1, "The Progress page also names places and things the party has not seen yet (0: they are a question mark and a count).")
XSG_SETTING("game.save_dir", 0, "", 0, 0, "Folder for saves (empty: Saved Games\\Xenosaga Episode I; on Linux ~/.local/share/xsg/saves).")
XSG_SETTING("game.autosave", 0, "1", "0|1", 1, "Save on entering a room, at most once a minute.")
XSG_SETTING("game.autosave_keep", 0, "3", "1..20", 1, "How many autosaves are kept.")
XSG_SETTING("game.save_anywhere", 0, "1", "0|1", 1, "Save from the menu wherever it is safe, not only at save points.")
XSG_SETTING("game.memcard", "XSG_MC", "1", "0|1", 1, "Memory card in slot 1.")
XSG_SETTING("game.memcard_dir", "XSG_MC_DIR", "", 0, 1, "Memory card folder (empty: ~/.local/share/xsg/mc0).")
XSG_SETTING("game.game_dir", "XSG_GAME_DIR", "", 0, 0, "Game data folder with iso/ (and optionally extracted-iso/) (empty: build default).")
XSG_SETTING("game.iso", "XSG_ISO", "", 0, 0, "Disc image path (empty: the first image in <game_dir>/iso). Set by the first-run setup screen (SETUP.md).")
XSG_SETTING("game.elf", "XSG_ELF", "", 0, 0, "SLUS_204.69 path (empty: <game_dir>/extracted-iso/SLUS_204.69, else read from the disc image).")
XSG_SETTING("game.screenshot_dir", "XSG_SCREENSHOT_DIR", "", 0, 1, "Folder for menu screenshots (empty: ~/Pictures/xsg).")

/* ---- audio */
XSG_SETTING("audio.enabled", "XSG_AUDIO", "1", "0|1", 1,
            "Sound output (0 at start: no audio device is opened; live: mutes the mix).")
XSG_SETTING("audio.sound_driver", "XSG_SOUND", "1", "0|1", 0, "Run the game's sound driver (RSSD) at all.")
XSG_SETTING("audio.master", 0, "100", "0..100", 1, "Master volume.")
XSG_SETTING("audio.music", 0, "100", "0..100", 1, "Music volume.")
XSG_SETTING("audio.effects", 0, "100", "0..100", 1, "Effects volume.")
XSG_SETTING("audio.voice", 0, "100", "0..100", 1, "Voice and movie volume.")

/* ---- controls */
XSG_SETTING("gamepad.deadzone", 0, "8000", "0..32000", 1, "Stick dead zone.")
XSG_SETTING("gamepad.trigger_threshold", 0, "8000", "0..32000", 1, "Trigger press threshold.")
XSG_SETTING("gamepad.layout", 0, "auto", "auto|xbox|playstation|nintendo", 1, "The gamepad's make, for its buttons' names and pictures. auto: what the gamepad says it is.")
XSG_SETTING("gamepad.confirm", 0, "pc", "pc|ps2", 1, "Default buttons. pc: the bottom one confirms and the right one cancels (Nintendo: the other way round, A confirms); ps2: each where the PS2 pad had it, so the right one confirms.")
XSG_SETTING("gamepad.rumble", 0, "100", "0..100", 1, "Vibration strength (percent; 0: off).")
/* ---- mouse (port/docs/MOUSE.md; xsg-gpu publishes them live to the game) */
XSG_SETTING("game.camera", 0, "fixed", "fixed|free", 1, "The camera while walking: fixed (the game's own) or free (third person: behind the leader, turned with the right stick or the mouse).")
XSG_SETTING("game.camera_distance", 0, "32", "10..80", 1, "How far the third-person camera is from the leader, tenths of a metre.")
XSG_SETTING("game.camera_fov", 0, "50", "35..80", 1, "The third-person camera's field of view from top to bottom, degrees (the game's own has 40).")
XSG_SETTING("game.camera_speed", 0, "100", "20..300", 1, "How fast the third-person camera turns (percent).")
XSG_SETTING("game.camera_follow", 0, "1", "0|1", 1, "The third-person camera comes round behind the leader while she runs and nobody turns it.")
XSG_SETTING("game.camera_invert", 0, "0", "0|1", 1, "The third-person camera looks up when the stick or the mouse goes down.")
XSG_SETTING("mouse.enabled", 0, "1", "0|1", 1, "Play with the mouse: menus follow the pointer, clicks select.")
XSG_SETTING("mouse.hover", 0, "1", "0|1", 1, "Hovering a menu entry selects it (off: only a click does).")
XSG_SETTING("mouse.field", 0, "hold", "off|hold|click", 1,
            "Walking: hold the left button to walk toward the pointer, or click a spot to walk there.")
XSG_SETTING("mouse.run_radius", 0, "96", "16..400", 1, "Pointer distance from the player (game px) at which walking becomes running.")
XSG_SETTING("mouse.click_advances", 0, "1", "0|1", 1, "A left click where nothing is clickable confirms (advances text, talks).")
XSG_SETTING("mouse.turn_speed", 0, "100", "20..300", 1, "How far the mouse turns the A.G.W.S. in the A.G.W.S. Battle (percent).")
XSG_SETTING("mouse.hide_after", 0, "3", "0..30", 1, "Hide the pointer after this many idle seconds (0: never).")

/* ---- RetroAchievements (port/docs/ACHIEVEMENTS.md; casual mode only) */
XSG_SETTING("achievements.enabled", 0, "0", "0|1", 1, "RetroAchievements: the game's set, unlocked as you play (an account at retroachievements.org; a connection while it is on).")
XSG_SETTING("achievements.notices", 0, "1", "0|1", 1, "A notice with the badge when an achievement is unlocked.")
XSG_SETTING("achievements.presence", 0, "1", "0|1", 1, "Show others on the site what you are doing in the game (its line for where you are).")
XSG_SETTING("achievements.host", 0, "", 0, 0, "The server (empty: retroachievements.org). For tests against a local stand-in, e.g. http://127.0.0.1:8765.")

/* ---- the system screen */
XSG_SETTING("menu.advanced", 0, "0", "0|1", 1, "The system screen shows the finer and riskier settings too.")

/* ---- mods (port/runtime/xsg_mods.h, port/docs/MODS.md; the Mods page) */
XSG_SETTING("mods.enabled", 0, "1", "0|1", 1, "Use the mods in the mods folders (0: the game as on the disc).")
XSG_SETTING("mods.order", 0, "", 0, 1, "Mod folder names, comma-separated: the first wins where two have the same file. Others come after, by name.")
XSG_SETTING("mods.off", 0, "", 0, 1, "Mod folder names, comma-separated, that are switched off.")
XSG_SETTING("mods.dir", 0, "", 0, 1, "Another folder with mods in it, after the data folder's mods and the one beside the program.")
XSG_SETTING("mods.scan", 0, "", 0, 1, "Changed by the Mods page's Look for new mods: both processes look at the mod folders again.")

/* ---- overlay */
XSG_SETTING("overlay.mode", "XSG_GPU_OVERLAY", "off", "off|fps|full", 1, "Performance overlay (F10 cycles).")

/* ---- debug: process / logging */
XSG_SETTING("debug.log", "XSG_LOG", "", 0, 0, "Log level (number; empty: default).")
XSG_SETTING("debug.log_file", "XSG_LOG_FILE", "", 0, 0, "Write the game log to this file instead of stderr.")
XSG_SETTING("debug.timeout", "XSG_TIMEOUT", "", 0, 0, "Exit after N seconds.")
XSG_SETTING("debug.gpu_bin", "XSG_GPU_BIN", "", 0, 0, "xsg-gpu binary (empty: gpu/xsg-gpu next to xsg).")
XSG_SETTING("debug.headless", "XSG_GPU_HEADLESS", "0", "0|1", 0, "xsg-gpu without a window.")
XSG_SETTING("debug.present_thread", 0, "1", "0|1", 0, "Hand frames to the window on a thread of their own; 0: on the renderer's, which waits for it.")
XSG_SETTING("debug.vulkan_validation", "XSG_GPU_VVL", "0", "0|1", 0, "Allow the Vulkan validation layer.")
XSG_SETTING("debug.pmode_raw", "XSG_GPU_PMODE_RAW", "0", "0|1", 0, "Scan out PMODE as the game wrote it.")
XSG_SETTING("debug.stream", "XSG_STREAM", "", 0, 0, "Raw 512x448 RGB24 live stream FIFO path.")
XSG_SETTING("debug.agent_keys", 0, "0", "0|1", 0, "Test: the agent's buttons go along with the player's keys and pads instead of replacing them.")
XSG_SETTING("debug.freecam_patch", 0, "", 0, 0, "Test: a file with lines like those of port/runtime/freecam_rooms.h, used in place of them.")
XSG_SETTING("debug.jump", 0, "", 0, 0, "Test room: once the first field runs, jump to this scene (cf1234, ev0123; cf1234:N for entrance N; port/runtime/rooms.c).")
XSG_SETTING("debug.jump2", 0, "", 0, 0, "Test: a second jump, SCENE[:N]@V, once the field runs at vblank V or later (port/runtime/rooms.c).")
XSG_SETTING("debug.pos", 0, "", 0, 0, "Test: place the player, X,Z@V;X,Z@V;... (vblanks ascending; Y from the floor height; port/runtime/rooms.c).")
XSG_SETTING("debug.pos_log", 0, "", 0, 0, "Test: log the player position every N vblanks.")
XSG_SETTING("debug.room", 0, "", 0, 0, "Test room by name: a scene plus pad steps (battle, battle_kosmos, menu, menu_skills, ...; port/runtime/rooms.c).")
XSG_SETTING("debug.give_all", 0, "0", "0|1", 0, "At the first field: whole party, A.G.W.S., money and every item, weapon, ammo and accessory (rooms.c).")
XSG_SETTING("debug.scene_list", 0, "0", "0|1", 0, "Log every scene file on the disc at the first field.")
XSG_SETTING("debug.skip_events", "XSG_SKIP_EVENTS", "0", "0|1|jump", 0, "Skip story events (test runs; jump: until the debug.jump / room jump).")
XSG_SETTING("debug.frame_us", "XSG_FRAME_US", "", 0, 0, "Fixed vblank period in us (overrides game.fps_limit; 0 = unthrottled).")
XSG_SETTING("debug.fast_until", "XSG_FAST_UNTIL", "", 0, 0, "Unthrottled until this vblank.")
XSG_SETTING("debug.fps", "XSG_FPS", "", 0, 0, "Log [fps] every N frames.")
XSG_SETTING("debug.dma_thread", "XSG_DMA_THREAD", "0", "0|1", 0, "Run VIF1/GIF DMA on the DMAC thread.")
/* ---- debug: pad scripts */
XSG_SETTING("debug.pad", "XSG_PAD", "", 0, 0, "Scripted pad input, e.g. 300:START,1100:START.")
XSG_SETTING("debug.pad_log", "XSG_PAD_LOG", "", 0, 0, "Log pad reads.")
XSG_SETTING("debug.pad_live", "XSG_PAD_LIVE", "", 0, 0, "Live pad command file.")
XSG_SETTING("debug.pad_stick", "XSG_PAD_STICK", "", 0, 0, "Scripted analog stick input.")
XSG_SETTING("debug.remote_pad", 0, "", 0, 0, "Remote pad state file (32-byte record, STATUS_SITE.md), read each vblank.")
XSG_SETTING("debug.agent", 0, "", 0, 0, "Lockstep controller (agent.c, port/tools/agent): a Unix socket path, or on Windows a TCP port on 127.0.0.1. Pad and memory, a game frame at a time.")
XSG_SETTING("debug.twin_log", "XSG_TWIN_LOG", "", 0, 0, "Twin (pad lock-step) log.")
/* ---- debug: screenshots / captures */
XSG_SETTING("debug.shot", "XSG_SHOT", "", 0, 0, "Frames to screenshot (list).")
XSG_SETTING("debug.shot_every", "XSG_SHOT_EVERY", "", 0, 0, "Screenshot every N frames.")
XSG_SETTING("debug.shot_vram", "XSG_SHOT_VRAM", "0", "0|1", 0, "Also dump VRAM with each shot.")
XSG_SETTING("debug.shot_dir", "XSG_SHOT_DIR", "", 0, 0, "Screenshot folder (empty: port/build/shots).")
XSG_SETTING("debug.shot_fbp", "XSG_SHOT_FBP", "", 0, 0, "Force the screenshot frame buffer page.")
XSG_SETTING("debug.vu1_capture", "XSG_VU1_CAPTURE", "", 0, 0, "VU1 capture folder.")
XSG_SETTING("debug.vu1_capture_from", "XSG_VU1_CAPTURE_FROM", "", 0, 0, "VU1 capture first frame.")
XSG_SETTING("debug.vu1_capture_frames", "XSG_VU1_CAPTURE_FRAMES", "", 0, 0, "VU1 capture frame count.")
XSG_SETTING("debug.vu1_capture_every", "XSG_VU1_CAPTURE_EVERY", "", 0, 0, "VU1 capture interval.")
XSG_SETTING("debug.vu1_ref_unchecked", "", "", 0, 0, "1: RefRun uses every C reference, also those not yet checked against the interpreter.")
XSG_SETTING("debug.vu1_capture_missing", "", "", 0, 0, "1: capture only MSCNT runs no C reference covers (40 per program).")
/* ---- debug: traces */
XSG_SETTING("debug.gs_trace", "XSG_GS_TRACE", "", 0, 0, "GS trace of frame N.")
XSG_SETTING("debug.gs_compare", "XSG_GS_COMPARE", "", 0, 0, "renderer.gs=both: compare every N frames (empty: 60).")
XSG_SETTING("debug.dma_trace", "XSG_DMA_TRACE", "0", "0|1", 0, "Trace DMA kicks.")
XSG_SETTING("debug.mpg_trace", "XSG_MPG_TRACE", "0", "0|1", 0, "Trace MPEG uploads.")
XSG_SETTING("debug.ipu_log", "XSG_IPU_LOG", "", 0, 0, "IPU log level.")
XSG_SETTING("debug.vu1", "XSG_VU1", "", 0, 0, "0 disables VU1 microprograms.")
XSG_SETTING("debug.vu_fast", "XSG_VU_FAST", "", 0, 0, "0: reference VU1 interpreter instead of the fast path.")
XSG_SETTING("debug.vu_flaglat", "XSG_VU_FLAGLAT", "", 0, 0, "VU flag latency model.")
XSG_SETTING("debug.vu_hist", "XSG_VU_HIST", "", 0, 0, "VU1 opcode histogram.")
XSG_SETTING("debug.vu_trace", "XSG_VU_TRACE", "", 0, 0, "Trace N VU1 runs.")
XSG_SETTING("debug.vu_dump", "XSG_VU_DUMP", "", 0, 0, "Dump VU1 state at frame N.")
XSG_SETTING("debug.vu_log", "XSG_VU_LOG", "", 0, 0, "VU1 log level.")
XSG_SETTING("debug.vu0_stats", "XSG_VU0_STATS", "", 0, 0, "VU0 statistics.")
XSG_SETTING("debug.prof", "XSG_PROF", "", 0, 0, "Sampling profiler output file.")
XSG_SETTING("debug.prof_start", "XSG_PROF_START", "", 0, 0, "Profiler start frame.")
XSG_SETTING("debug.prof_hz", "XSG_PROF_HZ", "", 0, 0, "Profiler rate (empty: 1000).")
/* ---- debug: sound */
XSG_SETTING("debug.sound_log", "XSG_SOUND_LOG", "", 0, 0, "Sound driver log level.")
XSG_SETTING("debug.spu_trace", "XSG_SPU_TRACE", "", 0, 0, "SPU2 trace folder.")
XSG_SETTING("debug.sound_clock", "XSG_SOUND_CLOCK", "auto", "auto|game|real", 0,
            "IOP sound clock: auto = real time, cutscene voices and movies in step with the picture; game = vblanks; real = wall clock.")
XSG_SETTING("debug.wav", "XSG_WAV", "", 0, 0, "Record the mix to this WAV file.")
/* ---- debug: native renderer (xsg-gpu) */
XSG_SETTING("debug.native_vu1", "XSG_GPU_NATIVE_VU1", "0", "0|1", 0, "Native renderer: interpret VU1 programs.")
XSG_SETTING("debug.rt_pool", "", "1", "0|1", 0, "Native renderer: reuse its render targets across frames (0: allocate them every pass).")
XSG_SETTING("debug.native_screen", "XSG_NATIVE_SCREEN", "1", "0|1", 0, "Native renderer: opaque 3D output of VU1 programs it has no native form for, redrawn at high resolution from their GS vertices.")
XSG_SETTING("debug.native_miss", "XSG_NATIVE_MISS", "", 0, 0, "1: log the VU1 programs (pc, loop) the native renderer leaves to the interpreter, every 600 frames.")
XSG_SETTING("debug.native_miss_dir", "XSG_NATIVE_MISS_DIR", "", 0, 0, "With native_miss: write each VU1 microcode image seen there (micro_<crc>.bin).")
XSG_SETTING("debug.native_skin", "XSG_GPU_NATIVE_SKIN", "1", "0|1", 0, "Native renderer: GPU skinning.")
XSG_SETTING("debug.native_adc", 0, "1", "0|1", 0, "Native renderer: drop set-0 strip triangles the VU marks ADC (0 draws them all, for A/B tests).")
XSG_SETTING("debug.native_set0_lit", "XSG_GPU_NATIVE_SET0_LIT", "1", "0|1", 0, "Native renderer: set-0 lit loops (0x1458, 0x1fa0).")
XSG_SETTING("debug.native_live", "XSG_GPU_NATIVE_LIVE", "", 0, 0, "0: native renderer shots only.")
XSG_SETTING("debug.native_thr", "XSG_GPU_NATIVE_THR", "", 0, 0, "Native renderer threshold.")
XSG_SETTING("debug.native_dir", "XSG_GPU_NATIVE_DIR", "", 0, 0, "Native renderer shot folder.")
XSG_SETTING("debug.engine_alone", 0, "1", "0|1", 1, "0: with the new renderer everything goes on being sent as for the classic one, for comparing them.")
XSG_SETTING("debug.engine_large", 0, "", 0, 0, "from,to: the new renderer takes these steps for ones it cannot draw, and asks for the classic one.")
XSG_SETTING("debug.engine_kept", 0, "", 0, 0, "The new renderer: what it keeps of models and textures, in the log every 300 vblanks.")
XSG_SETTING("debug.engine_shot", 0, "", 0, 0, "The new renderer's pictures made at these vblanks, raw, into native_dir.")
XSG_SETTING("debug.engine_mid", 0, "", 0, 0, "The new renderer: every step made again from its two neighbours, its error in the log; those of these numbers raw into native_dir.")
XSG_SETTING("debug.hdr_test", 0, "", 0, 0, "HDR without a screen: a folder. The encoder's self test goes there at the start, and with display.hdr = 1 and a frame rate, the window's picture is encoded as for a screen of 200 and 1000 nits and written there, tone-mapped, every 120 pictures.")
XSG_SETTING("debug.native_shot", "XSG_GPU_NATIVE_SHOT", "", 0, 0, "Native renderer shot vsyncs (list).")
XSG_SETTING("debug.dump_tex", "XSG_GPU_DUMP_TEX", "", 0, 0, "Native shots: also decode these TEX0 values (hex list) to PNGs.")
XSG_SETTING("debug.glyph_log", "XSG_GPU_GLYPH_LOG", "0", "0|1", 0, "Write every unique small texture upload to debug.glyph_dir (button glyph catalogue).")
XSG_SETTING("debug.glyph_dir", "XSG_GPU_GLYPH_DIR", "", 0, 0, "Glyph catalogue folder (empty: /tmp/xsg_glyphs).")
XSG_SETTING("debug.native_mv_dump", "XSG_GPU_NATIVE_MV_DUMP", "0", "0|1", 0, "Native shots: also write the raw motion vectors (.f32, ~30 MB each).")
XSG_SETTING("debug.native_owner", "XSG_GPU_NATIVE_OWNER", "", 0, 0, "Native FX owner tracking.")
XSG_SETTING("debug.shadow_bias", "XSG_GPU_SHADOW_BIAS", "50", 0, 1, "Shadow map depth bias (1e-5).")
XSG_SETTING("debug.shadow_margin", "XSG_GPU_SHADOW_MARGIN", "30", 0, 1, "Shadow map margin around the characters (0.1 world units).")
XSG_SETTING("debug.owner_thread", "XSG_GPU_OWNER_THREAD", "", 0, 0, "Native FX owner thread.")
XSG_SETTING("debug.fx_trace", "XSG_GPU_FX_TRACE", "", 0, 0, "Native FX trace.")
XSG_SETTING("debug.mv_view", "XSG_GPU_MV_VIEW", "", 0, 0, "Motion vector view.")
XSG_SETTING("debug.mid_test", 0, "", 0, 0, "In-between pictures (display.frame_rate) measured: every game picture made again from its two neighbours, its error in the log; pictures into this folder.")
XSG_SETTING("debug.mid_shots", 0, "", 0, 0, "... which of them as PNGs (vsyncs).")
XSG_SETTING("debug.frame_rate_log", 0, "", 0, 0, "With display.frame_rate: a line for every picture shown, into this file (xsg_gpu.cpp OutputRun).")
XSG_SETTING("debug.gpu_prof", "XSG_GPU_PROF", "", 0, 0, "xsg-gpu profiler.")
XSG_SETTING("debug.sample", "XSG_SAMPLE", "", 0, 0, "Windows: log where the game thread spends its time.")
XSG_SETTING("debug.vu0_ref", "XSG_VU0_REF", "", 0, 0, "0: run the VU0 sin/cos program on the VU interpreter instead of its C version.")
XSG_SETTING("debug.vu0_ref_check", "XSG_VU0_REF_CHECK", "", 0, 0, "1: run the VU0 C program and the interpreter, log differences.")
XSG_SETTING("debug.vu1_ref_run", "XSG_VU1_REF_RUN", "1", "0|1", 0, "VU1 runs no native path takes go to their C reference where one exists (0: the interpreter).")
XSG_SETTING("debug.vu1_ref_check", "XSG_VU1_REF_CHECK", "", 0, 0, "1: run the VU1 C programs and the interpreter on the same input, log differences.")
XSG_SETTING("debug.vu0_runs_check", "XSG_VU0_RUNS_CHECK", "", 0, 0, "1: run each compiled VU0 op run and its ops, log differences.")
/* ---- debug: test hooks (xsg-gpu) */
XSG_SETTING("debug.input_test", "XSG_GPU_INPUT_TEST", "", 0, 0, "Synthetic SDL input events (STAGE10_INPUT.md).")
XSG_SETTING("debug.ui_size", "", "1920x1080", 0, 0, "Headless: the size of the picture the UI is laid out on, and UI shots (agent.c s PATH) are written at.")
XSG_SETTING("debug.menu_test_set", "XSG_GPU_MENU_TEST_SET", "", 0, 0, "Timed settings changes: vsync:key=v,...;... (also MOVE=x/y, CLICK / PRESS / RELEASE=x/y[/button], WHEEL=n: the mouse at game x/y, 512 x 448)")
