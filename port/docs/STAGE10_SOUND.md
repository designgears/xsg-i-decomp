# PC port, Stage 10: sound (the game's IOP sound driver on a software SPU2)

> **Settings (2026-11-07):** the port no longer reads `XSG_*` environment variables. Every
> `XSG_FOO=v` in this document is now `[section] key = v` in settings.ini (the mapping is the
> "replaces" column of [MENU.md, settings.ini reference](MENU.md#settingsini-reference)); run
> with `XSG_CONFIG=<file> port/build/xsg`. Samples: [examples/](examples/).

Branch `pc-port`. Builds on [STAGE4_BOOT.md](STAGE4_BOOT.md) (the RSSD RPC protocol and the
old fake IOP), [STAGE8_MOVIES.md](STAGE8_MOVIES.md) (the movie audio stream and the ALSA
loader) and [STAGE7_EVENTS.md](STAGE7_EVENTS.md) (the scene voice/BGM stream).

**Result:** the game's own sound driver now runs on the host. Sound effects, the movie
soundtrack and the scene voice/BGM stream are rendered by a software SPU2 and played through
ALSA, and can be recorded with `XSG_WAV`. Measured below: the title-menu SFX plays at the
pitch its source sample and pitch register predict (8 of 8 key-ons within 1 %), the
270 s prologue movie's audio runs in step with its pictures, and the SCE01001 cutscene
stream (which was opened but never read before) plays continuously with no clipping.
**Sequenced music** (field BGM of the Virtual Tutorial, RSSD 0x31 add + 0x34 start) now plays
and is checked in §7; a reverb work-area bug that put a stuck tone over it was fixed there.

## New environment variables

| variable | meaning |
|---|---|
| `XSG_SOUND=0` | do not run the driver; fall back to the Stage 4 model (acknowledgements, Stage 8 movie-stream decoder) |
| `XSG_WAV=path` | record the mix (48 kHz, stereo, s16 WAV) before the master volume, so also with the sound muted. The header is refreshed every ~0.5 s, so a killed run is still readable |
| `XSG_AUDIO=0` | no ALSA output (the driver still runs; useful with `XSG_WAV`) |
| `XSG_SOUND_LOG=1` | log every EE → IOP command with what came of it, the notes of effects and streams with their loudness (`iop_sound_log.c`; read it with `port/tools/agent/soundlog.py`), a stream's distance from the picture, the driver's own printf, and a status line every 5 s |
| `XSG_SOUND_LOG=2` | also status queries, stops that stop nothing, the notes of music, and every active voice (phase, envelope, pitch, ADSR, volume, addresses, NOISE/PMOD/wet) every 5 s |
| `XSG_SOUND_CLOCK=auto\|game\|real` | the IOP clock (see §4): `auto` (default) real time, streams in step with the picture; `game` everything paced by the EE's vblanks; `real` everything in real time |
| `XSG_SOUND_NAP=ms` | the sound thread sleeps that much longer at every turn, as on a busy PC (tests: the stream's end under fast-forward, §4) |
| `XSG_SPU_TRACE=dir` | at each key-on (first 256), dump the sample being played to `dir/kNNN_cC_vVV_pPITCH_aADDR.adpcm` and log the time |

## 1. The sound driver

The IOP modules are `SSD.IRX` ("PS2_SuzukiSoundDriver" 2.5, 442 functions) and `RSSD.IRX`
(its SIF RPC front end, 53 functions). Both are fully decompiled C in `src/audio/ssd` and
`src/audio/rssd`. The C builds the original modules byte for byte (config/iop-build.json).
Their tables are not recovered as C.

**EE → IOP** (server 0x900, `RssdExecFunc`, one 32-byte packet `{s16 command, s16 error,
int param, int value, int data_size, int arg[4]}` + data; command 4 is a batch). These are
the commands the game sends:

| group | commands | driver function |
|---|---|---|
| init / output | 0x01 init (`SsdInit`: SPU memory manager, DMA, voices, 2 ms timer, reverb), 0x05/0x06 resume/suspend, 0x10 output mode, 0x12/0x13 SPU/CD volume, 0x14 reverb | `RssdInit`, `SsdSetReverbParameter` |
| wave banks (`swdm`, "SWD") | 0x20 add (first 64 KiB), 0x21 next chunk (IOP → EE 0x25 after each SPU DMA), 0x22 dispose, 0x24 check, 0x2c/0x2d segment alloc mode | `SsdAddWaveData`: ADPCM to SPU2 RAM by `sceSdVoiceTrans` |
| sequences (music) | 0x30 play data, 0x31 add, 0x32 dispose, 0x33 check, 0x34 start, 0x35 resume, 0x36 stop, 0x37 pause, 0x40 status, 0x41–0x4c tempo/volume/note/pan/mute/faders/output volume, 0x50/0x51 patches, 0x58 signal | `ssd_seq.c`, `ssd_main.c` |
| effects ("SED", SE sequences) | 0x38 add seq-effect, 0x60 add effect data, 0x61/0x62 dispose/check, 0x70 play, 0x71 play with params, 0x78 stop all, 0x79/0x7a/0x7e/0x7f fade out, 0x7b/0x7c params, 0x7d continue, 0x80–0x82 is-playing | `ssd_sec.c`, the effect sequence |
| direct waves | 0x90–0x92 | `SsdPlayWave*` |
| streams | 0xa0–0xa8 PCM stream (AutoDMA), 0xb0–0xbe VAG streams: init stereo/mono, play, stop, data (0x1000-byte blocks), status (`value >> 8` = free blocks), pitch/volume/pan | `rssdstrm.c` ring → `ssd_vag.c` |
| sampling, debug | 0xd0–0xd7, 0x100 SPU memory, 0x102/0x103 envelopes / play info, 0x2xx/0x3xx debug, 0x400 key off all | |

**The sequence format.** Each part (track) is a byte stream. Bytes below 0x80 are notes: the
low nibble plus the part's octave gives the key, the rest is velocity or length. Bytes from
0x80 up index a 128-entry command table (`SsdSeqFuncTrap`, 95 handlers in `ssd_trap.c`:
tempo, program, volume, pan, octave, loops, LFOs, ...). `SsdSeqFuncLength` gives each
command's length, used when skipping. The 2 ms timer (`SsdMainInterruptProcess` →
`SsdSeqInterruptProcess`) advances every sequence, the effect sequence (sound effects are
sequences too), the LFOs and the fades, then writes the changed voice registers through libsd
(`ssd_voic.c`).

**Voice streams** (movie audio and the scenes' voice/BGM `VAG` streams, `.vds`-style data
read by the EE from the disc) go EE → IOP ring (4 × 0x1000-byte blocks of stereo SPU ADPCM,
interleaved in 0x400-byte runs) → the IOP copies half-buffers by SPU DMA into a
2 × 1 KiB-per-channel double buffer at SPU address 0x6000/0x6800, which two voices loop over.
The SPU2 **IRQ** (core 1, IRQA at the far half) tells the driver which half has been played.

### Why the original code and not a reimplementation or an R3000 interpreter

All of the driver is plain C that matches the original, so compiling it for i386 gives the
exact driver behaviour for free, sequencer included. The only per-target work is the data
(below) and the IOP services it imports. An interpreter (e.g. ps2-port-engine's `iop_vm.cpp`)
would run the same code more slowly and would still need the same kernel/libsd/SIF services.

## 2. Host build of the driver (CMake, `port/scripts/gen_iop_sound_data.py`)

* `src/audio/ssd/*.c` and `src/audio/rssd/*.c` compile with `-m32 -std=gnu89 -fno-pic`, and
  `-D_fdata=ssd_fdata` / `rssd_fdata` (the code prints strings at offsets of the module's
  `_fdata`).
* `gen_iop_sound_data.py` reads the user's `SSD.IRX`/`RSSD.IRX` and emits each module's
  `.rodata` + `.data` + `.bss` image as i386 assembly. Every word that `.rel.data` relocates
  becomes a `.long function+off` (for text targets) or `.long label+off` (for data). The
  objects the C names get weak labels: IRX globals (`SsdWork`, `SsdAllPitchTable`,
  `SsdVolumeTable`, `SsdSeqFuncTrap`, `RssdWork`, ...). Four tables have no symbol and were
  found from the HI16/LO16 pairs of the functions that use them: `WaveformTable` 0xe940
  (`SsdInitLfoParam`), `SsdSeqFuncLength` 0xefc0 (`SsdEffectTrackSequence`),
  `SpuReverbWorkSize` 0xec20 (`SsdInit` reads `[4]` at 0xec30), `SsdSpuMemTypeTextTable`
  0xebec (`SsdCheckSpuMemory`). Nothing from the disc is committed: the data is generated at
  build time.
* `ld -r` of all of it, then `objcopy --prefix-symbols=ssdiop_` gives `iop_sound_driver.o`.
  Every driver symbol, and every import, is `ssdiop_*`, so the driver's `SsdInit`,
  `WaitSema`, `sceSifCallRpc`... cannot clash with the EE's. The struct layouts are the IOP's,
  because the IOP and i386 are both 32-bit little-endian and the work structures contain no
  8-byte types.

## 3. The IOP services (`port/runtime/iop_sound.c`)

* **Threads:** each IOP thread is a host pthread, and they all share one **IOP lock**. A
  thread holds the lock while it runs and releases it only while blocked (`SleepThread`,
  `WaitSema`, `sceSifRpcLoop`), so at most one runs at a time, as on the single IOP CPU.
  `CpuDisableIntr` is a no-op because nothing else runs while a thread holds the lock.
  Semaphores and `Wakeup`/`iWakeup` are counters plus condition variables.
* **SIF:** loading `RSSD.IRX` runs RSSD's `start()` (server and client threads). The EE's
  calls to server 0x900 run `RssdSifRpcServer` on the EE thread under the IOP lock (iop.c →
  `xsg_sound_rpc`). The driver's IOP → EE calls (0x1000 ready, 0x25 wave chunk done, 0x0a
  stream end, ...) go into iop.c's queue. The queue is now locked and holds up to
  64 KiB per entry. The EE's `sceSifRpcLoop` thread is woken from the EE side, after each
  call and at every vblank (`xsg_iop_poll`).
* **libsd** on `spu2.c`: `sceSdInit` (mixer defaults: MMIX core 0 0xff0, core 1 0xffc),
  Set/GetParam, Switch, Addr, CoreAttr, Set/GetEffectAttr (reverb presets),
  ClearEffectWorkArea, VoiceTrans (copies at once; the transfer-complete interrupt fires on the
  next 2 ms tick), VoiceTransStatus, BlockTrans/BlockTransStatus (AutoDMA),
  SetTransIntrHandler, SetSpu2IntrHandler.
* **Hard timer:** `SetTimerHandler` + `StartHardTimer` give the driver's 2 ms tick (73728
  sysclocks; the handler's return value sets the next interval).
* **The IOP clock (audio thread):** every 5 ms it fires pending DMA interrupts, renders the
  SPU2 up to each timer expiry (2 ms), runs the timer handler, and outputs. This is where the
  driver's interrupt work runs: sequencer ticks, SPU2 IRQs and DMA completions. While the EE
  waits for a bank upload it fires the DMA interrupts itself (`xsg_sound_dma_done`): a field's
  sounds are some 17 DMAs.

Two EE spin loops needed `PORT_HOST` help. On a PS2 an interrupt preempts them, but the host's
EE threads are cooperative coroutines:
* `SsdSpuDmaCompleted(0)` (src/main/ssd_1.c), which `xglSoundSendEffect` spins on while a bank
  uploads. It now calls `xsg_iop_yield()`, which wakes the RPC thread with preemption when the
  IOP has called.
* `xglRenderSyncMove`'s `while (VSyncCount < 2)` (src/main/xgl_render.c). It spins forever
  if `sceGsSyncV` returns on the first even field. It now waits for a vblank inside the loop.
  This was a latent issue; the driver's different boot timing exposed it.

A wave bank goes over in 64 KiB pieces, each read from the game's memory when the last is in
(`SsdNextWaveData`, from the IOP's 0x25). The game goes on meanwhile and may load the next files
behind the bank: a fight loads its music's wave data (BATTLE2.SWD at 0x190b800, about 400 KiB) and
then the characters' effect banks (so.bin at 0x1914000, km.bin at 0x1964000) over its later part.
On a PS2 the bank was long over before its slow disc got there; the host's reads land at once, so
the last pieces went with effect data in them and notes that reached it ended at once (about 20
clicks in the battle_win fight's music, in about half the runs of either build, 2026-12-26). So
under `PORT_HOST` `SsdAddWaveData` waits until the whole bank is over (within the same vblank).

## 4. Software SPU2 (`port/runtime/spu2.c`)

Clean-room C, GPL-3.0 like the rest of the port. The hardware tables (Gaussian interpolation table, reverb presets) are
ico-pc's `spu2_tables.c` (MIT; notice kept; see `port/third_party/THIRD_PARTY.md`). What it
models:

* 2 cores × 24 voices, 2 MB RAM (halfword-addressed internally, byte addresses at the libsd
  interface);
* PS-ADPCM with filters 0–4 and the loop flags: start (sets LSA), end (ENDX, jump to LSA),
  and repeat (without it, the voice stops);
* pitch (0x1000 = 48 kHz, up to 0x3fff), pitch modulation (PMON), and Gaussian 4-point
  interpolation;
* ADSR (attack/decay/sustain/release, linear/exponential, psx-spx rate rules), volume sweeps,
  and noise (NON, noise clock);
* VMIXL/R dry and VMIXEL/R wet buses, MMIX gates, core 0's output into core 1's external
  input (AVOL), AutoDMA input (BVOL);
* reverb: the full psx-spx formula (same/different-side reflections with vIIR and vWALL, four
  combs, two all-pass stages, the intermediate clamps) on the core's work area
  (ESA = EEA − size + 1; EEA keeps only A20..A17, so it ends a 128 KiB page) at 24 kHz, offsets
  ×4 for halfword addressing, then EVOL. The work area is written only while effect enable is
  set. 48 → 24 kHz and back go through the 39-tap half-band FIR (zero-stuffed, gain 2 on the
  way up). The presets are libsd's (`spu2_libsd_presets`, from ps2-port-engine, MIT; they match
  the table in the game's LIBSD.IRX and differ from psx-spx's PS1 examples). For echo (7) and
  delay (8), `sceSdSetEffectAttr`'s delay and feedback (0–127) rewrite the registers as libsd
  does: d = (delay+1)·32, vWALL = feedback·258, mLSAME = 2d − dAPF1, mRSAME = d − dAPF2,
  dLSAME = dRSAME + d, mLCOMB1 = mRCOMB1 + d, mL/RAPF1 = mL/RAPF2 + d (delay 127 gives the preset);
* MVOL, mute, and the IRQ on voice block fetch and DMA reads/writes at IRQA (latched until
  IRQ enable is rewritten).

`port/tests/test_spu2.c` (target `test_spu2`) encodes a 1 kHz sine to ADPCM and checks: pitch
0x1000 / 0x800 / 0x2000 → 1000.0 / 500.0 / 2000.0 Hz, the attack reaches full level (RMS
11229, ideal 11314), the loop and ENDX, half volume → 0.500 of the level, key off → silence,
IRQ fires once, the hall reverb leaves a tail with no clipping, delay mode with delay 127
reproduces libsd's registers, echo delay 63 / feedback 64 gives mLSAME 0x0ffd and vWALL 0x4080,
the delay-63 echo starts at 0.3412 s (predicted (0x800 − 6)·4 steps at 24 kHz + 2·19 FIR
samples = 0.3411 s) with nothing before it, and a 1 kHz tone through the FIR and the delay
line comes out at 1.000 of the dry level.

The mix runs a voice at a time over blocks of up to 128 samples (`voice_block`), with a short
path for a sustained note, and a core's reverb sleeps once a whole turn of its work area held
nothing. Bit-identical to the sample-by-sample mixer it replaced (60 random register programs,
18 000 stretches). Cost on a desktop PC, 32-bit build: nothing when silent (was 0.8–1.2 % of a
core), 0.8–0.9 % with 24 voices and reverb on both cores (was 2.5 %), 1.4 % with 48 (was 3.5–3.9 %).

**Clock and output (`[debug] sound_clock = auto`, the default).** The IOP runs at real time:
each turn of the audio thread (5 ms) renders what tops the output queue up to its target
(xsg-gpu's ring, 40 ms; ALSA, 60 ms), so the device's clock paces the IOP and no drift nudge is
needed. Music and effects play on through a stall of the game, like on the real IOP. When
nothing takes the ring's sound for 250 ms (no device), wall time paces the IOP: the game waits
for sounds to end. xsg-gpu looks for a device again every 3 s.

**Streams go by the picture** (`stream_sync.c`, "the picture's clock" and "streams" in
`iop_sound.c`). A cutscene's voices and music are one VAG stream, started once and then playing
beside a scene that is animated by vblanks; a movie is the same. In real time every hitch and
every second of fast-forward moved the two apart for the rest of the scene (#3, #8). Now:

* *The clock.* The game's time counts 800.8 samples to a vblank (59.94 Hz, as on a PS2; the port
  runs at 60.0, which alone used to cost 0.3 s in five minutes), 800 in a movie. Vblanks come
  late, never early (a frame that takes longer than its two vblanks brings the second at once),
  so the clock runs on from the earliest of the last few, and stops 3 vblanks after the last one.
* *Reading.* The stream's voices (core 1, 20..23) are "outside" voices of the SPU2: their samples
  are read by `spu2_stream_read` at the pace of that clock, IRQs included, and the driver refills
  its buffers from there as if the time had passed. They are read ahead by what the sound needs to
  reach the ear (ring + 20 ms) less what the picture needs to reach the eye (33 ms).
* *IRQs.* A refill IRQ that finds RSSD's ring empty before the vblank a PS2 would have taken it at
  is held until there is data or that vblank has come (the voices have 37 ms left in the block
  they are in). So a stream starves exactly when it would on a PS2.
* *The start.* A PS2 takes the first refill about 2 ms after "play", before a scene's first block
  arrives (it comes at the end of that frame), so the sound begins 149 ms after "play". Here the
  block is always there already; the sound waits those 75 ms. (A movie sends its first block at once.)
  A movie's first sound still comes after both halves of the SPU's buffer, 75 ms after "play" and its
  first picture, on a PS2 too, while its PTS have them at once (`pss.py`: audio − video 0.0 ms). So a
  movie's stream is heard 2 blocks earlier than a PS2's (`st.lead`); the holds above keep the PS2's
  time. ev3370's film (3037) went from 85 to 89 ms after its pictures to within 15 ms, 21 and 32 ms
  after a pause; 2010 (66 s) and 1011_2 (in ev1110, which goes on as it ends) are within 17 ms from
  their first quarter second to their ends (`.work/tools/films/avsync.py`, `.work/tools/wide2/lag.py`,
  `edges.py`; 2026-12-26). Nothing is cut off at the end. The ring is not full yet at the start, and
  with a sound device the first sound reaches it some 160 ms after "play" (the voices start 2 vblanks
  later, the first refill 2 after that, then the device's lag): to be in step, the first 100 ms of
  2010 were left out (a free run, no stepping by the driver; the game did not stand still at the
  start there, as it had under the test driver). So a movie's first picture now stays 8 vblanks
  longer, the game's loop sending its blocks meanwhile (STAGE8_MOVIES.md, The start), and the sound's
  clock starts as late: 7 ms of the leading silence are left out, nothing of the sound.
  (`.work/tools/sound2/freefilm.py`: a film from the Theater, run free, with SDL's disk driver as the
  device; at its 512 frames it runs 6.7 % fast, which looks like a slow game: 480.) A scene's
  voices keep the PS2's time: it has no PTS, and they were matched to the animation as heard there.
* *Sound.* Within 12 ms of the picture the stream plays as it is, with its pitch trimmed by at most
  0.4 % (7 cents). Further off, a few milliseconds are repeated or left out where the waveform
  matches (crossfades of 10 ms: a time stretch between 0.5 and 2.5 times, at the right pitch), or
  silence is lengthened. More than 150 ms early (the game stalls): silence until it goes on.
* *Fast-forward.* When 24 vblanks take less than 1/1.3 of their time the game runs `quick` (4 when
  the game says the vblank period is under 12.5 ms, as Tab's is: `xsg_sound_fast`); it is over 4
  vblanks after the pace falls under 1.12, or at once when the game says so. Effects play at half
  volume (they crowd). What else happens is `[game] turbo_sound` (2026-12-26):
  * `cutscenes` (the default): a stream is *stretched* (WSOLA, `grain` in `stream_sync.c`): grains of
    30 ms are played at their own rate, one after the other, each crossfaded over 10 ms from the end
    of the one before at the place within 16 ms where the waveforms match best; the next starts
    `(speed − 1) × 15 ms` further on, so that each grain's middle is heard with its picture. So the
    pitch stays and a line is whole, only faster. Above 5x the grains get longer (up to 60 ms at
    10x) and play at half volume: snatches of each line, still at their pitch, which sound less bad
    than a chirp of short ones. Above 16x (back at 12x) the stream is silent but read on, so that it
    is right the moment it is heard again. While a stream or movie plays the driver's clock runs at
    the picture's pace too, up to 4x (`tempo` in `iop_sound.c`: the IOP timer counts faster), so
    music and effects of the scene keep with it, at their pitch; sequenced music above 4x falls
    behind. Read that far ahead (the device's lag times the pace), the stream is up to a second ahead
    of the picture when fast-forward ends; the last second is kept (`PAST`), and one grain steps back
    onto the picture, so the sound goes on in step at once instead of waiting in silence.
  * `always`: the driver's clock follows the pace (up to 4x) in the field and in fights too.
  * `never`: as before: music in real time; up to 2.1 times real time the voices are heard,
    faster, by the splices below (their pitch kept), above that silent but read on.

  Effects that began meanwhile and whose sample would have ended by now are faded out.
* *The end.* The EE closes a stream (and with it the disc stream that keeps the field's menu shut)
  when its own ring is empty and RSSD's ring of 4 blocks has 3 free. Its game loop asks once a
  frame; at 60 fps a block lasts 4.5 frames, so it always sees the 3. Under fast-forward one turn of
  the sound thread can read two blocks between two frames: the EE then saw 4, never 3, and the stream
  stayed open until the next scene. `xglSoundStreamMain` now closes at 3 or more free (the same frame
  as before wherever 3 is seen). Two ways a following stream never got its first refill, so that its
  IRQs stopped: its voices keyed on while the old ones were being read (the DMA that keys them is
  taken inside `stream_read`), and `stream_sync_start` emptied the buffer under that read; it now
  begins after the read (`begin_owed`). And the driver arms its IRQ before it keys its voices on, so
  the old voices, still releasing, can read over it; held then (the ring is empty), the hold was
  wiped by `stream_begin` and the driver never armed the IRQ again. The hold is now kept and goes to
  the driver at once. `[debug] sound_nap = 40` (the sound thread 40 ms late at every turn) shows all
  three on the shuttle ride to the spaceport (`.work/tools/middle/stream_l1.sh`).
* *The game standing still* (`xsg_sound_hold`, the system screen): the stream pauses, the rest plays on.
  The same behind the scene's or movie's own pause screen (`xsg_sound_pause`). A PS2 lets the queued
  0.3 s run out there and puts blocks of silence in afterwards (`xglSoundStreamMute`), which leaves the
  sound up to 75 ms off after every pause.

`port/tests/test_stream_sync.c` checks all of this without a game (a made-up voice whose third
channel carries the time): vblanks on time, in pairs, uneven, 45 a second, a hitch, a stall,
fast-forward 3x and 8x, 120 Hz; and stretched at 2, 3, 4, 8 and 12x (`stretches`): within 7 ms of
real time of the picture at 2–4x (15 and 19 ms at 8 and 12x), never silent, no clicks, and a chord
under the voice 33–60 dB stronger at its own pitch than at the pitch played that much faster would
have; and fast-forward as the game tells it (3x, 4x, 8x), in step again within 5 ms after it.

Measured (2026-12-24, headless): `soundlog.py heard` cuts pieces of 0.25 s out of the recording and
finds them again in the stream's file on the disc, which gives the moment that was heard without
asking the driver.

| run | the picture against real time | sound against picture |
|---|---|---|
| ev1010 (New Game), undisturbed | with it | 0.0–0.3 ms off, no splice |
| the same, three stretches of fast-forward, up to 1.6x (all the test machine could do) | 6.4 s ahead at the end | within 8 ms after each |
| the same, stand-stills of 60, 150, 400 and 1500 ms, then 12 s at 45 vblanks a second | 5.1 s behind at the end | under 1 ms at the end; within 25 ms during the 45 |
| the same, four pauses (START) of 3, 2, 1.3 and 2.5 s | | within 4 ms after each (as a PS2 does it: whole blocks of 74.7 ms) |
| PROLOGUE.PSS, a stand-still of 300 ms, then 4 s at 3.0x | 7.7 s ahead at the end | 7 ms when the voices came back, under 1 ms 9 s later |
| ev1010, `turbo_sound = cutscenes`, 4 s each of Tab at 2, 3, 4, 8x and unlimited (16x here), 3 s between (`.work/tools/ffsound/ff.py`, `ffcheck.py`; 2026-12-26) | | 1–3 ms on average, at worst 8–25 ms at 2–4x, 40 ms at 8 and 16x; no holes at 2–8x, one of 43 ms at 16x; 20 ms pieces found again on the disc at their pitch: all at 2–8x, 43 of 51 at 16x; in step within 20 ms after each |

No clicks in any of them (`soundlog.py clicks`). The driver ends a stream by setting its volume to 0,
from one sample to the next; an outside voice takes 5 ms for a change of volume.

`sound_clock = game` renders at most `(vblanks + 8) × 800` samples, so everything slows down with
the game at the correct pitch. `real` never corrects anything; streams drift.

ALSA (`gs = soft`, `audio.c`'s dlopen loader, `xsg_alsa_open/write/avail`) is opened
non-blocking with a 250 ms buffer. A full device drops samples, an xrun is recovered, and the
game never waits on audio.

**Gaps.** When the IOP is held back (game clock) the device would run dry. xsg-gpu fills its own
starved pulls (below). On ALSA,
when the IOP was held and less than 20 ms is queued, the gap is filled with the last output
sample decaying to zero (×0.98 per sample, ~1 ms) and the next real audio ramps in over 2 ms;
each fill raises the ALSA target by 20 ms (60 → at most 200 ms), relaxing by 1 ms per second.
Only the device sees the filler; `XSG_WAV` records IOP time.

## 5. Verification without ears

Tools: `port/tools/wav_report.py` (per-window RMS L/R, peak, clipped fraction, the 3 strongest
spectral peaks; needs numpy, installed in `.venv`) and `port/tools/sfx_pitch_check.py` (with
`XSG_SPU_TRACE`: decodes each key-on's source sample, predicts the frequency from the pitch
register, and looks for it in the recording at the key-on time).

Recipe: `XSG_GS=gpu XSG_GPU_HEADLESS=1 XSG_PAD='300:START,1100:START,1200:CROSS,1500:CIRCLE*400@60'
XSG_AUDIO=0 XSG_SOUND_LOG=1 XSG_WAV=/tmp/x.wav`, with `XSG_MPEG=0` or `1`.

**Movies off** (60 s run with `XSG_SPU_TRACE` for the pitch check, and a 420 s run that gave
159 s of game-time audio):
* 0–5 s: silent. Boot, two bank uploads (`swdm`, 97 KiB and 94 KiB), effect data.
* 5.05 s: START on the title → SE 0x70 → 4 voices key on the same sample at pitch
  0x0ec4/0x0eb3/0x0ed5/0x0ec4 (a detuned chorus). 1 s window RMS −23 dBFS, peak −10 dBFS,
  then a decay over ~3 s (−38 → −66 → −84 dBFS). **Pitch:** the source sample decodes to
  863.0 Hz at 48 kHz. The prediction is 792.9–800.0 Hz and the recording peaks at
  792.0–794.4 Hz. `sfx_pitch_check`: **8/8 key-ons match** (both presses of the SE).
* 18.4 s: New Game → overlay 1 → bank upload, movies skipped, and at 19.5 s the SCE01001
  voice/BGM stream (lsn 709078) starts: 0xb0 init, 0xb3 play, two stream voices at 0x6000
  and 0x6800, pitch 0x1000.
* 19.5–158.9 s (the end of the run; still in the scene): continuous. 10 s window RMS −20.7 to
  −26.1 dBFS, peak −2.1 dBFS, **no window with clipped samples, 0 dropouts ≥ 10 ms**. The
  dominant frequencies are mostly 200–300 Hz (the range of a voice fundamental), with
  ~80 Hz and 440–545 Hz components. I cannot separate voice from music by numbers alone. Feed:
  1919 data blocks for 3831 IRQs (one 0x1000 block per two 1 KiB half-buffers, as the driver
  consumes them).
* Before the game-clock gate (§4), the same scene ran the IOP on wall time while the game
  ran at ~30 %. The stream got 9.2 blocks/s against 13.3 needed, and the recording had **440
  dropouts of ~75 ms** (cleared half-buffers). With the gate there are none.

**Movies on, 300 s run (game at full speed, 17 400 vblanks):**
* 18.42 s → 288.80 s: the prologue movie's soundtrack through the driver's VAG stream:
  3765 data blocks, 7531 IRQs. 270.4 s of audio for 8104 pictures at 29.97 fps (270.4 s).
* 10 s window RMS −12 to −28 dBFS, peak −0.6 dBFS, 30/30 windows above −60 dBFS, **0 windows
  with clipping, 0 dropouts ≥ 10 ms** between 18.5 and 288.7 s. Dominant 60–110 Hz in the loud orchestral section (140–200 s,
  −12 dBFS RMS), 200–1300 Hz elsewhere.
* At 288.8 s the next movie's stream starts and plays.

**Title left idle (no input), 50 s:** only the boot uploads (0x01, 0x20/0x21, 0x60). The
game starts no music or SE on the title, so the WAV is digitally silent. That is the game's
choice, not a driver gap: no command arrives.

**ALSA:** with `XSG_AUDIO=1` the device opens (48 kHz, 100 ms). In a 40 s movie run, 800
frames were dropped once at start-up and there were no stalls. The game's frame rate with the
driver equals that without it (1937 vs 1868 vblanks in 60 s).

**What reaches the device, free runs (2026-12-26, `.work/tools/sound2/`):** `stretch.py` plays a stretch with the game's own
sound sent to SDL's disk driver (`SDL_AUDIO_DRIVER=disk`, `SDL_AUDIO_DEVICE_SAMPLE_FRAMES=480`: at 512 frames the driver waits
10 ms for 10.7 ms and runs 6.7 % fast), with nobody stepping it after the start; `devcheck.py` looks for holes, clicks and repeated
blocks in it. Field walking, the PC menu opened over it (the music goes on), the window in the background and back (6 s of
silence, as `game.unfocused = pause` has it, then the music again without a click), a room change, the battle_win fight into
ev1030's voices (25.9 s, ended by itself) and back to the field: no holes, no repeated blocks, no late or doubled music, 0
underruns; the fight's clicks were the wave bank overwritten (§3). The sliders (`--plan volume`): master at 0 gives exact zeros, field and film,
within 50 ms; music at 0 leaves the footsteps; effects at 0 takes the footsteps' beat out and leaves the music; voice at 0 changes
nothing in the field and silences ev2100's scene voices and film. Music and effects leave the film and the scene's voices alone.

## 6. Gaps

1. **Music not compared with PCSX2 yet.** §7 checks the music by numbers only; a PCSX2 audio
   dump of the Virtual Tutorial (`.work/ref/`, STAGE10_COMPARE) was not recorded in this pass.
   The title has no music (only the SE on START).
2. Echo/delay reverb modes are implemented and unit-tested, but the game used only mode 4
   (studio C, both cores) in the scenes reached.
3. Noise (NON) and pitch modulation (PMON) are implemented but **not used** by anything
   reached (0 voices with NOISE/PMOD in all `XSG_SOUND_LOG=2` dumps of the field), so they are
   unchecked against the game. Likewise the PCM (AutoDMA) stream path (0xa0–0xa8) and the
   sampling commands (0xd0–0xd7).
4. The key-on delay, the exact ADSR timing at 48 kHz versus the PS1's 44.1 kHz rules, and
   volume-sweep corner cases follow psx-spx and are not compared with hardware.

## 7. Sequenced music (field BGM)

**Where it starts.** The script calls `xeno.Sound.sequencePlay` (`src/main/sound.c`) →
`xglSoundSequenceNormal*` → `SsdStartSequence` (RSSD **0x34**: handle, volume ≤ 0x7f, fade
time). The sequence data is uploaded before by `xglSoundSendSmd2` → `SsdAddSequenceData`
(RSSD **0x31**, the `.smd` blob, 14 860 bytes here), after the field's wave bank (0x20/0x21,
~1.1 MB) and effect data (0x60). In the field the sequence is then run by the driver's 2 ms
timer (`SsdSeqInterruptProcess`). The title has no BGM. Battle music was not reached.

**Scene:** the Virtual Tutorial, `XSG_FAST=1 XSG_SKIP_EVENTS=1` with the field recipe; the
0x31/0x34 pair arrives between vblank 1200 and 1800 (audio time 11.9–13.8 s, which is game
time because the clock is gated). Runs of 70–120 s, `XSG_SOUND_LOG=2`, `XSG_SPU_TRACE`.

**Bug found and fixed:** the first recordings had a constant, perfectly stable sine
(727.5 Hz in one run, 1149.8 Hz and 1756.5 Hz in others, ±0.25 Hz over 4 s windows) 12–18 dB
above everything else, with images at 6000 ± f. With the reverb output muted it vanished, and
the remaining peaks were musical. Cause: `sceSdSetAddr(EEA)` was masked with `| 0x1ffff`
halfwords (256 KiB), so core 0's EEA (0x1dffff) became the top of RAM, the same as core 1's,
and the two cores' studio-C reverbs ran in one work area and fed each other. EEA now ends a
128 KiB page (`| 0xffff`), and the reset values are libsd's (core 0 0x1dffff, core 1
0x1fffff). After the fix no window has a stuck tone.

**Analysis after the fix** (`wav_report.py`, `/tmp` spectrum scripts, the voice dumps):
* Level: 10 s windows −21.7 to −22.8 dBFS RMS, peak −3.6 dBFS, **no clipped samples**, no
  dropouts after the music starts (the two at 11.5/11.9 s are the cutscene stream's end).
* Notes: the strongest spectral peaks per 4 s window are 82.2, 110.0, 123.5, 146–147, 164.5,
  245.8, 293, 326.8, 439, 490, 582.6 Hz: E2 A2 B2 D3 E3 B3 D4 E4 A4 B4 D5 (E minor/dorian),
  within 1 % of equal temperament (some instruments are tuned ~15 cents flat in their sample).
  The pitch registers predict exact ET frequencies for the traced key-ons (440.0, 493.9,
  586.8, 660.4 Hz, `sfx_pitch_check` "expected" column). 22 different samples over 246
  key-ons in 25 s; drum-like samples always at the same pitch, melodic ones at whole/half-step
  offsets (e.g. −3.5, −1.5, −0.5, +1.5 semitones from 0x1000).
* Tempo: the inter-onset intervals cluster at 0.16–0.17 s (79 of 246) and 0.33 s and 0.66 s,
  i.e. sixteenths of a 0.663 s beat: **~90.5 BPM**, steady over the run.
* Polyphony: up to 21 voices active on core 0 (status lines), typically 13–19; the VAG stream
  voices (core 1, 20/21) key off when the cutscene stream stops (0xb4 then 0xb2).
* Envelopes: the dumps show attack 0x80ff (exponential, fastest), sustain levels holding at
  0x7fff for pads (ADSR2 0xdfe6/0xdfec: sustain rate 0x7f = hold) and releases decaying
  (phase 4, env 0x3057 → 0x0938 between dumps). No voice was found stuck: every sustained voice
  is retriggered by the sequence (the hard-panned pad pair at pitch 0x0aab, ssa 0x0b66d0 /
  0x0c2d20, keyed on 10 times in 25 s).
* `sfx_pitch_check` finds the predicted frequency as the window's *dominant* one for only 19
  of 254 key-ons: in a polyphonic mix the dominant peak is usually another voice, so this tool
  is not meant for music.

## Output through xsg-gpu (SDL3), 2026-11-08

With `[renderer] gs = gpu` (or `both`) the sound driver no longer opens ALSA in the 32-bit
game process.  It renders the same 48 kHz stereo mix into a shared ring (`gpu_ipc.h`
`GpuAudio`, 683 ms, at `XSG_GPU_AUDIO_OFF`), and xsg-gpu (`port/gpu/audio.cpp`) plays it through an
SDL3 audio stream: PipeWire, PulseAudio or ALSA, whichever SDL picks, on the default device.

* **Pull model.** SDL's audio thread takes frames from the ring at the device's pace, so a
  stalled render loop does not stall the sound.  The game renders what tops the ring up to
  40 ms (`ring_target_ms`) every 2 ms, which locks the two clocks without resampling.
* **Latency** (`[audio] latency`, 2026-12-26): low, normal, high: the ring is kept 20, 40 or 80 ms
  full and SDL's device buffer asked for 256, 512 or 1024 frames, about 25, 50 and 100 ms in all.
  Low suits a quick PC, high one whose sound crackles (a busy CPU, Bluetooth). Live; a change
  reopens the device.
* **Device** (`[audio] device`, the System page lists them by name): empty is the system's default,
  which SDL moves to a new default by itself (headphones plugged in). A named device is opened by
  name; when it is unplugged SDL ends its stream, xsg-gpu sees the name gone from the list (it looks
  once a second) and plays on the default, and goes back to the named one when it is there again.
  The name is kept, so a device that comes and goes keeps its place; the page lists a missing one
  last, "Not connected". Tested with SDL's disk and dummy drivers only (nothing heard on the test PC).
* **Movies** have their own volume (`[audio] movie`); a settings file from before it takes its
  value from `voice` once, so it sounds as before.
* **Gaps.** If the IOP is held back past the buffer (§4), the device holds the last sample, decaying
  to silence (about 1 ms), and ramps the sound back in over 2 ms.  xsg-gpu's 600-vsync log line
  counts these as "audio underruns".
* `gs = soft` keeps the ALSA path described above.  `[debug] wav` still records game time.
