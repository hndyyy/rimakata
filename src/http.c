#include "http.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/ssl.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#include "clock.h"
#include "util.h"

#define STEP_MS 250
#define TOTAL_MS 20000
#define MAX_ANSWER (1 << 20)
#define MAX_HEAD 16384

extern const char rk_roots[];
extern const size_t rk_roots_size;

static mbedtls_entropy_context entropy;
static mbedtls_ctr_drbg_context random_state;
static mbedtls_x509_crt roots;
static bool ready;

#ifdef RK_TEST
atomic_int test_idle_ms = 15000;
#define IDLE_MS test_idle_ms
#else
#define IDLE_MS 15000
#endif

bool http_init(void)
{
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&random_state);
    mbedtls_x509_crt_init(&roots);
    ready = mbedtls_ctr_drbg_seed(&random_state, mbedtls_entropy_func, &entropy, NULL, 0) == 0 &&
            mbedtls_x509_crt_parse(&roots, (const unsigned char *)rk_roots, rk_roots_size) == 0;
    return ready;
}

void http_free(void)
{
    mbedtls_x509_crt_free(&roots);
    mbedtls_ctr_drbg_free(&random_state);
    mbedtls_entropy_free(&entropy);
    ready = false;
}

static bool wait_fd(int fd, short events, uint64_t end, atomic_bool *stop)
{
    while (!*stop && now_ms() < end) {
        struct pollfd p = {.fd = fd, .events = events};
        int n = poll(&p, 1, STEP_MS);
        if (n > 0)
            return true;
        if (n < 0 && errno != EINTR)
            return false;
    }
    return false;
}

static int dial(const http_server *server, uint64_t end, atomic_bool *stop)
{
    struct addrinfo hints = {.ai_socktype = SOCK_STREAM, .ai_family = AF_UNSPEC}, *list = NULL;
    if (getaddrinfo(server->host, server->port, &hints, &list))
        return -1;
    int fd = -1;
    for (struct addrinfo *a = list; a && !*stop && now_ms() < end; a = a->ai_next) {
        fd = socket(a->ai_family, a->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, a->ai_protocol);
        if (fd < 0)
            continue;
        uint64_t limit = now_ms() + 6000;
        int error = connect(fd, a->ai_addr, a->ai_addrlen) == 0 ? 0 : errno;
        if (error == EINPROGRESS && wait_fd(fd, POLLOUT, limit < end ? limit : end, stop)) {
            socklen_t n = sizeof(error);
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &n);
        }
        if (!error)
            break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(list);
    return fd;
}

