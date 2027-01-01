#ifndef RK_LISTS_H
#define RK_LISTS_H

#include <stdbool.h>

#include "library.h"

/* Favourites and playlists, kept as .m3u8 files so a computer can read and write them too.
 * Other .m3u and .m3u8 files on the card are listed as well, but never changed. */
/* stock: folder with what the Disc's own player has, see stock.h; memory: file that remembers which of its favourites
 * were taken over already, so one that is unliked here doesn't come back. */
void lists_init(const char *folder, const char *music_root, const char *stock, const char *memory);
void lists_free(void);
/* Looks at the folder and at what the scan found. Call after the library changed. */
void lists_refresh(const library *lib);

int lists_count(void);
const char *lists_name(int i);
bool lists_ours(int i); /* made here, so it may be changed */
bool lists_from_disc(int i);
int lists_find(const char *name);
/* The songs of a list that exist in the library; caller frees. NULL: it can't be read. Then it can't be changed either, and
 * neither can one that couldn't be read in full, or what is missing here would be gone from the card as well. */
int *lists_tracks(int i, const library *lib, int *count);
int lists_size(int i); /* songs found last time */

/* -1 when it can't be made. An empty name gets "Playlist 1", "Playlist 2" and so on. */
int lists_create(const char *name);
/* Its new number: they are sorted by name. The same number and nothing written for the name it has, or for an empty one. */
#define LISTS_FAILED -1
#define LISTS_TAKEN -2
int lists_rename(int i, const char *name);
bool lists_add(int i, const char *song);
/* The ones of these songs that aren't in it yet. How many that were, or -1 when it can't be changed. */
int lists_add_all(int i, const library *lib, const int *tracks, int count);
/* The song at this place of lists_tracks. */
bool lists_remove(int i, const library *lib, int place);
/* The song at one of these places to another one of them, and a song in between them, or after the last. */
bool lists_move(int i, const library *lib, int from, int to);
bool lists_put(int i, const library *lib, int place, const char *song);
bool lists_delete(int i);
/* Lists that came with the card or from the Disc are only read. Importing makes one of our own with the songs they name that are
 * on the card, under the same name. How many were made; one that is already there is left alone. The page has to be made anew
 * afterwards, see lists_refresh. */
int lists_import(const library *lib);
/* A copy of one of ours, as a plain .m3u where a computer can read it, for the way back to a card with other software. */
bool lists_export(int i, const char *to);

bool likes_has(const char *song);
/* Returns the new state, or the old one when the card can't be written. */
bool likes_toggle(const char *song);
int *likes_tracks(const library *lib, int *count); /* newest first; NULL: they can't be read */
int likes_count(void);

#endif
