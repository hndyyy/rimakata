#ifndef RK_AUDIO_OUT_H
#define RK_AUDIO_OUT_H

#include <stdbool.h>
#include <stdint.h>

/* DAC session plus PCM. All calls come from the player thread, except the volumes. */
bool ao_open(unsigned int rate);
/* The sample rate it is open with. Headphones have one of their own, whatever was asked for: then ao_fixed is true, and the sound has
 * to be brought to that one. All others get what was asked for. */
unsigned int ao_rate(void);
bool ao_fixed(void);
bool ao_write(const int32_t *frames, unsigned int count);
/* Frames of music written but not heard yet. */
unsigned int ao_delay(void);
/* Whether the stream is being heard. It only begins when enough is waiting. */
bool ao_begun(void);
unsigned int ao_buffer(void);
/* Stops at once and drops what is buffered. Bluetooth headphones are another matter: starting them takes two seconds, so
 * their stream stays open, and what is on its way to them, a fifth of a second, is still heard. */
void ao_stop(void);
/* Keeps such a stream alive with silence while nothing plays. Returns ms until it wants more, or 0 when none is open. */
int ao_rest(void);
/* Closes the PCM and lets the DAC sleep. ao_open wakes it. */
void ao_sleep(void);
void ao_close(void);
/* 0 to 100, for the sockets, for Bluetooth headphones and for a USB DAC. Safe from any thread. */
void ao_set_volume(int percent); /* 0.6 dB a point, 0.9 above 80 */
void ao_set_far_volume(int percent);
void ao_set_usb_volume(int percent); /* 0.6 dB a point; 100 leaves every bit as it is. Louder comes gently, softer at once */
/* What a volume of the sockets that was saved up to 1.3.0 is now. It sounds the same, or a hair softer. */
int ao_volume_before_14(int percent);

/* What the Disc's Settings say about the sound. Call before the first ao_open. */
typedef struct {
    int balance; /* -20 to the left ... 20 to the right, in half dB */
    int filter;  /* 0 to 5, -1: leave it */
    int dre;     /* 0 or 1, -1: leave it */
} ao_tuning;
void ao_tune(const ao_tuning *t);

#define AO_USB "usb"
/* Sends the sound to these Bluetooth headphones or to the USB DAC from the next ao_open on; empty: to the sockets.
 * Safe from any thread. */
void ao_route(const char *address);
bool ao_wireless(void);
typedef enum { AO_SOCKETS, AO_CABLE, AO_WIRELESS } ao_kind;
ao_kind ao_way(void); /* where it goes; ao_wireless is short for the last of them */
void ao_arrive(void);  /* what was opened last is known in all its parts */
bool ao_arrived(void); /* false from the ao_route that sends it another way until then */
/* How many bits a sample has on its way to the USB DAC, 0 when none is open. */
int ao_usb_bits(void);
extern const char *ao_alsa_library;
/* Asks the driver of the DAC for the last frames it was given. The tests have a driver of their own. */
struct pcm;
extern long (*ao_take_back)(struct pcm *pcm, unsigned long frames);

#endif
