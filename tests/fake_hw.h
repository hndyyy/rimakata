#ifndef FAKE_HW_H
#define FAKE_HW_H
#include <stdatomic.h>
#include <stdbool.h>
/* Knobs and counters of the pretend Disc. Any broken SDK rule aborts the test. */
typedef struct {
    int max_period;       /* pcm_open refuses longer periods; 0 = no limit */
    int pcm_open_fails, dac_open_fails, write_fails; /* how many times to fail */
    int no_delay;         /* the driver can't tell how much is waiting */
    double speed;         /* of the sound chip against the system clock; 0 = the same */
    int runaway;          /* writes return at once, as if the sound were already played */
    long long silent;     /* frames that went to a PCM nobody hears */
    int usb_card, usb_most_bytes, usb_most_rate, usb_gone; /* a DAC on the cable: its number, best sample and rate; pulled out */
    int usb_format; /* bytes of a sample, last opened */
    int taken_back, keeps_all; /* how often the driver gave back what waits, and whether it refuses to */
    int edge;                  /* it gives back so much that this begins 6 frames before a multiple of it; 0: as much as it is asked for */
    int only_rate;        /* pcm_open refuses other rates; 0 = none */
    int dac_opens, dac_powered, pcm_opens, underruns;
    int percent_left, percent_right; /* attenuation last set */
    int filter, dre;
    int screen, touch, screen_changes, touch_fails; /* how many times the touch panel refuses to sleep or wake */
    void (*on_light)(void); /* called when the light comes up, before anything else can be drawn */
    atomic_int card_ms;     /* how long the card takes until what was written is really on it */
    atomic_int crash_ms;    /* the same for the last words of a crash */
    int put_in_place;       /* files that took the place of another one on the card, or were new there */
    void (*on_folder)(void); /* called before a folder is opened to be read */
    const char *hides, *shuts; /* what has this in its name is left out when a folder is read, as when a part of the card can't be read; folders with this in their name can't be opened */
    int child_stays;        /* a program that can't end: the kernel holds it */
    long long space[2][2];  /* bytes of the card and of the Disc's own memory: all, and what is left; -1: it can't be read, -2: no card is there, only its folder */
    atomic_int space_ms, space_asked, space_at_once; /* how long it takes to find that out, how often that was asked, and by how many at the same time */
    int card_capitals;      /* as on a real card, a file put in the place of one whose name differs in capitals only keeps the name of that */
    int card_fails;         /* the card is gone when the entry of a new file is to be written (1), or only after that (2) */
    int key_code, key_value;
    long long frames;     /* played so far */
    int *heard;           /* left channel of everything played */
    long long heard_room;
} fake_hw;
extern fake_hw hw;
void fake_key(int code, int value);
struct pcm;
long fake_take_back(struct pcm *p, unsigned long n);
void fake_reset(void);
bool fake_card_settled(void); /* the card knows all files that were put in place; asking starts over */
#endif
