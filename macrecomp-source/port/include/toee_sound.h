/* Part of the ToEE port, used by the files in this folder; MIT, copyright 2026 paulonezero. */
/* Miles Sound System layer (shim/toee_sound.c). */
#ifndef TOEE_SOUND_H
#define TOEE_SOUND_H

#include <stddef.h>
#include <stdint.h>

/* Reads a whole file by the name the game uses (it may live in an archive). Returns malloc'ed
 * bytes and their count, or NULL. */
typedef uint8_t *(*toee_sound_file_reader_t)(const char *name, size_t *size);
void toee_sound_set_file_reader(toee_sound_file_reader_t reader);

/* The folder that receives the game's writes; streams are looked for there before the game folder. */
void toee_sound_set_overlay_dir(const char *dir);

/* One more source for the mixer (video sound): fn adds n frames of 44100 Hz stereo into out, on
 * the mixer's thread. Returns 0 when no mixer runs (sound off or not started by the game). */
typedef void (*toee_sound_source_t)(float *out, uint32_t n);
int toee_sound_set_source(toee_sound_source_t fn);

/* Decoder and mixer checks without a device; returns the number of failures. */
int toee_sound_selftest(const char *folder);

#endif
