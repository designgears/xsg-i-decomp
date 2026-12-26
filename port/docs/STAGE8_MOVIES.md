# PC port, Stage 8: the .pss movies (libmpeg)

> **Today (2026-12-25), on the new engine:** the disc has 103 films (45 in `XENOSAGA.10`, 58 on layer 1; 5 more under
> `yamamoto\mv` that the game's code never names), all 512x448 MPEG-2 at 30000/1001, progressive, full 4:3, English subtitles burned in. A
> picture goes up as an image and is drawn as one sprite; the engine enlarges it with Catmull-Rom ([ENGINE.md](ENGINE.md)).
> Its sound goes through the sound driver, held to the picture's clock (`stream_sync.c`, `[debug] sound_log`); section 3's
> ALSA path is gone. Checked against ffmpeg's decode (`.work/tools/films`): the right picture at each vblank, colour within
> 1.5 levels, nothing beside 4:3 but black; the sound heard 85 to 90 ms after its picture from start to end (a 30 s film at
> 60 fps; the same after a pause and after the window lost the focus, which hold the film where it was). That was the SPU's
> empty stream buffer at the start, a PS2's too; the sound now comes 75 ms earlier, within 17 ms of its picture (STAGE10_SOUND.md).
> The first picture stays 8 vblanks longer, so that the sound's first 100 ms are heard as well (section 2, Pacing).
> Pausing (START) shows the pause menu over the held picture; holding TRIANGLE skips: the last picture fades out into what comes next. Not
> checked: the pace on a 120 or 144 Hz screen (a film's picture follows the game's vblanks there, two or 2.4 of the
> screen's pictures each; only a real window shows how even that is).

> **Decoder (2026-11-19):** the movies are now decoded in the game's process by
> `runtime/mpeg2dec.c`, new code written from ISO/IEC 13818-2 (I/P/B frame pictures, frame and
> field motion, frame and field DCT; everything on the disc). ffmpeg is no longer used or
> needed, and `[game] ffmpeg` is gone. The ffmpeg child cost a timed wait per slice of input,
> which Windows rounds up to its timer tick, so the movies stuttered there (issue #3).
> sceMpegGetPicture now feeds the decoder and takes its pictures directly; the rest of section 2
> (demux, nodata feeding, macroblock layout, pacing) is unchanged. Checked against ffmpeg on
> the prologue stream: the same 3952 pictures, every one within 5 levels (PSNR >= 44.8 dB;
> the IDCT and colour conversion round differently). About 2 ms per picture in the 32-bit game.

> **Film sizes (2026-12-26):** the decoder takes any size a sequence header can give (up to 4095x4095); checked at
> 1280x720, 1920x1080 and 3840x2160 (the 4K one against ffmpeg: within 1 level). The game's player cannot: it builds its GS upload
> chain once from the size GetPicture reports, into a buffer and a GS area made for 0x380 macroblocks, so a mod's film of
> another size ran over both. GetPicture now always hands the game 512x448; a film of another size is fitted into it
> (`runtime/mpeg_fit.c`: its own shape from the sequence header's aspect, black bars, each pixel the average of those it
> covers) and the log says so. Decoding time on one core of a Ryzen 7 9800X3D: 1.45 ms per picture at 512x448, 4.5 at
> 1280x720, 10.7 at 1920x1080, 41 at 3840x2160; a 4K film cannot keep 29.97 pictures a second, nor 1080p on a slow
> processor. A picture at its own size on screen needs a way past the GS (the picture to the renderer as a texture of its
> own) and, above 1080p, a decoder on more than one thread; both are open.
> Smoothing (deblocking after MPEG-4 annex F, chroma interpolated at MPEG-2's sample positions) was tried and left out:
> the disc's films are coded so finely that at 1440p the two pictures cannot be told apart (only at 8x does an edge of
> strong colour show fewer steps), for 2.3 times the decoding time. The experiment: `.work/tools/oldbugs/mpeg2dec_smooth.patch`.

> **Settings (2026-11-07):** the port no longer reads `XSG_*` environment variables. Every
> `XSG_FOO=v` in this document is now `[section] key = v` in settings.ini (the mapping is the
> "replaces" column of [MENU.md, settings.ini reference](MENU.md#settingsini-reference)); run
> with `XSG_CONFIG=<file> port/build/xsg`. Samples: [examples/](examples/).

Branch `pc-port`, 2026-11-07. Builds on [STAGE7_IPU.md](STAGE7_IPU.md).

**Result:** with `XSG_PAD=3100:0x0800 XSG_FAST=1` (START on the title, New Game), the
prologue (`prologue.pss`, 8104 pictures), the opening (`10OP.pss`, 8221) and `1001_1.pss`
(1477) play from start to finish with video, at 2.00 vblanks per picture (29.97 fps). Their
ADPCM audio is decoded and goes to ALSA. The game then carries on into the SCE01001 scene
("Morning, KOS-MOS.").

## 1. Why the movies never started (it was not the disc)

* **No sector offset bug.** The disc is addressed linearly, the way the PS2's sceCdRead
  expects for this PTP dual-layer image. An LSN below 2077312 is on layer 0. Layer 1 starts
  at LSN 2077312 (layer 0's volume size, 2077328, minus 16). `sceCdLayerSearchFile(..., 1)`
  returns the absolute LSN (layer-relative + 2077312), and the archive bases inherit it:
  `.20` = 2077583. Every movie lands on a pack header (`00 00 01 BA`):
  prologue 2077583+1951019 = 4028602, 10OP 2077583+2003748 = 4081331, and 1001_1 in `.10`
  700326+13553 = 713879.
  LSN 709078 (700326+8752) is **not** `1001_1.pss`. It is `sound\vda\s191000.vds`, the
  scene voice stream that `Sound.streamPlay` starts right after the movie. It starts with
  SPU-ADPCM frames (16 zero bytes, then `0c 00 ...`), which is valid data. The pack at
  2077312+709078 is a coincidence inside `XENOSAGA.22`. disc.c needed no change. It only
  logs every `sceCdStStart` now.
* **The real bug was an argument-count mismatch** (the STAGE7_EVENTS class): game_movie.c
  calls `xglMpeg2Open(&mpeg, name)`, but xgl_1.c defines `xglMpeg2Open(info)` and calls
  `xglCdStreamOpen(info)`, which takes `(stream, path)`. On the EE, `$a1` still holds the
  name. On x86 the path was garbage, so the open failed and every movie was skipped.
  Fixed under `#ifdef PORT_HOST` in src/main/xgl_1.c.

## 2. Video design (port/runtime/mpeg.c)

I chose an external process over a full IPU MPEG-2 model (VDEC/BDEC/MC P/B prediction plus
a libmpeg state machine). The helper is far less code and is correct by construction. It
also keeps the game's own player (`xglMpeg2Open/Play`, its callbacks and rings) untouched.

* `sceMpegCreate` spawns `ffmpeg -f mpegvideo -i pipe:0 -f rawvideo -pix_fmt rgba pipe:1`
  (`posix_spawnp`, with `-probesize 32 -analyzeduration 0 -fflags nobuffer -threads 1` for
  low latency). `XSG_FFMPEG` overrides the binary, and `XSG_MPEG=0` restores "movies end at
  once". A reader thread drains stdout into a byte queue.
* `sceMpegDemuxPss` parses whole PS packs and PES packets. 0xE0 goes to the video callback
  (type 0) and 0xBD to the audio callback (type 3), with `{type, mp, data, len}`. If a packet
  is cut off, or a callback refuses it because its ring is full, the function stops and
  returns the bytes consumed, as libmpeg does.
* `sceMpegGetPicture` copies libmpeg's IPU-feeding loop. It calls the game's nodata
  callback, which programs D4 MADR/QWC/CHCR with the next slice of its ES ring. It then
  takes that slice (clearing CHCR.STR) and writes it to ffmpeg. While mpeg.c is active,
  ipu.cpp ignores D4 writes (`xsg_mpeg_active`). A picture is written as RGBA (A=0x80) in
  the order `setLoadImageTags` uploads it: 0x400 bytes per macroblock, macroblock columns
  outermost.
* An ES scanner reads the sequence header (size, frame rate) and the picture types. It
  reorders the types to display order (a B picture shows at once, an I/P picture when the
  next I/P picture arrives), so `flags & 7` is right for the game's I-picture checks. It
  also finds `sequence_end_code`: ffmpeg's stdin is then closed and the last pictures are
  drained, and `sceMpegIsEnd` returns 1 once ffmpeg reaches EOF.
* **Pacing:** picture *n* is held until `first_vblank + n*60*den/num`, using `sceGsSyncV`.
  This gives 2.002 vblanks per picture at 29.97 fps, measured as 8104 pictures in 16226
  vblanks.
* **The start:** `first_vblank` is 8 vblanks (`xsg_mpeg_first_held`) after the first picture,
  which is shown at once and given again every 2 vblanks until then (frameCount 1, flags 0:
  the game starts the sound at 0). The game sends a block of the film's sound per picture, and
  the sound reaches the device some 160 ms after "play" at the earliest; the sound's clock
  starts as late (`iop_sound.c stream_begin`). Without it the first 100 ms of the sound were
  left out to be in step (2010 in ev2100, a free run with a sound device; 2026-12-26).
* **References:** `mpeg2dec.c` shows no P picture before an I picture and no B picture before two anchors; a P
  picture skipped for want of its reference does not count as one (until 2026-12-26 it did, and a stream entered in
  the middle of a GOP came out as blocks of residuals). Every film starts clean: each one has a decoder of its own
  (`sceMpegCreate`), the game streams it from its first sector, and all 108 films on the disc open with a sequence
  header, a closed GOP and an I picture; their first three pictures are ffmpeg's within 43 dB
  (`.work/tools/mac-game/film/film_sheet.py`, `.work/shots/mac-game/film/start_*.png`).
* **1001_1's hangar** (ev1010, after the opening): pictures 56 to 89 (about 1.1 s, from 1.9 s in, up to a cut to black)
  look embossed and grainy, the I picture at 72 too. That is the film as encoded (a fast pan over the hangar at about
  3.2 Mbit/s, progressive): ffmpeg decodes the same pictures (45 dB, `film_dump.c`), skipped into or not.

## 3. Audio (port/runtime/audio.c, the RSSD VAG stream in iop.c)

The movie audio is SPU ADPCM, according to the PSS `SShd` header: type 0x10, 48000 Hz, 2
channels, interleave 0x400. The game passes 0x1000-byte blocks through
`SsdSetVagStreamDataStereo` (RSSD 0xb5). The IOP model used to answer stream status 0xb7
with 0. The game read that as "no free blocks", so its sound ring filled up and demux
stalled, which showed as "A seek error has occurred". The model now:

* keeps a 4-block queue that drains at `48000*pitch/0x1000` Hz, timed in vblanks so that
  `XSG_FAST` stays consistent, and answers 0xb7 with `free_blocks << 8`;
* decodes each block (L/R runs of 0x400, the standard 5-filter SPU ADPCM) and writes it to
  ALSA, using the 32-bit `libasound.so.2` through `dlopen`, non-blocking. If the device is
  full, samples are dropped. `XSG_AUDIO=0` keeps the timing but turns sound off.

The scene voice streams (`.vds`) use the same commands, so they are now fed and timed too.
Their interleave is assumed to be the same, but I have not checked it. I also have not
listened to the audio. I only checked it: L/R correlation is 0.41 at interleave 0x400 and
below 0 at 0x800/0x1000 on prologue.pss, and the ALSA device opens.

## 4. Licence notes

Nothing from FFmpeg is used: mpeg2dec.c is new code (see the note at the top). libasound is loaded with
`dlopen` at run time (LGPL, not linked). The PSS demuxer, ES scanner and ADPCM decoder are
new code written from the public format descriptions (ISO/IEC 13818-1/-2 headers, SPU ADPCM
filter coefficients).

## 5. Screenshots (port/docs/screenshots/, git-ignored)

| file | what it shows |
|---|---|
| `stage8_prologue_3600.png` | prologue.pss: lake under clouds, caption "20xx A.D. Lake Turkana Kenya", clean full frame |
| `stage8_10op_25200.png` | 10OP.pss: Shion seen through a translucent holographic panel, CG lab |
| `stage8_1001_1_36900.png` | 1001_1.pss: Shion at a console, burned-in subtitle "It looks like...the bi-directional link in the V4 field is lagged, too" |
| `stage8_after_movies_41400.png` | after the movies: the SCE01001 event text "Morning, KOS-MOS." (the 3D scene is still black, a known issue from Stage 7) |

## 6. Open points

* The `.vds` interleave and real audio quality have not been checked by listening.
* `Release` builds (`-DCMAKE_BUILD_TYPE=Release`) crash at frame 16. This is not related
  to this work. Build with the default type.
