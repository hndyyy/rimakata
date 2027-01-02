#ifndef RK_PLAYER_H
#define RK_PLAYER_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { PLAYER_IDLE, PLAYER_OPENING, PLAYER_PLAYING, PLAYER_PAUSED, PLAYER_ENDED, PLAYER_BAD_FILE, PLAYER_BAD_AUDIO } player_state;

typedef struct {
    player_state state;
    int32_t position_ms, duration_ms;
    unsigned int serial; /* which player_play call this answers */
    int out_rate;        /* what goes to the DAC or the headphones, 0 when nothing is open, or not yet where it was sent */
    int raised;          /* 2 when every frame became two, 1 when nothing was added */
    bool fitted;         /* the headphones take only one rate, and the song has another: it was changed to theirs */
    float gain_db;       /* from ReplayGain, as really used */
    unsigned int turns;  /* how often the music went on with the next song by itself */
    uint64_t song;       /* hash_text of the path of the song that is heard */
} player_status;

bool player_start(void (*changed)(void));
void player_stop(void);
unsigned int player_play(const char *path, int32_t position_ms, bool paused);
/* What follows without a break when the song is over; "" for nothing. Playing or going on uses it up. When it can't follow
 * like that, because it is broken or the way out would have to begin anew for its sample rate, the song ends as if nothing had been said. */
void player_next(const char *path);
void player_pause(bool paused);
void player_seek(int32_t position_ms);
/* Replay gain: from_tags uses what the tags say; preamp_db is added to everything. */
void player_gain(bool from_tags, double preamp_db);
/* Position of the sound that is coming out right now. */
player_status player_get(void);

#endif
