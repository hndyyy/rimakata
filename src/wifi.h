#ifndef RK_WIFI_H
#define RK_WIFI_H

#include <stdatomic.h>
#include <stdbool.h>

typedef struct {
    char name[33 * 3];   /* for the screen */
    char hex[65];        /* the real name */
    int signal, mhz;     /* where it is heard best */
    bool open, usable, saved;
    bool disc;           /* known from the Disc's own Settings */
} wifi_net;

typedef enum { WIFI_OK, WIFI_NO_NETWORK, WIFI_FAILED } wifi_result;

/* Everything here blocks, so it runs on the network thread. The radio is only on between up/scan and down. */
/* disc: the Disc's own network file. Its networks are used as they are and never changed. */
void wifi_init(const char *script, const char *disc);
/* How many of them there are. */
int wifi_from_disc(void);
bool wifi_has_saved(void);
int wifi_scan(wifi_net *list, int max, atomic_bool *stop);
wifi_result wifi_up(atomic_bool *stop);
void wifi_down(void);
/* Empty password: open network. False when the password can't be right. */
bool wifi_save(const char *hex, const char *password);
void wifi_forget(const char *hex);
/* The one that was picked by hand is looked for first from now on, on that channel. 0: nobody knows where it is, so nothing goes first. */
void wifi_first(const char *hex, int mhz);
/* First line the name, second line the password. */
bool wifi_import(const char *path);
/* Whether the networks of the Disc's Settings count here. They do at first. */
void wifi_use_disc(bool on);

#endif