static int tls_send(void *fd, const unsigned char *data, size_t length)
{
    ssize_t n = send(*(int *)fd, data, length, MSG_NOSIGNAL);
    return n >= 0 ? (int)n : errno == EAGAIN || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static int tls_receive(void *fd, unsigned char *data, size_t length)
{
    ssize_t n = recv(*(int *)fd, data, length, 0);
    return n >= 0 ? (int)n : errno == EAGAIN || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

/* True when the call should be made again. */
static bool again(int result, int fd, uint64_t end, atomic_bool *stop)
{
    return (result == MBEDTLS_ERR_SSL_WANT_READ && wait_fd(fd, POLLIN, end, stop)) ||
           (result == MBEDTLS_ERR_SSL_WANT_WRITE && wait_fd(fd, POLLOUT, end, stop));
}

static bool trusted(const mbedtls_ssl_context *ssl)
{
    uint32_t flags = mbedtls_ssl_get_verify_result(ssl);
    /* Without a clock the dates are ignored; everything else must hold. */
    if (clock_lost())
        flags &= ~(uint32_t)(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
    return flags == 0;
}

/* most: 0 for a short answer, all of which has to be there in time; otherwise the size of the file. That may come in small
 * pieces, each with its length written before it. */
static int talk(const http_server *server, const char *path, size_t most, const char *method, const char *payload, const char *auth, char **body, size_t *size, int *rest, atomic_int *count, atomic_bool *stop)
{
    *body = NULL;
    *size = 0;
    *rest = 0;
    uint64_t end = now_ms() + TOTAL_MS;
    size_t limit = most ? most + most / 32 + MAX_HEAD : MAX_ANSWER, step = most ? limit : 32768;
    int fd = ready ? dial(server, end, stop) : -1;
    if (fd < 0)
        return -1;
    int status = -1, result;
    char *data = NULL;
    size_t used = 0, room = 0;
    int64_t came = 0;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config config;
    mbedtls_x509_crt extra;
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&config);
    mbedtls_x509_crt_init(&extra);
    if (mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT))
        goto done;
    if (server->extra_root &&
        mbedtls_x509_crt_parse(&extra, (const unsigned char *)server->extra_root, strlen(server->extra_root) + 1))
        goto done;
    /* Optional here because the dates are judged in trusted(), before anything is sent. */
    mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_OPTIONAL);
    mbedtls_ssl_conf_ca_chain(&config, server->extra_root ? &extra : &roots, NULL);
    mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random_state);
    if (mbedtls_ssl_setup(&ssl, &config) || mbedtls_ssl_set_hostname(&ssl, server->host))
        goto done;
    mbedtls_ssl_set_bio(&ssl, &fd, tls_send, tls_receive, NULL);
    while ((result = mbedtls_ssl_handshake(&ssl)) && again(result, fd, end, stop))
        ;
    if (result || !trusted(&ssl)) {
        note("TLS with %s: %d, certificate flags 0x%x", server->host, result,
                (unsigned)mbedtls_ssl_get_verify_result(&ssl));
        goto done;
    }
    if (*stop) /* nobody wants it any more, or it isn't allowed any more: then it isn't sent */
        goto done;
    char request[2600];
    const char *accept = server->accept ? server->accept : "application/json";
    size_t plen = payload ? strlen(payload) : 0;
    int length;
    if (payload && auth)
        length = snprintf(request, sizeof(request),
                          "%s %s%s HTTP/1.1\r\nHost: %s\r\nUser-Agent: Rimakata/" RK_VERSION "\r\nAccept: %s\r\n"
                          "Content-Type: application/json\r\nContent-Length: %zu\r\nAuthorization: %s\r\n"
                          "Connection: close\r\n\r\n", method, server->base, path, server->host, accept, plen, auth);
    else if (payload)
        length = snprintf(request, sizeof(request),
                          "%s %s%s HTTP/1.1\r\nHost: %s\r\nUser-Agent: Rimakata/" RK_VERSION "\r\nAccept: %s\r\n"
                          "Content-Type: application/json\r\nContent-Length: %zu\r\n"
                          "Connection: close\r\n\r\n", method, server->base, path, server->host, accept, plen);
    else
        length = snprintf(request, sizeof(request),
                          "%s %s%s HTTP/1.1\r\nHost: %s\r\nUser-Agent: Rimakata/" RK_VERSION "\r\nAccept: %s\r\n"
                          "Connection: close\r\n\r\n", method, server->base, path, server->host, accept);
    if (length < 0 || (size_t)length >= sizeof(request))
        goto done;
    for (int sent = 0; sent < length;) {
        result = mbedtls_ssl_write(&ssl, (unsigned char *)request + sent, (size_t)(length - sent));
        if (result > 0)
            sent += result;
        else if (!again(result, fd, end, stop))
            goto done;
    }
    for (size_t sent = 0; sent < plen;) {
        result = mbedtls_ssl_write(&ssl, (unsigned char *)payload + sent, plen - sent);
        if (result > 0)
            sent += (size_t)result;
        else if (!again(result, fd, end, stop))
            goto done;
    }
    status = HTTP_UNHEARD;
    for (;;) {
        if (used + 4096 > room) {
            char *more = room < limit ? realloc(data, room + step + 1) : NULL;
            if (!more)
                goto done;
            data = more;
            room += step;
        }
        result = mbedtls_ssl_read(&ssl, (unsigned char *)data + used, room - used);
        if (result > 0) {
            if (!used)
                came = clock_awake();
            used += (size_t)result;
            if (most)
                end = now_ms() + (uint64_t)IDLE_MS;
            if (count)
                *count = (int)used;
        } else if (!again(result, fd, end, stop))
            break;
    }
    /* A cut-off answer shows up as an incomplete body in http_parse or as broken JSON. */
    if (used && !*stop) {
        data[used] = '\0';
        char *start;
        int said = http_parse(data, used, &start, size, rest);
        if (said > 0) {
            status = said;
            clock_hear(data, came); /* the head ends in '\0' now */
            memmove(data, start, *size + 1);
            *body = data;
            data = NULL;
        }
    }
    mbedtls_ssl_close_notify(&ssl);
