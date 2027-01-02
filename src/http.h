#ifndef RK_HTTP_H
#define RK_HTTP_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    const char *host, *port;
    const char *base;       /* what every path of the service begins with */
    const char *extra_root; /* PEM, for tests only */
    const char *accept;     /* the kind of answer that is wanted; NULL: JSON */
} http_server;

bool http_init(void);
void http_free(void);
#define HTTP_UNHEARD -2
/* HTTPS GET. Returns the status code, or less than 0 when there is no usable answer: HTTP_UNHEARD when it was sent all the same.
 * *body is NUL-terminated; caller frees.
 * *rest is how many seconds the server wants to be left alone, 0 when it doesn't say. */
int http_get(const http_server *server, const char *path, char **body, int *rest, atomic_bool *stop);
/* The same for a file of at most so many bytes, of any kind; *size says how many there are. It may take as long as it likes,
 * but not pause for longer than 15 s. *count goes along with what comes in,
 * and that is a little more than the file; it may be NULL. */
int http_fetch(const http_server *server, const char *path, size_t most, char **body, size_t *size, atomic_int *count, atomic_bool *stop);
/* HTTPS POST with a JSON body. auth is the value for the Authorization header, or NULL. *body is NUL-terminated; caller frees. */
int http_post(const http_server *server, const char *path, const char *payload, const char *auth, char **body, int *rest, atomic_bool *stop);
/* Whether the network led nowhere since this was asked the last time: there were questions, and not one of them could even be sent.
 * Those that were called off don't count. */
bool http_unanswered(void);
/* Adds text to out, encoded for a query string. False when it doesn't fit. */
bool http_encode(char *out, size_t size, const char *text);
/* WPA2 key from a password, as 64 hex digits. */
bool http_wifi_key(const char *password, const unsigned char *ssid, size_t ssid_length, char out[65]);
/* Splits an HTTP/1.x answer. Edits data in place, and puts a NUL behind the body. Returns the status, or -1. */
int http_parse(char *data, size_t length, char **body, size_t *size, int *rest);

#endif
