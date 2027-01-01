#ifndef RK_BT_H
#define RK_BT_H

#include <stdbool.h>
#include <stddef.h>

/* Bluetooth headphones through the firmware's own BlueZ and BlueALSA. The launcher stops both when an app opens, so
 * bt.sh starts them again; what was paired on the Disc is known here too. */
typedef enum { BT_OFF, BT_STARTING, BT_READY, BT_SCANNING, BT_CONNECTING, BT_CONNECTED } bt_state;
typedef enum { BT_FINE, BT_NO_START, BT_NO_LINK, BT_LOST } bt_problem;

typedef struct {
    char address[18], name[100];
    bool paired;
} bt_device;

typedef struct {
    bt_state state;
    bt_problem problem;  /* of the last thing that was tried */
    char linked[18];     /* in use, or being connected */
    unsigned int joins;  /* how often headphones were connected so far */
    int count;
    bt_device list[24];
} bt_status;

/* slow: a file that is made when this Disc doesn't take the chip's firmware at full speed. */
bool bt_start(const char *script, const char *slow, void (*changed)(void));
void bt_stop(void);
void bt_get(bt_status *out);
/* These return at once; the answer shows up in bt_get. To connect and to let go is seen there right away, long before it is done. */
void bt_turn(bool on);
void bt_scan(void);
/* Known headphones that are out of reach are tried again for a few minutes. After that they still come back when they
 * connect by themselves. */
void bt_connect(const char *address);
void bt_disconnect(void);
/* The sound broke off although nobody asked for that. Asks for it again without breaking a link that is still there. */
void bt_again(void);
/* "AA:BB:CC:DD:EE:FF" and nothing else, for it ends up in commands. */
bool bt_is_address(const char *s);
/* What the headphones and the radio agreed on: "SBC", "AAC", "aptX" and the like. Costs a moment, so it is asked once for each
 * pair of headphones that is connected. False when nobody says. */
bool bt_codec(const char *address, char *out, size_t size);

/* For tests. The addresses that are connected right now, or -1 when the system can't tell; and how often to look. */
extern int (*bt_links)(char (*list)[18], int max);
extern int bt_look_ms;

#endif
