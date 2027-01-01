#ifndef RK_PLAYER_H
#define RK_PLAYER_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { PLAYER_IDLE, PLAYER_OPENING, PLAYER_PLAYING, PLAYER_PAUSED, PLAYER_ENDED, PLAYER_BAD_FILE, PLAYER_BAD_AUDIO } player_state;

typedef struct {
    player_state state;
    int32_t position_ms, duration_ms;
    unsigned int serial; /* which player_play call this answers */
    int out_rate;        /* what goes to the DAC or the headphones, 0 when nothing is open */
    int raised;          /* 2 when every frame became two, 1 when nothing was added */
    float gain_db;       /* from ReplayGain, as really used */
    unsigned int turns;  /* how often the music went on with the next song by itself */
    uint64_t song;       /* hash_text of the path of the song that is heard */
} player_status;

bool player_start(void (*changed)(void));
void player_stop(void);
/* Whether what the tags say about loudness is used, and how much louder or softer everything is. Safe from any thread; it
 * takes effect with the next song, or at once when it plays. */
void player_gain(bool from_tags, double preamp_db);
unsigned int player_play(const char *path, int32_t position_ms, bool paused);
/* What follows without a break when the song is over; "" for nothing. Playing or going on uses it up. When it can't follow
 * like that, because it is broken or needs another sample rate, the song ends as if nothing had been said. */
void player_next(const char *path);
void player_pause(bool paused);
void player_seek(int32_t position_ms);
/* Position of the sound that is coming out right now. */
player_status player_get(void);

#endif
