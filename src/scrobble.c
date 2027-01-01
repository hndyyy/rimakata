#include "scrobble.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "http.h"
#include "util.h"

#define WAITING_MOST 20 /* nobody sends more than this after a day off the network */
#define SENT_EACH 3     /* so many per turn, so a long list still lets the lyrics go first */
#define TOKEN_MOST 200

static const http_server listenbrainz = {.host = "api.listenbrainz.org", .port = "443", .base = ""};

typedef struct {
    int64_t at;
    char title[256], artist[256], album[256];
} listen;

static listen waiting[WAITING_MOST];
static int count;
static char token[TOKEN_MOST];

void scrobble_stop(void)
{
    count = 0;
    token[0] = '\0';
}

void scrobble_start(const char *folder)
{
    scrobble_stop();
    if (!folder || !*folder)
        return;
    char where[700];
    snprintf(where, sizeof(where), "%s/listenbrainz.txt", folder);
    char *data = read_file(where, 4096, NULL);
    if (!data)
        return;
    char *row = data;
    while (*row == ' ' || *row == '\t')
        ++row;
    size_t n = strcspn(row, "\r\n");
    if (n >= sizeof(token))
        n = sizeof(token) - 1;
    memcpy(token, row, n);
    token[n] = '\0';
    free(data);
    /* A token of ListenBrainz is 32 to 100 letters and signs; anything else is a mistake in the file. */
    size_t length = strlen(token);
    if (length < 16)
        token[0] = '\0';
    else
        note("listenbrainz: token of %zu letters", length);
}

bool scrobble_ready(void)
{
    return token[0] != '\0';
}

int scrobble_waiting(void)
{
    return count;
}

void scrobble_heard(const char *title, const char *artist, const char *album)
{
    if (!scrobble_ready() || !title || !*title)
        return;
    if (count == WAITING_MOST) { /* the oldest goes: it is long past being sent */
        memmove(waiting, waiting + 1, sizeof(waiting[0]) * (size_t)(count - 1));
        --count;
    }
    listen *one = &waiting[count++];
    time_t now = time(NULL);
    one->at = now > 0 ? (int64_t)now : 0;
    text_clean(one->title, sizeof(one->title), title);
    text_clean(one->artist, sizeof(one->artist), artist ? artist : "");
    text_clean(one->album, sizeof(one->album), album ? album : "");
}

/* JSON has no room for these as they stand. */
static void add_text(char *out, size_t size, const char *in)
{
    size_t used = strlen(out);
    for (const char *p = in; *p && used + 8 < size; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c == '"' || c == '\\') {
            out[used++] = '\\';
            out[used++] = (char)c;
        } else if (c < 0x20) {
            used += (size_t)snprintf(out + used, size - used, "\\u%04x", c);
        } else
            out[used++] = (char)c;
    }
    out[used] = '\0';
}

/* One listen, as ListenBrainz wants it. */
static void body_of(char *out, size_t size, const listen *one)
{
    char title[600], artist[600], album[600];
    title[0] = artist[0] = album[0] = '\0';
    add_text(title, sizeof(title), one->title);
    add_text(artist, sizeof(artist), one->artist);
    add_text(album, sizeof(album), one->album);
    snprintf(out, size,
             "{\"listen_type\":\"single\",\"payload\":[{\"listened_at\":%lld,\"track_metadata\":{\"artist_name\":\"%s\",\"track_name\":\"%s\"%s%s%s,"
             "\"additional_info\":{\"submission_client\":\"Rimakata\"}}}]}",
             (long long)one->at, artist, title, album[0] ? ",\"release_name\":\"" : "", album, album[0] ? "\"" : "");
}

int scrobble_job(wifi_result network, atomic_bool *stop)
{
    if (network != WIFI_OK || !scrobble_ready() || !count)
        return 0;
    char auth[TOKEN_MOST + 32];
    snprintf(auth, sizeof(auth), "Authorization: Token %s", token);
    int sent = 0;
    while (sent < SENT_EACH && count && !*stop) {
        char body[2200], *answer = NULL;
        int rest = 0;
        body_of(body, sizeof(body), &waiting[0]);
        int status = http_post(&listenbrainz, "/1/submit-listens", body, auth, &answer, &rest, stop);
        free(answer);
        if (status < 200 || status >= 300) {
            note("listenbrainz: %d", status);
            break;
        }
        memmove(waiting, waiting + 1, sizeof(waiting[0]) * (size_t)(count - 1));
        --count;
        ++sent;
    }
    /* What is still waiting goes with the next chance; the Wi-Fi needn't stay on for it. */
    return 0;
}