done:
    free(data);
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&config);
    mbedtls_x509_crt_free(&extra);
    close(fd);
    return status;
}

static atomic_bool in_vain, reached; /* since http_unanswered() was asked the last time */

static int noted(int status, const atomic_bool *stop)
{
    if (status >= 0 || status == HTTP_UNHEARD) /* it was sent, so there is a way out, whoever stays silent after that */
        reached = true;
    else if (!*stop)
        in_vain = true;
    return status;
}

bool http_unanswered(void)
{
    bool way = atomic_exchange(&reached, false);
    return atomic_exchange(&in_vain, false) && !way;
}

int http_get(const http_server *server, const char *path, char **body, int *rest, atomic_bool *stop)
{
    size_t size;
    return noted(talk(server, path, 0, "GET", NULL, NULL, body, &size, rest, NULL, stop), stop);
}

int http_post(const http_server *server, const char *path, const char *payload, const char *auth, char **body, int *rest, atomic_bool *stop)
{
    size_t size;
    return noted(talk(server, path, 0, "POST", payload, auth, body, &size, rest, NULL, stop), stop);
}

int http_fetch(const http_server *server, const char *path, size_t most, char **body, size_t *size, atomic_int *count, atomic_bool *stop)
{
    int rest;
    return noted(talk(server, path, most, "GET", NULL, NULL, body, size, &rest, count, stop), stop);
}

int http_parse(char *data, size_t length, char **body, size_t *size, int *rest)
{
    int status;
    *rest = 0;
    *size = 0;
    char *split = strstr(data, "\r\n\r\n");
    if (!split || strncmp(data, "HTTP/1.", 7) || sscanf(data, "HTTP/1.%*d %d", &status) != 1 || status < 100 || status > 599)
        return -1;
    split[2] = '\0';
    char *in = split + 4;
    size_t left = length - (size_t)(in - data);
    long wanted = -1;
    bool chunked = false;
    for (char *row = strstr(data, "\r\n"); row; row = strstr(row, "\r\n")) {
        row += 2;
        if (!strncasecmp(row, "Content-Length:", 15))
            wanted = strtol(row + 15, NULL, 10);
        if (!strncasecmp(row, "Transfer-Encoding:", 18))
            for (char *p = row; *p && *p != '\r'; ++p)
                chunked |= !strncasecmp(p, "chunked", 7);
        if (!strncasecmp(row, "Retry-After:", 12)) { /* a date reads as 0: the clock of the Disc can't tell when that is */
            long seconds = strtol(row + 12, NULL, 10);
            *rest = seconds < 0 ? 0 : seconds > 86400 ? 86400 : (int)seconds;
        }
    }
    *body = in;
    if (!chunked) {
        if (wanted >= 0 && (size_t)wanted > left)
            return -1;
        *size = wanted >= 0 ? (size_t)wanted : left;
        in[*size] = '\0';
        return status;
    }
    char *out = in;
    for (;;) {
        char *stop;
        if (!left || !isxdigit((unsigned char)*in))
            return -1;
        unsigned long piece = strtoul(in, &stop, 16);
        char *line = strstr(stop, "\r\n");
        if (!line)
            return -1;
        left -= (size_t)(line + 2 - in);
        in = line + 2;
        if (!piece)
            break;
        if (piece > left || left - piece < 2)
            return -1;
        memmove(out, in, piece);
        out += piece;
        in += piece + 2;
        left -= piece + 2;
    }
    *out = '\0';
    *size = (size_t)(out - *body);
    return status;
}

bool http_encode(char *out, size_t size, const char *text)
{
    size_t used = strlen(out);
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        bool plain = isalnum(*p) || strchr("-_.~", *p);
        if (used + 4 > size)
            return false;
        used += (size_t)snprintf(out + used, size - used, plain ? "%c" : "%%%02X", *p);
    }
    return true;
}

bool http_wifi_key(const char *password, const unsigned char *ssid, size_t ssid_length, char out[65])
{
    unsigned char key[32];
    if (mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA1, (const unsigned char *)password, strlen(password), ssid, ssid_length,
                                      4096, sizeof(key), key))
        return false;
    for (int i = 0; i < 32; ++i)
        sprintf(out + i * 2, "%02x", key[i]);
    return true;
}
