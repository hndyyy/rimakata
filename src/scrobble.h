#ifndef RK_SCROBBLE_H
#define RK_SCROBBLE_H

#include <stdatomic.h>
#include <stdbool.h>

#include "wifi.h"

/* ListenBrainz: what was heard is sent to a server of one's own, so the listening history is not only on the Disc. The token
 * lies in listenbrainz.txt in the app's folder, the first line; without that file nothing is sent, and nobody is asked. */
void scrobble_start(const char *folder);
void scrobble_stop(void);
/* A token was found, so it may be used. */
bool scrobble_ready(void);
/* Still to be sent. */
int scrobble_waiting(void);
/* One song, as it was heard: the time is taken now. Sent when the Wi-Fi is on anyway, see scrobble_job. */
void scrobble_heard(const char *title, const char *artist, const char *album);
/* Runs on the network thread, through lyrics_along. Returns for how many ms the Wi-Fi had better stay on. */
int scrobble_job(wifi_result network, atomic_bool *stop);

#endif
