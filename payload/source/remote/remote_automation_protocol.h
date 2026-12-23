#ifndef HARMONY_REMOTE_AUTOMATION_PROTOCOL_H
#define HARMONY_REMOTE_AUTOMATION_PROTOCOL_H

#include <stdint.h>

/* Local, root-only, connected Unix-domain packet socket. A connection owns
 * its grabs until release, disconnect or expiry. The protocol is local to the
 * handset and both peers use the native fixed-width integer representation. */
#define REMOTE_AUTOMATION_SOCKET "harmony-ng.remote-input.v1"
#define REMOTE_AUTOMATION_VERSION 1
#define REMOTE_AUTOMATION_REPLY_MAX 1024
#define REMOTE_AUTOMATION_MAX_MS 10000
#define REMOTE_AUTOMATION_LEASE_MS 60000

enum remote_automation_op {
    RA_ACQUIRE = 1,
    RA_STATE,
    RA_BEGIN_TOUCH,
    RA_BEGIN_KEY,
    RA_FINISH,
    RA_RELEASE,
    RA_ABORT,
    RA_JUMP
};

/* Named navigation destinations. Jump requests never execute a setting or a
 * device command. RA_JUMP uses a=destination, b=device index (device only). */
enum remote_automation_destination {
    RA_DEST_ACTIVITIES = 1, RA_DEST_DEVICES, RA_DEST_ACTIVITY_COMMANDS,
    RA_DEST_NUMPAD, RA_DEST_FAVORITES, RA_DEST_GESTURES,
    RA_DEST_SETTINGS, RA_DEST_PREFERENCES, RA_DEST_DISPLAY, RA_DEST_CONTROLS,
    RA_DEST_POWER, RA_DEST_SYSTEM, RA_DEST_UPDATES, RA_DEST_THEMES,
    RA_DEST_GRAPHIC_THEMES, RA_DEST_COLOUR_THEMES, RA_DEST_WALLPAPER,
    RA_DEST_THEME_SCHEDULE, RA_DEST_DAY_THEME, RA_DEST_NIGHT_THEME,
    RA_DEST_DEVICE
};

typedef struct {
    uint32_t version;
    uint32_t op;
    int32_t a, b, c, d;
    uint32_t rf_allowed;
} remote_automation_request_t;

#endif
