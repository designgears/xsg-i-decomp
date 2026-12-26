/*
 * Mods, game side: sounds as WAV files and films (port/runtime/mods_sound.c, port/docs/MODS.md "Sound, music, voices and films").
 */
#ifndef XSG_MODS_SOUND_H
#define XSG_MODS_SOUND_H

#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* path ("sound\\vda\\s191000.vds", as xsg_mod_open has it) made from a mod's WAV files, malloc'd, in the disc's
 * format: a voice stream from files/<path without its extension>.wav, a bank with sounds from files/<path>/NN.wav.
 * 1 when made (*wav: the file it came from, a bank's first; good until the next call), 0 when no mod has a WAV for it or none of them could be taken (the log says why). */
int xsg_mods_sound_file(const char *path, unsigned char **data, uint32_t *size, const char **wav);

/* 0 when a mod's film (path "movie\\mpeg2\\X.pss", file the mod's, f open on it and left at its start) is one the
 * game cannot play, said in the log: the disc's is played then.  1 for any other file. */
int xsg_mods_film_ok(const char *path, const char *file, FILE *f);

/* mods_music.c: a piece of music as one WAV, played by the mixer in place of the piece's notes.
 * mods_sound.c hands it over when the game sends the driver the piece (sum: the checksum at its 4): pcm 48000 Hz
 * stereo, malloc'd and taken over, its loop in frames (-1: none).  0 when there is no room for it (all held pieces
 * play). */
int xsg_mods_music_add(uint32_t sum, const char *wav, int16_t *pcm, long frames, long loop_start, long loop_end);
int xsg_mods_music_has(uint32_t sum, const char *wav);   /* already made from that WAV */
void xsg_mods_music_forget(void);                        /* the mods changed: the pieces go */
/* iop_sound.c, on the sound thread: whether a voice's notes are not to be heard (its channel belongs to a piece a
 * WAV plays), and the WAVs onto the mix after each stretch of it, at music_gain (Q15, the player's music volume). */
int xsg_mods_music_voice(const void *channel);
void xsg_mods_music_mix(int16_t *out, int frames, int music_gain);

/* src/main/xgl_sound.c xglSoundSendSmd2: a piece of music (an SMD, from a file or a scene's archive) is about to be
 * sent to the driver: a mod's WAV of that piece is made ready for the mixer. */
void xsg_mods_music_sent(const void *smd);

/* src/main/xgl_sound.c: the pitch (0x1000 = 48000 Hz) the stream about to be opened is played at, so that a WAV
 * is made at the rate the game plays it. */
void xsg_mod_stream_pitch(int pitch);

#ifdef __cplusplus
}
#endif

#endif
