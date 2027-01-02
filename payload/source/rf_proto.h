#ifndef HARMONY_RF_PROTO_H
#define HARMONY_RF_PROTO_H

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "harmony_limits.h"

#define RF_REPORT_ID 0x20
#define RF_FRAME_SIZE 32
#define RF_PAYLOAD_SIZE 28

/* Message types */
/* Hub -> Remote */
#define RF_MSG_ACTIVITY_SYNC       0x0A  /* Current activity ID + name */
/* RF_MSG_ACTIVITY_SYNC payload[24] */
#define RF_ACT_SYNC_COMPLETE       0x00  /* the activity runs (a switch ended, or steady state) */
#define RF_ACT_SYNC_QUERY          0x01  /* reply to RF_MSG_SYNC_REQUEST (steady-state catch-up) */
#define RF_ACT_SYNC_STARTING       0x02  /* the Hub started a switch to this activity */
#define RF_ACT_SYNC_QUERY_SWITCHING 0x03 /* reply to RF_MSG_SYNC_REQUEST while a switch to this activity runs */
#define RF_MSG_ACTIVITY_LIST_CHUNK 0x0B  /* One activity entry (ACK'd) */
#define RF_MSG_DEVICE_LIST_CHUNK   0x0C  /* One device entry (ACK'd) */
#define RF_MSG_BUTTON_LIST_CHUNK   0x0D  /* One button entry (ACK'd) */
/* RF_BUTTON_LIST_MAX, RF_MAX_ACTIVITIES, RF_MAX_DEVICES, RF_LEGACY_MAX_DEVICES and
 * RF_CONFIRM_KEYS_MAX live in harmony_limits.h (override via -D or HARMONY_LIMITS_OVERRIDE). */
#define RF_SLEEP_TRIGGERS_MAX      RF_MAX_ACTIVITIES /* Sleep Timer hard-key entries a push carries after the start/stop and Help keys: a key of the fallback layout takes one per activity */
#define RF_MSG_SETTINGS_PUSH       0x0E  /* Remote display settings (ACK'd) */
#define RF_MSG_CONFIG_END          0x0F  /* Start/end config push (ACK'd) */
#define RF_MSG_TIME_SYNC           0x10  /* Time & Timezone sync (epoch + tz) */
#define RF_MSG_STEP_LIST_CHUNK     0x11  /* Activity sequence step + delay (ACK'd) */
#define RF_MSG_DEVICE_CMD_CHUNK    0x12  /* One device command name (ACK'd) */

/* Remote -> Hub (device browsing) */
#define RF_MSG_DEVICE_CMD_INDEX    0x13  /* Send device command by index + name prefix */

/* Remote -> Hub */
#define RF_MSG_BUTTON_PRESS        0x14  /* Physical button event */
#define RF_MSG_ACTIVITY_REQUEST    0x15  /* Start/stop activity */
/* RF_MSG_ACTIVITY_REQUEST payload[0..11]: the activity id ("-1" a stop); payload[12]: flags, 0 from
 * older remotes (a switch or a stop; a stop while off does nothing). An older Hub reads only the
 * id: a restart, or a re-send of the power offs, does nothing there (#534). */
#define RF_ACT_REQ_FLAGS_OFF       12
#define RF_ACT_REQ_RESTART         0x01  /* run the running activity's start sequence again: no stop, no switch */
#define RF_ACT_REQ_RESEND_OFF      0x02  /* with "-1" while the Hub is off: send the discrete power offs again (confirmed) */
#define RF_MSG_DEVICE_CMD_REQUEST  0x16  /* Send device command */
#define RF_MSG_SYNC_REQUEST        0x17  /* Ask Hub for current state */
#define RF_MSG_BATTERY_STATUS      0x18  /* Battery percent, charging state, voltage */
#define RF_MSG_REMOTE_CONFIG_BACKUP 0x19 /* Remote settings backup to Hub */
#define RF_MSG_VERSION_REPORT      0x1A  /* Remote running software & config version */
#define RF_MSG_UNPAIR_NOTIFY       0x1B  /* Hub <-> Remote: notify unpair before wiping bonding */
#define RF_MSG_CONFIG_PULL_REQ     0x1C  /* Hub -> Remote: request remote's current config/settings */
#define RF_MSG_SLEEP_REQ           0x1D  /* Hub -> Remote: trigger Suspend-to-RAM / deep sleep */

/* Bidirectional */
#define RF_MSG_ACK                 0x1E  /* Acknowledge by SEQ */
#define RF_MSG_PING                0x1F  /* Keepalive */
/* Remote -> Hub: empty, and never answered. In RF_PM_ACTIVE the remote's radio gets a Hub frame only
 * in the acknowledgement of one it sends, so a remote that waits for an answer sends this to fetch
 * it. The Hub drops it as an unknown type, on purpose (it is not in rf_is_valid_frame()): an answer,
 * as to a ping or a sync query, would queue up before the next one waited for. */
#define RF_MSG_FETCH               0x51

/* OTA Binary Update */
#define RF_MSG_OTA_START           0x22  /* Hub -> Remote: start binary OTA */
#define RF_MSG_OTA_CHUNK           0x23  /* Hub -> Remote: 24-byte binary chunk */
#define RF_MSG_OTA_BLOCK_ACK       0x24  /* Remote -> Hub: ACK per block */
#define RF_MSG_OTA_END             0x25  /* Hub -> Remote: complete / verify checksum */
/* Status of the remote's ACK of RF_MSG_OTA_END: the image is good but could not be installed, the
 * current one is kept */
#define RF_OTA_INSTALL_FAILED      0x07
/* payload[4] of the OTA_START ACK and of every OTA data ACK from a remote that supports the
 * windowed transfer with RF_OTA_DATA frames (below); its ACKs then carry the number of contiguous
 * 26-byte chunks it has in payload[2..3], and the OTA_START ACK the chunk to resume from in
 * payload[6..7] (payload[2..3] stays the 22-byte chunk count for the stop-and-wait transfer). */
#define RF_OTA_WINDOWED            0xF1
/* ACK payload[4] of a streamed config push; payload[2..3] = frames received in order */
#define RF_PUSH_STREAMED           0xF2
/* Returns true when an RF_MSG_ACK belongs exclusively to a streamed chunk transfer (config push
 * or cover chunks) and must not wake rf_send_frame_acked(). An ICON_START ACK for a type-3 cover
 * carries RF_PUSH_STREAMED in payload[4] (per NOW_PLAYING_DESIGN.md §6) and marks payload[5] =
 * RF_ICON_TYPE_MEDIA_COVER so it still completes rf_send_frame_acked(). */
static inline bool rf_ack_is_stream_only(const uint8_t *payload) {
    return payload && payload[4] == RF_PUSH_STREAMED && payload[5] != 3;
}
/* OTA data frame, Hub -> Remote, windowed transfer only. It has no message type: like Logitech's
 * own HOT continuation packets it uses the header byte 0x60 and carries 26 data bytes in the
 * 30-byte Hub frame: 12 <slot> <0x60 | idx[3:0] | ack> <idx[11:4]> <data[26]>, where ack = 0x10
 * asks the remote for an ACK and the chunk index is 12 bits (the remote completes it from the
 * chunk it expects; 64 in flight is far below 4096). The last chunk is shorter: the remote knows
 * the image size from OTA_START. A remote accepts these only while in OTA mode. */
#define RF_OTA_HDR_DATA            0x60
#define RF_OTA_HDR_ACK             0x10
#define RF_OTA_DATA_BYTES          26
/* The same frame with 59 data bytes. It goes in bursts, which need a radio on both sides that has
 * them: the nRF52840 dongle's bulk channel, or a CC2544 with changed firmware (not the stock one). The remote's
 * frames are 21 <number> <0x60 | idx[3:0] | ack> <idx[11:4]> <data[59]>. A remote_ui that takes them
 * puts RF_LARGE_DATA_BYTES in payload[9] of its START ACK and the chunk to resume from, in chunks of this
 * size, in [10..12]. It does not know its CC2544's loop: a Hub that gets no answer to large frames
 * sends the small ones. */
#define RF_LARGE_FRAME_ID          0x21
/* In <number>: the bytes after it are mixed with a pattern. The CC2544 loses some contents nearly every
 * time, so the dongle sends every second round this way. */
#define RF_LARGE_MIXED             0x40
#define RF_LARGE_DATA_BYTES        59
/* Chunk size of the stop-and-wait transfer (RF_MSG_OTA_CHUNK: index, length, 22 data bytes) */
#define RF_OTA_CHUNK_BYTES         22
/* Largest OTA image: chunk counts are 16-bit and the stop-and-wait chunks are the smallest */
#define RF_OTA_MAX_BYTES           (65535u * RF_OTA_CHUNK_BYTES)
/* CC2544 power modes (command 20 <mode> 00 00 00 00 00): Logitech's firmware runs the radio in
 * RF_PM_TRANSFER for the whole of a HOT transfer and in RF_PM_ACTIVE otherwise. In RF_PM_TRANSFER
 * the remote's radio fetches the Hub's queued frames by itself (about 250 a second on a Harmony
 * Ultimate); in RF_PM_ACTIVE it gets one only when it transmits. A remote puts the current mode
 * in byte 1 of every frame it sends (mode | pipe). */
#define RF_PM_ACTIVE               0x20
#define RF_PM_TRANSFER             0x30

/* Custom Icon Push (Hub -> Remote) */
#define RF_MSG_ICON_START          0x26  /* Hub -> Remote: start custom icon transfer */
#define RF_MSG_ICON_CHUNK          0x27  /* Hub -> Remote: 22-byte icon binary chunk */
#define RF_MSG_ICON_END            0x28  /* Hub -> Remote: complete / CRC16 verification */
#define RF_ICON_STATUS_OK              0x00  /* Ready for chunk streaming */
#define RF_ICON_STATUS_ALREADY_EXISTS  0x04  /* Remote already possesses exact icon */
#define RF_ICON_STATUS_BAD_ID         0x05  /* Remote refused the icon id (see rf_icon_id_valid) */
#define RF_ICON_BY_BLOB               0xF3  /* ICON_START ACK payload[2], status OK: the remote takes the icon as
                                               RF_BLOB_KIND_ICON in place of ICON_CHUNK and ICON_END */
#define RF_ICON_ID_MAX                 19    /* ICON_START payload[5..24]: id + terminating zero */
#define RF_ICON_MAX_BYTES              16384 /* largest icon file either side accepts */
#define RF_ICON_TYPE_MEDIA_COVER       3     /* Now Playing cover PNG in RAM (/tmp/media_covers) */
#define RF_MEDIA_COVER_MAX_BYTES       8192  /* max PNG size for icon type 3 */
#define RF_MEDIA_COVER_CACHE_DIR       "/tmp/media_covers"

/* Update Management */
#define RF_MSG_OTA_REQUEST         0x29  /* Remote -> Hub: request Hub to start binary OTA */
#define RF_MSG_UPDATE_NOTIFY       0x2A  /* Hub -> Remote: notify remote of pending config or OTA update */

/* Config push additions, sent only to remotes that report the matching capability */
#define RF_MSG_ACT_DEVICES_CHUNK   0x2B  /* Hub -> Remote: devices one activity uses (ACK'd) */
#define RF_MSG_NAME_TAIL_CHUNK     0x2C  /* Hub -> Remote: rest of an activity or device name (ACK'd) */

/* Help; the Hub sends RF_MSG_HELP_STATUS only in reply to a remote's request */
#define RF_MSG_HELP_REQUEST        0x2D  /* Remote -> Hub: repair the running activity */
#define RF_MSG_HELP_STATUS         0x2E  /* Hub -> Remote: Help progress, or a device to ask about (ACK'd) */
#define RF_MSG_HELP_ANSWER         0x2F  /* Remote -> Hub: whether a device is on (ACK'd) */

/* Hub -> Remote: turn the screen on (ACK'd). A remote in light standby still receives frames;
 * one without this message drops it as unknown and sends no ACK. */
#define RF_MSG_WAKE                0x30

/* Remote -> Hub: the remote's factory identity (ACK'd). payload[0] = length, payload[1..] = the
 * unit id as ASCII (21 characters on current hardware, at most RF_UNIT_ID_MAX; length 0 when the
 * remote has none), payload[RF_UNIT_ID_SKIN_OFF] = the skin id of its mfg partition (0 = not
 * reported; read only when the id is shorter than RF_UNIT_ID_SKIN_OFF). Sent right after every
 * RF_MSG_VERSION_REPORT by remotes that report RF_CAP_UNIT_ID; older remotes pad the skin byte
 * with 0, older Hubs ignore it. */
#define RF_MSG_UNIT_ID             0x31
#define RF_UNIT_ID_MAX             24
#define RF_UNIT_ID_SKIN_OFF        24

/* Skin ids of the Juniper products (the "skin" record of the remote's mfg partition), named as
 * the stock remote UI does (harmony.lua MODEL_NAME); any other skin is "Harmony Touch" there */
#define RF_SKIN_ULTIMATE        0x64
#define RF_SKIN_ULTIMATE_ONE    0x66
#define RF_SKIN_ULTIMATE_HOME_A 0x69
#define RF_SKIN_ULTIMATE_HOME_B 0x6C
#define RF_SKIN_ELITE           0x6F
#define RF_SKIN_950             0x70
#define RF_SKIN_PRO_2400        0x74

/* Hub -> Remote: the icon of an on-screen button (ACK'd), sent right after its
 * RF_MSG_BUTTON_LIST_CHUNK and only to remotes that report RF_CAP_BUTTON_ICONS. payload[0] = the
 * button's index in the button list (payload[0] of its BUTTON_LIST_CHUNK), payload[1..2] = the
 * icon id, little endian: a stock icon id (remote_stock_icons.c), or a custom icon id
 * (0x8000 set, sent with RF_MSG_ICON_START after the push like the activity and device icons). */
#define RF_MSG_BUTTON_ICON         0x32

/* Sleep Timer (issue #338). RF_MSG_SLEEP_REQUEST payload[0..1] = minutes, little endian: 1..240
 * start the timer for the activity in payload[2..13] (the one the remote shows, NUL-padded; the
 * Hub refuses with RF_SLEEP_OTHER_ACTIVITY when it is no longer in or going to it) or replace its
 * deadline, 0 cancels it, RF_SLEEP_QUERY only asks for the state. RF_MSG_SLEEP_STATUS
 * payload[0] = RF_SLEEP_*, payload[1..2] = the minutes left (RF_SLEEP_ON), little endian;
 * payload[3] = RF_SLEEP_REPLY when it answers a request, whose minutes are echoed in
 * payload[4..5], 0 when the Hub sends the state unasked (the timer changed elsewhere). */
#define RF_MSG_SLEEP_REQUEST       0x33  /* Remote -> Hub: start, cancel or ask about the sleep timer */
#define RF_MSG_SLEEP_STATUS        0x34  /* Hub -> Remote: the sleep timer's state (ACK'd) */
#define RF_MSG_ACT_FLAGS           0x35  /* Hub -> Remote: per-activity UI flags (number pad, favorites, ACK'd) */
#define RF_MSG_CONFIRM_KEY         0x36  /* Hub -> Remote: hard/numpad/gesture key confirm rule (ACK'd) */
#define RF_CONFIRM_KEY_OFF         0x01  /* RF_MSG_CONFIRM_KEY entry flag: the activity asks no confirm for
                                            the code, though the fallback ("-1") does */
/* Promised to open work (docs/HARMONY_RF_PROTOCOL.md): 0x38-0x39 set aside for the remote IR emitter
 * (#682), 0x3F Now Playing (#959), 0x40-0x42 and 0x44-0x45 remote plugins (package transfer, plugin
 * control and data). */
/* Hub -> Remote: icons and icon-only/confirm flags for up to 7 consecutive device-page entries
 * (ACK'd, not a config chunk). Sent after the 0x12 chunks of the entries it covers, only for entries
 * with an icon or flag, and only to remotes that report RF_CAP9_DEVICE_ICONS in VERSION_REPORT payload[9].
 * payload[0] = device index (same as 0x12), payload[1] = first command index, payload[2] = n (1..7),
 * payload[3+3k..5+3k] = icon_id LE (stock id, or custom id with 0x8000 as in 0x32), flags. */
#define RF_MSG_DEVICE_CMD_ICONS    0x46
#define RF_DEVICE_CMD_ICONS_MAX    7

/* Now Playing and Media Controls (docs/NOW_PLAYING_DESIGN.md section 7), only with RF_CAP_NOW_PLAYING.
 * RF_MSG_NOW_PLAYING (0x3F), Hub -> Remote (ACK'd): 25-byte payload, payload[0] = part:
 *   0x00..0x04 text parts: [1] gen, [2] len, [3..24] UTF-8 text (22 B; title 0+1, artist 2+3, app 4)
 *   0x05 META: [1] gen, [2] state|(repeat<<4), [3..6] device id (4 B NUL-padded), [7] flags,
 *              [8] volume (0..100), [9..10] controls mask LE, [11..13] elapsed LE,
 *              [14..16] duration LE, [17..24] cover hash (8 B)
 *   0x06 TIME: [1] gen, [2] state|(repeat<<4), [3] flags, [4] volume,
 *              [5..7] elapsed LE, [8..10] duration LE */
#define RF_MSG_NOW_PLAYING         0x3F
#define RF_NP_PART_TITLE           0x00
#define RF_NP_PART_TITLE2          0x01
#define RF_NP_PART_ARTIST          0x02
#define RF_NP_PART_ARTIST2         0x03
#define RF_NP_PART_APP             0x04
#define RF_NP_PART_META            0x05
#define RF_NP_PART_TIME            0x06
#define RF_NP_STOPPED              0x00
#define RF_NP_PLAYING              0x01
#define RF_NP_PAUSED               0x02
#define RF_NP_REPEAT_UNKNOWN       0x00
#define RF_NP_REPEAT_OFF           0x01
#define RF_NP_REPEAT_ONE           0x02
#define RF_NP_REPEAT_ALL           0x03
#define RF_NP_F_ELAPSED            0x01
#define RF_NP_F_DURATION           0x02
#define RF_NP_F_VOLUME             0x04
#define RF_NP_F_MUTED              0x08
#define RF_NP_F_SHUFFLE_KNOWN      0x10
#define RF_NP_F_SHUFFLE_ON         0x20
#define RF_NP_F_COVER              0x40
#define RF_NP_NO_TIME              0xFFFFFFu
#define RF_NP_ID_LEN               4
#define RF_NP_TEXT_PART            22
#define RF_NP_TEXT_MAX             44
#define RF_NP_APP_MAX              22

/* RF_MSG_MEDIA_CONTROL (0x48), Remote -> Hub (ACK'd):
 *   [0..3] device id (4 B NUL-padded, matching META), [4] control (0..12, media_control.h),
 *   [5] action flags (0 tap, RF_CMD_FLAG_PRESS/HOLD/RELEASE), [6..9] value i32 LE (-1 toggle),
 *   [10] event counter (1..255 wrapping, never 0). */
#define RF_MSG_MEDIA_CONTROL       0x48
#define RF_MC_ACK_OK               0x00
#define RF_MC_ACK_NO_DEVICE        0x01
#define RF_MC_ACK_UNSUPPORTED      0x02
#define RF_MC_ACK_UNAVAILABLE      0x03

/* Hub -> Remote: what the device on the remote's volume keys reports, or a device linked to it
 * (ACK'd; rf_receiver.c picks it); only to remotes that report RF_CAP9_RECEIVER in VERSION_REPORT
 * payload[9].
 *   payload[0] = part (RF_RCV_PART_*), payload[1] = seq (groups the parts of one update)
 *   LEVEL:  payload[2] = flags (RF_RCV_*), payload[3] = volume 0..100 or RF_RCV_NO_VOLUME,
 *           payload[4..7] = device id as in RF_MSG_DEVICE_LIST_CHUNK (first 4 bytes, NUL-padded),
 *           payload[8..18] = the volume on the device's own scale ("45.5", "-34 dB"; empty: none)
 *   MODE:   payload[2..24] = sound mode ("A.F.D. Multi", "Stereo")
 *   SIGNAL: payload[2..24] = incoming signal ("Dolby D+ 5.1")
 *   INPUT:  payload[2..24] = the selected input, by its name on the Hub ("TV")
 * The remote shows an update once every part its flags announce is there. Without RF_RCV_SHOWN it
 * shows nothing; with RF_RCV_SAME_TEXTS it keeps the other texts it has. Texts are UTF-8. */
#define RF_MSG_RECEIVER_INFO       0x49
#define RF_RCV_PART_LEVEL          0
#define RF_RCV_PART_MODE           1
#define RF_RCV_PART_SIGNAL         2
#define RF_RCV_PART_INPUT          3
#define RF_RCV_SHOWN               0x01
#define RF_RCV_MUTED               0x02
#define RF_RCV_HAS_MODE            0x04
#define RF_RCV_HAS_SIGNAL          0x08
#define RF_RCV_SAME_TEXTS          0x10
#define RF_RCV_HAS_INPUT           0x20
#define RF_RCV_NO_VOLUME           0xFF
#define RF_RCV_ID_LEN              4
#define RF_RCV_LEVEL_LEN           11
#define RF_RCV_TEXT_LEN            23

/* Home Assistant devices (docs/HARMONY_RF_PROTOCOL.md 5.3), only with RF_CAP_HA_DEVICES */
#define RF_MSG_HA_DEVICE           0x3A  /* Hub -> Remote: a HomeAssistant device's command kinds (push, ACK'd) */
#define RF_MSG_HA_TEXT             0x3B  /* Hub -> Remote: its group, area, a long label or a select option (push, ACK'd) */
#define RF_MSG_HA_BRIDGE           0x3C  /* Hub -> Remote: payload[0] 1 the bridge is connected, 0 not (ACK'd) */
#define RF_MSG_HA_VALUE            0x3D  /* Remote -> Hub: a slider or select value from a device page (ACK'd) */
#define RF_MSG_HA_STATE            0x3E  /* Hub -> Remote: a HomeAssistant or plugin device's state (ACK'd) */
#define RF_HA_LEVEL_NONE           0xFFFF /* RF_MSG_HA_STATE payload[6..7] level, [8..9] volume, [12..13] white, [14..15] hue: none known */
#define RF_HA_STATE_UNKNOWN        2      /* RF_MSG_HA_STATE payload[5] power, [10] muted: not known (0 no, 1 yes) */
#define RF_HA_INPUT_NONE           0xFF   /* RF_MSG_HA_STATE payload[11] input, [20] mode, [21] fan mode: no option of its select */
#define RF_HA_TEMP_NONE            0x7FFF /* RF_MSG_HA_STATE payload[22..23], the room in tenths of a degree, signed: none known */
#define RF_HA_STATE_ASSUMED        0x01   /* RF_MSG_HA_STATE payload[24]: a plugin's values its device never confirmed */

/* The icons the user chose on the Hub for the Home Assistant levels (docs/API.md 12.6,
 * `/api/ha-bridge/icons`), one RF_MSG_HA_BRIDGE icon id each, in this order: the "Home Assistant"
 * row ("homeassistant"), then each kind ("ha_<group>"). */
#define RF_HA_ICON_COUNT 9
static inline const char *rf_ha_icon_id(int idx) {
    static const char *const ids[RF_HA_ICON_COUNT] = {
        "homeassistant", "ha_light", "ha_switch", "ha_input_boolean", "ha_cover", "ha_fan",
        "ha_media_player", "ha_scene", "ha_climate"
    };
    return idx >= 0 && idx < RF_HA_ICON_COUNT ? ids[idx] : NULL;
}
/* The group's place in that order, -1 for a group with none */
static inline int rf_ha_icon_index(const char *group) {
    if (!group || !group[0]) return -1;
    for (int i = 1; i < RF_HA_ICON_COUNT; i++)
        if (strcmp(rf_ha_icon_id(i) + 3, group) == 0) return i;
    return -1;
}
/* RF_MSG_HA_DEVICE payload[1] */
#define RF_HA_DEV_OWN_ORDER        0x01  /* the page has screen_buttons: drawn in that order */
#define RF_HA_DEV_PLUGIN           0x02  /* a plugin device: listed among the other devices, no bridge */
#define RF_HA_KIND_BUTTON          0
#define RF_HA_KIND_SWITCH          1
#define RF_HA_KIND_SLIDER          2
#define RF_HA_KIND_SELECT          3
#define RF_HA_KIND_NOT_SENDABLE    0xF   /* shown greyed, sends nothing; so is any other value */
/* The field of RF_MSG_HA_STATE a command shows, 3 bits each in RF_MSG_HA_DEVICE payload[16..24].
 * 6 and 7 say something else for a slider than for a select. */
#define RF_HA_FIELD_NONE           0
#define RF_HA_FIELD_POWER          1
#define RF_HA_FIELD_MUTED          2
#define RF_HA_FIELD_LEVEL          3
#define RF_HA_FIELD_VOLUME         4
#define RF_HA_FIELD_INPUT          5
#define RF_HA_FIELD_COLOR_TEMP     6     /* a light's white, warmest to coldest */
#define RF_HA_FIELD_HUE            7     /* a light's colour, 0 to 360 degrees */
#define RF_HA_FIELD_MODE           6     /* of a select: a thermostat's mode */
#define RF_HA_FIELD_FAN_MODE       7     /* of a select: its fan speed */
#define RF_HA_TEXT_GROUP           0
#define RF_HA_TEXT_AREA            1
#define RF_HA_TEXT_LABEL           2
#define RF_HA_TEXT_OPTION          3
#define RF_HA_TEXT_RANGE           4     /* a slider's lowest and highest value, step and unit: "60 90 0.5 F" */
#define RF_HA_TEXT_PART            20    /* text bytes per RF_MSG_HA_TEXT, payload[5..24] */
#define RF_HA_TEXT_FRAMES_MAX      255   /* RF_MSG_HA_TEXT frames in one push */
#define RF_HA_FRAME_CMDS           24    /* commands in one RF_MSG_HA_DEVICE; the next frame goes on from there */
#define RF_HA_SLIDER_SCALE         1000  /* RF_MSG_HA_VALUE slider value: thousandths */
/* ACK status (payload[1]) of RF_MSG_HA_VALUE */
#define RF_HA_VALUE_SENT           0x00
#define RF_HA_VALUE_NO_COMMAND     0x01
#define RF_HA_VALUE_OUT_OF_RANGE   0x02
#define RF_HA_VALUE_NO_BRIDGE      0x03

/* The step a running switch is at, Hub -> Remote, not ACK'd: only to remotes that report
 * RF_CAP9_STEP_STATE. It never opens, holds or closes the switch screen: RF_MSG_ACTIVITY_SYNC does.
 * payload[0] = RF_STEP_*, [1] = the target activity (rf_step_tag()), [2] = the step's number,
 * [3] = the number of steps, [4] = RF_STEP_WHY_*, [5..12] = device id, [13..24] = command name
 * (cut on a character; NUL-padded). The step by name, not by its number in the step list of
 * RF_MSG_STEP_LIST_CHUNK: that list has the start steps alone, the switch also stops devices,
 * powers them and waits for them. */
#define RF_MSG_STEP_STATE          0x4A
#define RF_STEP_PAUSE              0x00  /* a wait between commands, or no step yet */
#define RF_STEP_WAITING            0x01  /* sent, its result is waited for; or it is sent again */
#define RF_STEP_SENT               0x02  /* sent; also what a remote shows for a value it does not know */
#define RF_STEP_ACKED              0x03
#define RF_STEP_VERIFIED           0x04
#define RF_STEP_SKIPPED            0x05
#define RF_STEP_FAILED             0x06
#define RF_STEP_ASK                0x07  /* failed, and the Hub waits for the user's answer in an app */
#define RF_STEP_WHY_NONE           0x00
#define RF_STEP_WHY_ALREADY_ON     0x01
#define RF_STEP_WHY_ALREADY_OFF    0x02
#define RF_STEP_WHY_ALREADY_SET    0x03
#define RF_STEP_WHY_NO_ANSWER      0x04
#define RF_STEP_WHY_NOT_CONNECTED  0x05
#define RF_STEP_WHY_REFUSED        0x06
#define RF_STEP_WHY_NOT_CONFIRMED  0x07  /* the device's state says otherwise */
#define RF_STEP_DEV_LEN            8
#define RF_STEP_CMD_LEN            12

/* The single fixes of Help (GET /api/activity/help, POST /api/activity/help/fix).
 * RF_MSG_FIX_REQUEST, Remote -> Hub: payload[0] = RF_FIX_*, [1..12] = the running activity's id,
 * [13..20] = device id (0 for a list), [21] = the request's number. A request sent again (no answer
 * came) keeps its number: the Hub runs it once, so a power toggle is never sent twice.
 * RF_MSG_FIX_STATUS, Hub -> Remote: payload[0] = RF_FIXST_*, [1] = the number of the request it
 * answers. Every request gets RF_FIXST_HEARD at once (not ACK'd), then its result, each frame ACK'd.
 * A Hub without the fixes drops the request like any unknown type: the remote asks again, then
 * starts the Help it knows (RF_MSG_HELP_REQUEST). */
#define RF_MSG_FIX_REQUEST         0x4B
#define RF_FIX_LIST                0x00
#define RF_FIX_POWER               0x01
#define RF_FIX_INPUT               0x02
#define RF_MSG_FIX_STATUS          0x4C
#define RF_FIXST_HEARD             0x01
#define RF_FIXST_BUSY              0x02  /* the Hub is sending something else */
#define RF_FIXST_FAILED            0x03  /* not sent, or no list */
#define RF_FIXST_SENT              0x04  /* the fix's commands have gone out */
#define RF_FIXST_NO_ANSWER         0x05  /* the Hub's daemon did not answer: the fix may have gone out */
#define RF_FIXST_ENTRY             0x10  /* [2] index, [3] count (0: no fixes), [4] RF_FIXF_*, [5..12] device id,
                                            [13..24] device name (power) or the input wanted (input) */
#define RF_FIXST_INPUT             0x11  /* [2] index, [3..24] the input that entry's device is on:
                                            before the entry, and only when it is known and not the one wanted */
#define RF_FIXF_INPUT              0x01  /* an input fix, else a power fix */
#define RF_FIXF_NEEDED             0x02  /* the device's state says it is needed */
#define RF_FIXF_NOT_NEEDED         0x04  /* the device's state says it is not; neither bit: not known */

/* Hub -> Remote, ACK'd: payload[0] = activity index, payload[1] = swipe order.
 * The three page IDs occupy bits 0..1, 2..3 and 4..5, first page in the low bits.
 * No message (or an invalid order) leaves the stock order. */
#define RF_MSG_ACT_SWIPE_ORDER     0x53
#define RF_ACT_PAGE_COUNT          3
#define RF_ACT_PAGE_COMMANDS       0
#define RF_ACT_PAGE_NUMPAD         1
#define RF_ACT_PAGE_FAVORITES      2
#define RF_ACT_SWIPE_ORDER_DEFAULT 0x24 /* commands, number pad, favourites */

/* The home grid's tile adjustments (g_tile_style, "tileStyle"), 31 bits, little-endian in payload[0..3].
 * Hub -> Remote, ACK'd, before a SETTINGS_PUSH, which saves it; only to a remote that reports
 * RF_CAP13_HOME_TILES. Remote -> Hub after each REMOTE_CONFIG_BACKUP, no ACK. */
#define RF_MSG_TILE_STYLE          0x55
#define RF_TILE_STYLE_LEN          4
static inline void rf_tile_style_put(uint8_t *p, int style) {
    for (int i = 0; i < RF_TILE_STYLE_LEN; i++) p[i] = (uint8_t)((unsigned)style >> (8 * i));
}
static inline int rf_tile_style_get(const uint8_t *p) {
    return (int)((p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24) & 0x7fffffffu);
}

static inline unsigned rf_act_swipe_page(unsigned order, unsigned position) {
    return (order >> (2 * position)) & 3;
}

static inline int rf_act_swipe_order_valid(unsigned order) {
    unsigned seen = 0;
    for (unsigned i = 0; i < RF_ACT_PAGE_COUNT; i++) seen |= 1u << rf_act_swipe_page(order, i);
    return order < 64 && seen == 0x07;
}

/* Remote plugins and themes (docs/REMOTE_PLUGINS.md, docs/HARMONY_RF_PROTOCOL.md 5.1). Types
 * 0x37-0x3F are taken or reserved by others (the table in HARMONY_RF_PROTOCOL.md 5.1); 0x43 is
 * RF_MSG_IR_PLAY. The blob frames (RF_MSG_BLOB_*, RF_BLOB_KIND_PLUGIN among the kinds) are
 * defined below with the IR kinds. */

/* RF_MSG_PLUGIN_CTRL (ACK'd, both ways). Hub -> Remote: payload[0] = RF_PLUGIN_OP_*, [1] = the
 * operation's argument, [2..2+RF_PLUGIN_ID_MAX] = a plugin id, NUL padded. The ACK's payload[1] is
 * 0 or an RF_PLUGIN_ERR_*. Remote -> Hub: RF_PLUGIN_OP_ENTRY answers RF_PLUGIN_OP_LIST, one frame
 * per installed plugin: [1] = index, [2] = count, [3] = RF_PLUGIN_TYPE_* | RF_PLUGIN_FLAG_*,
 * [4..6] = version (major, minor, patch), [7..7+RF_PLUGIN_ID_MAX] = id; RF_PLUGIN_OP_LIST_END
 * follows with [2] = the count (also when there is none), and from the remote's room for plugins
 * (little endian, KB, 0 = not reported): [3..6] free on /data, [7..10] what an install keeps free
 * there, [11..14] free in /tmp (where a package is received and unpacked), [15..18] what a
 * package needs in /tmp besides its own size. RF_PLUGIN_OP_CHANGED: the remote's list
 * changed by itself (removed on the remote): the Hub may ask again. */
#define RF_MSG_PLUGIN_CTRL         0x44
/* RF_MSG_PLUGIN_DATA (both ways): fragments of one gateway message (docs/REMOTE_PLUGINS.md).
 * payload[0] = message id, [1] = fragment index, [2] = fragment count, [3] = length (1..21),
 * [4..24] = data. A message is at most RF_PLUGIN_MSG_MAX bytes. */
#define RF_MSG_PLUGIN_DATA         0x45
#define RF_PLUGIN_DATA_BYTES       21
#define RF_PLUGIN_MSG_MAX          4096
#define RF_PLUGIN_ID_MAX           16    /* characters of a plugin id: [a-z0-9-], see rf_plugin_id_valid() */
#define RF_PLUGIN_OP_LIST          0x01
#define RF_PLUGIN_OP_REMOVE        0x02
#define RF_PLUGIN_OP_SET_THEME     0x03  /* [1] = RF_THEME_SLOT_* */
#define RF_PLUGIN_OP_LAUNCH        0x04  /* an app (RF_REMOTE_PLUGIN_API 1); [1] = RF_PLUGIN_ENTRY_* */
#define RF_PLUGIN_OP_STOP          0x05  /* the running app */
#define RF_PLUGIN_OP_PROMPT        0x06  /* ask the user to open an app: [1] = a reason code the app knows */
#define RF_PLUGIN_OP_ENTRY         0x81
#define RF_PLUGIN_OP_LIST_END      0x82
#define RF_PLUGIN_OP_CHANGED       0x83
#define RF_PLUGIN_OP_APP_STATE     0x84  /* Remote -> Hub: [1] = RF_APP_STATE_*, [2..] = the app's id */
#define RF_THEME_SLOT_NOW          0x00  /* the theme in use (the manual choice) */
#define RF_THEME_SLOT_DAY          0x01
#define RF_THEME_SLOT_NIGHT        0x02
#define RF_PLUGIN_TYPE_THEME       0x01
#define RF_PLUGIN_TYPE_APP         0x02
#define RF_PLUGIN_TYPE_MASK        0x0F
#define RF_PLUGIN_FLAG_ACTIVE      0x10  /* the theme in use, or the running app */
#define RF_PLUGIN_FLAG_DAY         0x20  /* the day theme */
#define RF_PLUGIN_FLAG_NIGHT       0x40  /* the night theme */
#define RF_PLUGIN_ENTRY_APPS       0x00
#define RF_PLUGIN_ENTRY_SETTINGS   0x01
#define RF_PLUGIN_ENTRY_DEVICE     0x02
#define RF_PLUGIN_ENTRY_ACTIVITY   0x03
#define RF_PLUGIN_ENTRY_PAGE       0x04  /* on the remote only: opened as one of its main pages */
#define RF_APP_STATE_STOPPED       0x00
#define RF_APP_STATE_RUNNING       0x01
#define RF_APP_STATE_PAUSED        0x02
#define RF_APP_STATE_CRASHED       0x03
/* Why an install, a removal or a selection failed (BLOB_END ACK payload[2], PLUGIN_CTRL ACK payload[1]) */
#define RF_PLUGIN_ERR_ARCHIVE      0x01  /* not a tar.gz, or an entry outside the package (a link, "../") */
#define RF_PLUGIN_ERR_MANIFEST     0x02  /* manifest.json missing or wrong */
#define RF_PLUGIN_ERR_BAD_ID       0x03
#define RF_PLUGIN_ERR_RESERVED     0x04  /* a built-in theme's name */
#define RF_PLUGIN_ERR_NEEDS        0x05  /* the theme needs a feature this remote lacks */
#define RF_PLUGIN_ERR_FILES        0x06  /* a file failed its check (image size, font, count, size) */
#define RF_PLUGIN_ERR_SPACE        0x07  /* /data would be too full */
#define RF_PLUGIN_ERR_TYPE         0x08  /* a type this remote does not install */
#define RF_PLUGIN_ERR_API          0x09  /* written for a newer plugin or theme API */
#define RF_PLUGIN_ERR_NOT_FOUND    0x0A
#define RF_PLUGIN_ERR_BUSY         0x0B  /* an app runs, or another operation */
#define RF_PLUGIN_ERR_CHECK        0x0C  /* the app's binary did not start (--check) */
#define RF_PLUGIN_ERR_IO           0x0D  /* a write failed */
#define RF_PLUGIN_ERR_PLATFORM     0x0E  /* built for another platform or C library */

/* VERSION_REPORT payload[10]: the remote plugin (app) API this remote runs, 0 = none. payload[11]: the theme package API, 0 = none. Both are 0 on the
 * stock kernel (checked from the running kernel, like RF_CAP_TIME64_KERNEL). */
#define RF_REMOTE_PLUGIN_API       1
#define RF_REMOTE_THEME_API        1

/* A plugin id: 1..RF_PLUGIN_ID_MAX of a-z 0-9 and '-', starting with a letter or digit and not
 * ending with '-'. It becomes a directory name on the remote (/data/themes/<id>,
 * /data/plugins/<id>). */
static inline int rf_plugin_id_valid(const char *id) {
    if (!id || !id[0] || id[0] == '-') return 0;
    size_t n = 0;
    for (; id[n]; n++) {
        char c = id[n];
        if (n >= RF_PLUGIN_ID_MAX) return 0;
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return 0;
    }
    return id[n - 1] != '-';
}

/* Hub -> Remote: the reported state of the commands on the remote's screen (ACK'd), only to
 * remotes that report RF_CAP_UI_STATE (rf_cmdstate.h). payload[0]: the config version the
 * indexes belong to (the remote drops a frame of another version), [1]: item count (1..4), then
 * RF_UI_STATE_ITEM_LEN bytes per item: kind, a, b, state, level. */
#define RF_MSG_UI_STATE            0x37
#define RF_UI_STATE_ITEMS_MAX      4
#define RF_UI_STATE_ITEM_LEN       5
#define RF_UI_KIND_BUTTON          0x01  /* a: the entry index of an on-screen or favourite button
                                            (payload[0] of its RF_MSG_BUTTON_LIST_CHUNK), b: 0 */
#define RF_UI_KIND_DEV_CMD         0x02  /* a: the device index, b: the command index
                                            (RF_MSG_DEVICE_CMD_CHUNK payload[0], payload[1]) */
#define RF_UI_STATE_UNKNOWN        0x00  /* nothing drawn */
#define RF_UI_STATE_OFF            0x01
#define RF_UI_STATE_ON             0x02
#define RF_UI_LEVEL_NONE           0xFF  /* level: 0..100 percent, or none */
/* Blob transfer, for large data (remote plugin packages, plan-remote-plugins.md; the IR protocol
 * table and IR config). Hub -> Remote: RF_MSG_BLOB_START (ACK'd): payload[0] =
 * RF_BLOB_KIND_*, [1] = RF_BLOB_FMT_*, [2..5] = size, [6..9] = CRC32 of the whole blob (both
 * little endian; with the size it names the transfer for a resume). Its ACK: payload[1] =
 * RF_BLOB_* status; a remote that takes the windowed data frames (RF_OTA_HDR_DATA, 26 bytes each,
 * the OTA's) puts RF_OTA_WINDOWED in payload[4] and the chunk to resume from in payload[6..7] and,
 * its bits 16-23, in [8]; its data ACKs have the bits 16-23 of the contiguous count in payload[5]
 * (both 0 from a remote that takes at most 1 MB: it refuses more with RF_BLOB_TOO_LARGE). The
 * data then comes as RF_OTA_HDR_DATA frames exactly as in an OTA (the remote takes them while a
 * blob is open), or as RF_MSG_BLOB_CHUNK frames (stop-and-wait, payload[0..1] = chunk index, [2] =
 * length, [3..24] = up to 22 bytes). RF_MSG_BLOB_END (ACK'd): payload[0] = 1 (SHA-256), [1..20] =
 * the first 20 bytes of the blob's SHA-256. The remote checks and installs it before it ACKs:
 * payload[1] = RF_BLOB_* status, payload[2] = RF_PLUGIN_ERR_* when a plugin install failed.
 * Remote -> Hub (learned IR or diagnostics): the same frames, stop-and-wait chunks only. */
#define RF_MSG_BLOB_START          0x40
#define RF_MSG_BLOB_CHUNK          0x41
#define RF_MSG_BLOB_END            0x42
#define RF_BLOB_KIND_PLUGIN        0x01  /* a remote plugin package (an app or a theme) */
#define RF_BLOB_KIND_IR_PROTOCOLS  0x02  /* Hub -> Remote: the IR protocol table (ir_tables.h, "HIRT" 1) */
#define RF_BLOB_KIND_IR_CONFIG     0x03  /* Hub -> Remote: the codes and bindings the remote sends (ir_remote_config.h) */
#define RF_BLOB_KIND_IR_LEARNED    0x04  /* Remote -> Hub: a code learned on the remote (raw timings, text) */
#define RF_BLOB_KIND_SYSTEM        0x05  /* Hub -> Remote: kernel, root file system and their installer (remote_system.h) */
#define RF_BLOB_KIND_PICTURE       0x06  /* one or more whole pictures, MPEG-1 video or one JPEG: shown full screen (remote_picture.c) */
#define RF_BLOB_KIND_DIAG_LOG      0x09  /* Remote -> Hub, START[10..13] echoes the request ID */
#define RF_BLOB_KIND_ICON          0x07  /* Hub -> Remote: the PNG of the RF_MSG_ICON_START before it (RF_ICON_BY_BLOB) */
#define RF_BLOB_KIND_CONFIG        0x08  /* Hub -> Remote: the frames of a config push, after its CONFIG_END clear, as records:
                                            type, payload length n (its zeros at the end left out), n payload bytes */
#define RF_BLOB_FMT_TGZ            0x01  /* tar.gz */
#define RF_BLOB_FMT_RAW            0x02  /* as it is (the IR kinds: the blob names its own format) */
#define RF_BLOB_FMT_TAR            0x03  /* tar, not compressed (what is in it is) */
#define RF_BLOB_MAX_BYTES          (16u * 1024u * 1024u) /* the largest blob either side takes */
#define RF_PICTURE_MAX_BYTES       (64u * 1024u)
#define RF_PLUGIN_MAX_BYTES        (4u * 1024u * 1024u)  /* the largest plugin package (received in RAM) */
#define RF_BLOB_STOP_WAIT_MAX_BYTES (65535u * RF_BLOB_CHUNK_BYTES) /* RF_MSG_BLOB_CHUNK has a 16-bit index */
#define RF_BLOB_CHUNK_BYTES        22    /* data bytes of one RF_MSG_BLOB_CHUNK */
#define RF_BLOB_OK                 0x00
#define RF_BLOB_BUSY               0x01  /* an update or another blob runs */
#define RF_BLOB_NO_SPACE           0x03  /* not enough room in /tmp or on /data */
#define RF_BLOB_TOO_LARGE          0x04
#define RF_BLOB_BAD_KIND           0x05  /* kind or format not known, or not on this kernel */
#define RF_BLOB_BAD_DIGEST         0x06  /* the same value as the OTA's SHA-256 failure */
#define RF_BLOB_INSTALL_FAILED     0x07  /* payload[2] says why (RF_PLUGIN_ERR_*) */
#define RF_BLOB_HAVE               0x08  /* START: the receiver holds this blob (size and CRC32) already: nothing follows */
#define RF_BLOB_NO_POWER           0x09  /* RF_BLOB_KIND_SYSTEM: only on the cradle or a charger */
#define RF_BLOB_CLOSED             0x0A  /* RF_BLOB_KIND_PICTURE: the user closed the picture, send no more of them */
#define RF_BLOB_NO_UBOOTNG         0x0B  /* RF_BLOB_KIND_SYSTEM: only on a remote with U-Boot-NG (USB recovery) */
/* RF_BLOB_KIND_SYSTEM, payload[2] of RF_BLOB_INSTALL_FAILED: the exit status of the bundle's
 * install.sh (build/kernel6_remote/system_install.sh) */
#define RF_SYS_ERR_BUNDLE          0x01  /* a file is missing or damaged */
#define RF_SYS_ERR_SYSTEM          0x02  /* no Linux 6.18 system to update */
#define RF_SYS_ERR_UBOOTNG         0x03  /* the remote has U-Boot-NG, the bundle does not support it */
#define RF_SYS_ERR_UNCONFIRMED     0x04  /* the last update is not confirmed yet */
#define RF_SYS_ERR_VOLUME          0x05  /* the kernel does not fit its volume */
#define RF_SYS_ERR_SPACE           0x06
#define RF_SYS_ERR_NO_UBOOTNG      0x07  /* the remote has no U-Boot-NG: a system update over RF needs it */
/* Hub -> Remote: send a code of the IR config from the remote's own emitter (ACK'd).
 *   [0] the IR config's version, [1..2] the code's index (little endian), [3] RF_IR_ACT_*,
 *   [4] the toggle bit to send (0/1, 0xFF: the remote's own)
 * ACK status RF_IR_ST_*. */
#define RF_MSG_IR_PLAY             0x43
/* RF_MSG_IR_PLAY actions */
#define RF_IR_ACT_TAP              0x00  /* one press: start, the press's repeat parts, finish */
#define RF_IR_ACT_PRESS            0x01  /* a held press: repeats until RF_IR_ACT_RELEASE (60 s at most) */
#define RF_IR_ACT_RELEASE          0x02  /* end of the held press */
/* RF_MSG_IR_PLAY ACK status */
#define RF_IR_ST_PLAYING           0x00
#define RF_IR_ST_UNKNOWN           0x01  /* another config version, or no code at that index */
#define RF_IR_ST_FAILED            0x02  /* the emitter failed, or the code does not encode */
#define RF_IR_ST_BUSY              0x03  /* an OTA or a learn is on */
/* Key frames (RF_MSG_BUTTON_PRESS, RF_MSG_DEVICE_CMD_REQUEST, RF_MSG_DEVICE_CMD_INDEX), flags
 * byte: the remote sent the command's IR code itself (it is bound to "RF remote", plan-remote-
 * ir.md), so the Hub sends it on its own ports only; with RF_FLAG_IR_TOGGLE the toggle bit it
 * sent was 1, so the Hub sends the same one */
#define RF_FLAG_IR_SENT            0x40  /* 0x08..0x20 are RF_DEV_CMD_FLAG_* on DEVICE_CMD_INDEX */
#define RF_FLAG_IR_TOGGLE          0x80

/* Hub -> Remote: a key did something the remote cannot know by itself (issue #748), so it can give a
 * pulse of its vibration motor. Long presses are recognised on the Hub (key_disambig.h): the remote
 * only sends press, hold and release. payload[0] = RF_KEY_FEEDBACK_*, payload[1..2] = the key's code
 * (RF_MSG_BUTTON_PRESS), little endian, 0 for an on-screen button. Sent once and never acknowledged
 * (a late pulse is worse than none), only to remotes that report RF_CAP_KEY_FEEDBACK. */
#define RF_MSG_KEY_FEEDBACK        0x47
#define RF_KEY_FEEDBACK_LONG       0x01  /* the key's long press fired */

/* On-screen / button entry context types and layout/behavior flags */
#define RF_CTYPE_HARD_KEY          0x00
#define RF_CTYPE_SCREEN_BTN        0x01
#define RF_CTYPE_FAVORITE          0x02

/* RF_MSG_BUTTON_ICON payload[3]: packed button display/confirm flags */
#define RF_BTN_WIDTH_MASK          0x03
#define RF_BTN_WIDTH_FULL          0x00  /* 100% width */
#define RF_BTN_WIDTH_HALF          0x01  /* 50% width */
#define RF_BTN_WIDTH_THIRD         0x02  /* 33% width */
#define RF_BTN_FLAG_ICON_ONLY      0x04  /* hide text label when icon is present */
#define RF_BTN_FLAG_CONFIRM        0x08  /* require second tap/press within 4s to execute */
#define RF_BTN_FLAG_HAS_LONG       0x10  /* button has a longPress binding */
#define RF_BTN_FLAG_HAS_DOUBLE     0x20  /* button has a doublePress binding */

/* RF_MSG_ACT_FLAGS payload[0..11=ctx], payload[12]=flags */
#define RF_ACT_FLAG_NUMPAD_DISABLED    0x01
#define RF_ACT_FLAG_FAVORITES_ENABLED  0x02
#define RF_ACT_FLAG_FAVORITES_ICON_ONLY 0x04
/* Bits 3..4: the page the activity opens on (startPage of the activity in the remote map). A remote
 * that predates them ignores them and opens the commands; one that has them opens the commands
 * when the page asked for is off (the pad turned off, no favourites) or unknown (0x18). */
#define RF_ACT_START_PAGE_MASK         0x18
#define RF_ACT_START_COMMANDS          0x00
#define RF_ACT_START_NUMPAD            0x08
#define RF_ACT_START_FAVORITES         0x10
#define RF_ACT_START_ACTIVITIES        0x18
/* Bit 5: payload[13..24] are the context's physical navigation keys: RF_NAV_ROLE_COUNT key codes,
 * big-endian, in RF_NAV_ROLE_* order, 0 for a role no key does (navKeys of the context in the remote
 * map). Context "-1" is the one used with no activity running. A remote that predates the bit
 * ignores it and the bytes. */
#define RF_ACT_FLAG_NAV_KEYS           0x20
/* Bit 6: a music activity (rf_activity_is_music()), for the Watch and Music pages of the activity
 * list. A remote that predates it ignores it and keeps one list. */
#define RF_ACT_FLAG_MUSIC              0x40
/* Bit 7: this remote's activity list leaves the activity out ("hiddenActivities" of the remote map): it is
 * shown only while it runs. Only remotes that report RF_CAP13_DEV_GROUPS get such an activity. */
#define RF_ACT_FLAG_HIDDEN             0x80

/* Hub -> Remote: a page of the activity list with a name of the user's ("page" of the activities), sent
 * after the activities to a remote that reports RF_CAP9_ACT_PAGES, none when no activity has a page
 * (ACK'd, counted as a config chunk). payload[0] = page, payload[1] = pages, payload[2..5] = its
 * activities, LE, bit n for activity n of RF_MSG_ACTIVITY_LIST_CHUNK, payload[6..24] = its name in UTF-8. */
#define RF_MSG_ACT_PAGE                0x4D
/* RF_ACT_PAGES_MAX and RF_ACT_PAGE_NAME_SIZE live in harmony_limits.h. */

/* Hub -> Remote: the app that opens when the remote started an activity ("startApp" of the activity in
 * the remote map), one frame per activity that names one, only to a remote that reports RF_CAP9_ACT_APPS
 * (ACK'd, counted as a config chunk). payload[0] = the activity, n of RF_MSG_ACTIVITY_LIST_CHUNK,
 * payload[1..16] = the app's id, NUL-padded. */
#define RF_MSG_ACT_APP                 0x4E

/* Hub -> Remote: open a page of the remote's own UI for a key bound to {"action": "open_page", "page": name}.
 * Sent only to a remote that reports RF_CAP13_OPEN_PAGE in VERSION_REPORT payload[13]; no ACK.
 * payload[0] = RF_PAGE_* (an unknown page falls back to Activities, or Devices without activities). */
#define RF_MSG_OPEN_PAGE               0x4F

/* Hub -> Remote: push Star (364) and Home (102) touch-key bindings (ACK'd, counted as a config chunk).
 * Sent only to a remote that reports RF_CAP13_TOUCH_KEYS in VERSION_REPORT payload[13].
 * Control frames: payload[0] = RF_TOUCH_CTX_CTRL (0xFF), payload[2] = 0 begin staging / 1 commit.
 * Entry frames: payload[0] = activity index (0..MAX_RF_ACTIVITIES-1) or RF_TOUCH_CTX_OFF (0xFE);
 * payload[1] = (key & 1) | ((stage & 3) << 1) | (hub_handled ? RF_TOUCH_FLAG_HUB : 0);
 * payload[2] = RF_TK_*; payload[3] = RF_PAGE_*; payload[4..5] = double_ms LE; payload[6..21] = app id. */
#define RF_MSG_TOUCH_KEY_BIND          0x50

#define RF_TOUCH_KEY_STAR              0  /* 364 / RF_KEY_STAR (0x0FFB) */
#define RF_TOUCH_KEY_HOME              1  /* 102 / RF_KEY_HOME (0x0FFC) */
#define RF_TOUCH_KEY_COUNT             2

#define RF_TOUCH_STAGE_SHORT           0
#define RF_TOUCH_STAGE_LONG            1  /* Home only; Star hold always opens menu (Guard 2) */
#define RF_TOUCH_STAGE_DOUBLE          2
#define RF_TOUCH_STAGE_COUNT           3

#define RF_TK_NONE                     0
#define RF_TK_PAGE                     1
#define RF_TK_APP                      2
#define RF_TK_HUB                      3

#define RF_TOUCH_CTX_OFF               0xFE
#define RF_TOUCH_CTX_CTRL              0xFF
#define RF_TOUCH_FLAG_HUB              0x08

#define RF_PAGE_ACTIVITIES             0
#define RF_PAGE_DEVICES                1
#define RF_PAGE_FAVORITES              2
#define RF_PAGE_NUMPAD                 3
#define RF_PAGE_MENU                   4
#define RF_PAGE_COUNT                  5
/* No page names of a map: the Hub's answer to a touch key that has nothing bound right now (a key
 * bound only in a layer that is off), so the remote does what the key does without a binding */
#define RF_PAGE_STAR_DEFAULT           0x80
#define RF_PAGE_HOME_DEFAULT           0x81

static inline int rf_page_from_name(const char *name) {
    if (!name || !name[0]) return -1;
    if (strcmp(name, "activities") == 0) return RF_PAGE_ACTIVITIES;
    if (strcmp(name, "devices") == 0) return RF_PAGE_DEVICES;
    if (strcmp(name, "favorites") == 0) return RF_PAGE_FAVORITES;
    if (strcmp(name, "numpad") == 0) return RF_PAGE_NUMPAD;
    if (strcmp(name, "menu") == 0) return RF_PAGE_MENU;
    return -1;
}

static inline const char *rf_page_name(uint8_t page) {
    switch (page) {
        case RF_PAGE_ACTIVITIES: return "activities";
        case RF_PAGE_DEVICES:    return "devices";
        case RF_PAGE_FAVORITES:  return "favorites";
        case RF_PAGE_NUMPAD:     return "numpad";
        case RF_PAGE_MENU:       return "menu";
        default:                 return NULL;
    }
}

/* Hub -> Remote: a group of the device list ("deviceGroups" of the remote map), sent after the devices to a remote that
 * reports RF_CAP13_DEV_GROUPS, one frame per group with a device the remote has (ACK'd, counted as a config
 * chunk). payload[0] = group, payload[1..4] = its devices, LE, bit n for device n of
 * RF_MSG_DEVICE_LIST_CHUNK, payload[5..6] = its icon id, LE, as a device's, 0 none, payload[7..24] = its
 * name in UTF-8. RF_DEV_GROUPS_MAX and RF_DEV_GROUP_NAME_SIZE live in harmony_limits.h. */
#define RF_MSG_DEV_GROUP               0x52
#define RF_MSG_DIAG_CONTROL        0x7E  /* KiB (0 cancels), source, uint32 request ID (LE) */

/* The screen actions a physical key can do (navKeys in the remote map, RF_ACT_FLAG_NAV_KEYS) */
#define RF_NAV_ROLE_UP                 0
#define RF_NAV_ROLE_DOWN               1
#define RF_NAV_ROLE_LEFT               2
#define RF_NAV_ROLE_RIGHT              3
#define RF_NAV_ROLE_SELECT             4
#define RF_NAV_ROLE_BACK               5
#define RF_NAV_ROLE_COUNT              6

/* SETTINGS_PUSH payload[23]: how the remote finds its navigation keys. A remote that predates the
 * value 2 reads any value but 0 as the old Physical Button Nav switch (the keys below everywhere). */
#define RF_NAV_KEYS_NONE               0  /* no context has navigation keys */
#define RF_NAV_KEYS_LEGACY             1  /* every context uses the RF_NAV_ROLE keys of rf_nav_legacy_key() */
#define RF_NAV_KEYS_PER_ACTIVITY       2  /* each context's own keys, from RF_MSG_ACT_FLAGS */

/* The JSON names of the roles (navKeys in the remote map) */
static inline const char *rf_nav_role_name(int role) {
    static const char *const names[RF_NAV_ROLE_COUNT] = { "up", "down", "left", "right", "select", "back" };
    return (role >= 0 && role < RF_NAV_ROLE_COUNT) ? names[role] : NULL;
}

/* The keys of the old Physical Button Nav switch: the rocker and the four home control keys under
 * the D-pad. The default with the touch screen off, and what the migration of the switch writes. */
static inline uint16_t rf_nav_legacy_key(int role) {
    static const uint16_t keys[RF_NAV_ROLE_COUNT] = {
        0x0FF0, /* up: RockerUp (Dimmer +) */
        0x0FF1, /* down: RockerDown (Dimmer -) */
        0x0FF3, /* left: Ha2 (Light Off) */
        0x0FF5, /* right: Ha4 (Plug Off) */
        0x0FF2, /* select: Ha1 (Light On) */
        0x0FF4, /* back: Ha3 (Plug On) */
    };
    return (role >= 0 && role < RF_NAV_ROLE_COUNT) ? keys[role] : 0;
}

/* The same keys by the names the remote map gives them (rf_button_name_to_code() reads them back) */
static inline const char *rf_nav_legacy_key_name(int role) {
    static const char *const names[RF_NAV_ROLE_COUNT] = { "RockerUp", "RockerDown", "Ha2", "Ha4", "Ha1", "Ha3" };
    return (role >= 0 && role < RF_NAV_ROLE_COUNT) ? names[role] : NULL;
}

/* Remote global font size (SETTINGS_PUSH payload[24] bits 0..1) and global numpad enable (bit 2 inverted) */
#define RF_FONT_NORMAL             0
#define RF_FONT_LARGE              1
#define RF_FONT_XLARGE             2
#define RF_SET_FONT_MASK           0x03
#define RF_SET_NUMPAD_DISABLED     0x04  /* bit 2: 0 = enabled (default), 1 = disabled */
#define RF_SET_KEY_ACK_ENABLED     0x08  /* bit 3: 1 = remote sets RF_FLAG_ACK_REQ on press/release */
#define RF_SET_KEY_BL_SHIFT        4     /* bits 4..6: key backlight level 1..5 (0 = unspecified/keep) */
#define RF_SET_KEY_BL_MASK         0x70
#define RF_SET_UI_OPTS_VALID       0x80  /* SETTINGS_PUSH payload[24] only: a Hub that knows the byte sets
                                            it; from an older Hub (0) the remote keeps its own values */

/* RF_MSG_DEVICE_CMD_REQUEST payload[23] option flags (0 from older remotes) */
#define RF_CMD_FLAG_REPEAT         0x01
#define RF_CMD_FLAG_FAVORITE       0x02
#define RF_CMD_FLAG_PRESS          0x04
#define RF_CMD_FLAG_HOLD           0x08
#define RF_CMD_FLAG_RELEASE        0x10

/* RF_MSG_DEVICE_CMD_INDEX f->flags action bits (0 = single tap, backward compatible with older
 * remotes/Hubs). Avoids 0x01 (RF_FLAG_ACK_REQ), 0x02 (RF_FLAG_IS_ACK), 0x04 (RF_FLAG_STREAM). */
#define RF_DEV_CMD_FLAG_PRESS      0x08
#define RF_DEV_CMD_FLAG_HOLD       0x10
#define RF_DEV_CMD_FLAG_RELEASE    0x20
#define RF_SLEEP_QUERY             0xFFFF
#define RF_SLEEP_OFF               0x00  /* no timer runs */
#define RF_SLEEP_ON                0x01  /* a timer runs: [1..2] minutes left */
#define RF_SLEEP_NO_ACTIVITY       0x02  /* refused: no activity runs, or it is being stopped */
#define RF_SLEEP_FAILED            0x03  /* the Hub failed */
#define RF_SLEEP_OTHER_ACTIVITY    0x04  /* refused: the Hub left the activity the remote showed */
#define RF_SLEEP_REPLY             0x01  /* payload[3]: the answer to the request in [4..5] */
/* Button list payload[24] (action type) of an entry that opens the remote's Sleep Timer screen:
 * an on-screen button or a hard key bound to {"action": "sleep_timer"} without minutes, sent only
 * to remotes that report RF_CAP_SLEEP_TIMER */
#define RF_ATYPE_SLEEP_MENU        0x05
/* Button list payload[24] (action type) of an entry that opens the remote's Now Playing screen:
 * an on-screen button, favourite or hard key bound to {"action": "now_playing"}, sent only to
 * remotes that report RF_CAP_NOW_PLAYING */
#define RF_ATYPE_NOW_PLAYING       0x06

/* RF_MSG_BUTTON_PRESS payload[RF_KEY_COUNTER_OFF]: the key event counter. The remote numbers
 * every key frame it sends (press, hold, release) 1..255 and then 1 again; 0 = a remote without
 * the counter. Key frames are sent once and never acknowledged, so the Hub counts the gaps to
 * measure how many are lost (rf_state.c rf_key_note_event). The byte lies between the short name
 * (payload[3..18]) and the device context (payload[20..24]); older Hubs do not read it. */
#define RF_KEY_COUNTER_OFF         19

/* RF_MSG_HELP_STATUS payload[0] */
#define RF_HELP_QUESTION           0x00  /* [1] index, [2] count, [3..10] device id, [11..24] name */
#define RF_HELP_STARTED            0x01  /* re-sending the activity's commands */
#define RF_HELP_BUSY               0x02  /* another activity change is running */
#define RF_HELP_FAILED             0x03  /* the activity is not running, or the Hub failed */
#define RF_HELP_NO_QUESTIONS       0x04  /* commands re-sent; no device has only a power toggle */

/* VERSION_REPORT payload[4]: what the remote's software understands (older remotes send 0) */
#define RF_CAP_ACT_DEVICES         0x01  /* RF_MSG_ACT_DEVICES_CHUNK */
#define RF_CAP_LONG_NAMES          0x02  /* RF_MSG_NAME_TAIL_CHUNK */
#define RF_CAP_UNIT_ID             0x04  /* sends RF_MSG_UNIT_ID after every version report */
#define RF_CAP_DEVICE_CMDS         0x08  /* stores and ACKs RF_MSG_DEVICE_CMD_CHUNK (device browsing) */
#define RF_CAP_SWITCH_START        0x10  /* RF_ACT_SYNC_STARTING (older remotes take it for the end) */
#define RF_CAP_HELP_KEY            0x20  /* button list atype 0x04, a hard key mapped to Help */
#define RF_CAP_STREAM_PUSH         0x40  /* takes a streamed config push (RF_FLAG_STREAM) */
#define RF_CAP_BUTTON_ICONS        0x80  /* stores and ACKs RF_MSG_BUTTON_ICON */
/* VERSION_REPORT payload[5]: the second byte of the capabilities (older remotes send 0) */
#define RF_CAP_SLEEP_TIMER         0x0100  /* the Sleep Timer screen: button list atype RF_ATYPE_SLEEP_MENU, RF_MSG_SLEEP_* */
#define RF_CAP_GESTURES            0x0200  /* has the gesture screen: sends the RF_KEY_SWIPE_* / RF_KEY_TAP keys */
#define RF_CAP_BUTTON_LAYOUT       0x0400  /* supports width/icon-only/confirm in BUTTON_ICON + RF_MSG_CONFIRM_KEY */
#define RF_CAP_ACT_UI_OPTS         0x0800  /* supports RF_MSG_ACT_FLAGS + RF_CTYPE_FAVORITE + SETTINGS_PUSH payload[24], 32 devices and the ACT_DEVICES append bit */
#define RF_CAP_TIME64_KERNEL       0x1000  /* the remote's kernel has the 64-bit time system calls (release 5
                                              or newer): it can run a "v4-time64" remote_ui (ota_source.h) */
#define RF_CAP_LONG_PRESS          0x2000  /* remote sends press/hold/release on screen buttons and supports long/double flags */
#define RF_CAP_KEY_ACK             0x4000  /* remote supports RF_FLAG_ACK_REQ + retry on RF_MSG_BUTTON_PRESS */
#define RF_CAP_BUTTON_LABELS       0x8000  /* NAME_TAIL_CHUNK kind 2: complete UTF-8 button label, offsets from zero */
/* VERSION_REPORT payload[7]: bits 16 to 23 of the capabilities (docs/HARMONY_RF_PROTOCOL.md 5.1).
 * 0x08 is reserved for Now Playing (#959). Older remotes send 7
 * bytes: the frame is zero-filled. The IR bits are set at run time: the Linux 6.18 kernel and its
 * device opens. */
#define RF_CAP_IR_TX               0x010000  /* sends IR from its own emitter (/dev/ir): RF_MSG_IR_PLAY, the IR blobs */
#define RF_CAP_UI_STATE            0x020000  /* stores and ACKs RF_MSG_UI_STATE, draws the state on its buttons */
#define RF_CAP_HA_DEVICES          0x040000  /* takes HomeAssistant devices and sends their values (5.3) */
#define RF_CAP_NOW_PLAYING         0x080000  /* Now Playing: 0x3F, 0x48, icon type 3 covers, atype 0x06 */
#define RF_CAP_NAV_KEYS            0x100000  /* per-activity navigation keys: RF_ACT_FLAG_NAV_KEYS and
                                                SETTINGS_PUSH payload[23] = RF_NAV_KEYS_PER_ACTIVITY */
#define RF_CAP_KEY_FEEDBACK        0x200000  /* gives a pulse on RF_MSG_KEY_FEEDBACK */
#define RF_CAP_IR_RX               0x400000  /* learns IR (the ALSA capture): sends RF_BLOB_KIND_IR_LEARNED */
#define RF_CAP_PLUGIN_CONTROLS     0x800000  /* draws the sliders and selects of plugin devices (5.3); reports
                                                RF_CAP_HA_DEVICES and RF_CAP9_HA_CLIMATE too */
/* VERSION_REPORT payload[6]: the shared C library in the remote's root file system (/lib,
 * build/build_rootfs6_remote.sh), as RF_LIBC_ID: uClibc-ng 1.0.N is N (1..254); 0 (RF_LIBC_NONE)
 * when there is none, the kernel is not the Linux 6.18 one, or the library is another one. A Hub
 * sends the shared-library remote image (RF_OTA_SHARED_IMAGE) only to a remote whose byte equals
 * the library that image was built with (HARMONY_REMOTE_LIBC_ID, ota_source.h). A byte, not a
 * capability bit: a bit says only "a library is there", not which one, and the library has no
 * symbol versions. Older remotes send 0 (the frame is zero-filled). */
#define RF_LIBC_NONE               0
/* uClibc-ng major.minor.sub as its RF_LIBC_ID: 1.0.N for N in 1..254, else RF_LIBC_NONE */
#define RF_LIBC_ID(maj, min, sub)  (((maj) == 1 && (min) == 0 && (sub) >= 1 && (sub) <= 254) ? (sub) : RF_LIBC_NONE)
/* VERSION_REPORT payload[9]: a second capability byte (payload[7] bits 0x01-0x08 are promised to
 * #351, #875 and #959). 0 from older remotes. */
#define RF_CAP9_DEVICE_ICONS       0x01  /* stores RF_MSG_DEVICE_CMD_ICONS (0x46): device-page icons and flags */
#define RF_CAP9_STEP_STATE         0x02  /* shows RF_MSG_STEP_STATE (0x4A) on its switch screen; asks for the
                                            single fixes of Help (RF_MSG_FIX_*) */
#define RF_CAP9_RECEIVER           0x04  /* shows RF_MSG_RECEIVER_INFO (0x49) */
#define RF_CAP9_HA_LIGHT_COLOR     0x08  /* knows the state fields color_temp and hue (5.3): an update to it
                                            brings a push, an older remote kept them as 0 */
#define RF_CAP9_HA_OWN_ORDER       0x10  /* keeps RF_HA_DEV_OWN_ORDER (5.3): an update to it brings a push,
                                            an older remote did not store the flag */
#define RF_CAP9_HA_CLIMATE         0x20  /* knows a thermostat (5.3): a slider with a range and a step
                                            (RF_HA_TEXT_RANGE), the state fields mode and fan mode and the
                                            room's temperature; an update to it brings a push */
#define RF_CAP9_ACT_PAGES          0x40  /* takes RF_MSG_ACT_PAGE; an update to it brings a push */
#define RF_CAP9_ACT_APPS           0x80  /* takes RF_MSG_ACT_APP; an update to it brings a push */

/* VERSION_REPORT payload[13]: a third capability byte. 0 from older remotes. */
#define RF_CAP13_OPEN_PAGE         0x01  /* takes RF_MSG_OPEN_PAGE (0x4F) */
#define RF_CAP13_TOUCH_KEYS        0x02  /* takes RF_MSG_TOUCH_KEY_BIND (0x50), sends RF_KEY_STAR / RF_KEY_HOME */
#define RF_CAP13_DEV_GROUPS        0x04  /* takes RF_MSG_DEV_GROUP and RF_ACT_FLAG_HIDDEN; an update to it brings a push */
#define RF_CAP13_ACT_SWIPE_ORDER   0x08  /* accepts RF_MSG_ACT_SWIPE_ORDER */
#define RF_CAP13_HOME_TILES        0x20  /* takes RF_MSG_TILE_STYLE and rf_home_options() in SETTINGS_PUSH[22] */
#define RF_CAP13_DIAG              0x80  /* accepts a diagnostic request */

/* The keys of the touch remotes' gesture screen (RF_MSG_BUTTON_PRESS), named by the Hub as the stock
 * remote named them (rf_keymap.c map_button_code()): a key map binds them like any other key */
#define RF_KEY_SWIPE_UP            0x0FF6
#define RF_KEY_SWIPE_DOWN          0x0FF7
#define RF_KEY_SWIPE_LEFT          0x0FF8
#define RF_KEY_SWIPE_RIGHT         0x0FF9
#define RF_KEY_TAP                 0x0FFA
/* The capacitive touch keys below the screen when bound to a Hub action */
#define RF_KEY_STAR                0x0FFB
#define RF_KEY_HOME                0x0FFC

/* Screen timeout of the remote settings, in seconds: 0 kept the screen on (and the remote awake)
 * until the battery was empty. The remote's own Settings screen offers 10 to 120 s. (RF_SCREEN_TIMEOUT_MIN, RF_SCREEN_TIMEOUT_MAX, harmony_limits.h) */
static inline int rf_clamp_screen_timeout(int s) {
    return s < RF_SCREEN_TIMEOUT_MIN ? RF_SCREEN_TIMEOUT_MIN : (s > RF_SCREEN_TIMEOUT_MAX ? RF_SCREEN_TIMEOUT_MAX : s);
}

/* Activity and device names, including the NUL, on remotes that report RF_CAP_LONG_NAMES (RF_NAME_SIZE, harmony_limits.h) */

/* Flags */
#define RF_FLAG_ACK_REQ  0x01
#define RF_FLAG_IS_ACK   0x02
/* A frame of a streamed config push: the low nibble of hdr_flag is its index in the push (mod 16) */
#define RF_FLAG_STREAM   0x04

typedef struct {
    uint8_t report_id;   /* Always 0x20 (CC2544 Very Long Report) */
    uint8_t dev_slot;    /* Destination/Source device slot (e.g. 0x01 / 0x02) */
    uint8_t sub_id;      /* Always 0x12 (CC2544 eQuad tunnel sub-ID required by firmware) */
    uint8_t seq;         /* Sequence number 0-255, wrapping */
    uint8_t hdr_flag;    /* 0x40 | (seq & 0x0F) or 0x60 | (seq & 0x0F) for CC2544 eQuad framing */
    uint8_t msg_type;    /* Message type (see RF_MSG_* constants) */
    uint8_t flags;       /* bit 0: ACK_REQ, bit 1: IS_ACK, bits 4-7: chunk_index */
    uint8_t payload[25]; /* Message-specific, zero-padded (25 bytes payload to keep 32 bytes total) */
} __attribute__((packed)) rf_frame_t;

/* Helper: build a frame */
static inline void rf_build_frame(rf_frame_t *f, uint8_t dev_slot, uint8_t type, uint8_t seq, uint8_t flags,
                                  const uint8_t *payload, size_t payload_len) {
    memset(f, 0, sizeof(*f));
    f->report_id = RF_REPORT_ID;
    f->dev_slot = dev_slot;
    f->sub_id = 0x12;
    f->seq = seq;
    f->hdr_flag = 0x50 | (seq & 0x0F);
    f->msg_type = type;
    f->flags = flags;
    if (payload && payload_len > 0) {
        if (payload_len > sizeof(f->payload)) payload_len = sizeof(f->payload);
        memcpy(f->payload, payload, payload_len);
    }
}

/* The key event counter after c: 1..255, then 1 again (0 is never sent by a counting remote) */
static inline uint8_t rf_key_counter_next(uint8_t c) {
    return (uint8_t)(c >= 255 ? 1 : c + 1);
}

/* Sub-ID of a Hub frame as the remote's radio delivers it (raw[2] of report 0x20). A stock Hub
 * radio sends 0x12. The remote's CC2544 keeps air types 0x10-0x12 from any other host to itself
 * (HID++), so an nRF52840 dongle Hub sends 0x13; the remote takes both. */
#define RF_SUBID_HUB      0x12
#define RF_SUBID_HUB_ALT  0x13
#define RF_IS_HUB_SUBID(b) ((b) == RF_SUBID_HUB || (b) == RF_SUBID_HUB_ALT)

/* Helper: validate received frame. A new message type must be added here (the last ones are
   RF_MSG_STEP_STATE, RF_MSG_FIX_REQUEST, RF_MSG_FIX_STATUS, RF_MSG_ACT_PAGE, RF_MSG_ACT_APP,
   RF_MSG_OPEN_PAGE, RF_MSG_TOUCH_KEY_BIND, RF_MSG_DEV_GROUP,
   RF_MSG_ACT_SWIPE_ORDER, RF_MSG_TILE_STYLE and RF_MSG_DIAG_CONTROL), or the remote drops it before any handler sees it. */
static inline int rf_is_valid_frame(const uint8_t *raw, size_t len) {
    if (len >= 32 && raw[0] == RF_REPORT_ID && RF_IS_HUB_SUBID(raw[2])) {
        if ((raw[4] & 0xE0) == 0x40 || (raw[4] & 0xE0) == 0x60) {
            uint8_t t = raw[5];
            return (t >= RF_MSG_ACTIVITY_SYNC && t <= RF_MSG_DEVICE_CMD_INDEX) ||
                   (t >= RF_MSG_BUTTON_PRESS && t <= RF_MSG_SLEEP_REQ) ||
                   (t >= RF_MSG_OTA_START && t <= RF_MSG_UI_STATE) ||
                   (t >= RF_MSG_BLOB_START && t <= RF_MSG_PLUGIN_DATA) || /* blobs, IR_PLAY (0x43), plugins */
                   (t == RF_MSG_DIAG_CONTROL) ||
                   (t == RF_MSG_DEVICE_CMD_ICONS) || (t == RF_MSG_KEY_FEEDBACK) || (t == RF_MSG_MEDIA_CONTROL) || (t == RF_MSG_RECEIVER_INFO) ||
                   (t >= RF_MSG_STEP_STATE && t <= RF_MSG_TOUCH_KEY_BIND) || (t == RF_MSG_DEV_GROUP) ||
                   (t == RF_MSG_ACT_SWIPE_ORDER) || (t == RF_MSG_TILE_STYLE) ||
                   (t >= RF_MSG_HA_DEVICE && t <= RF_MSG_NOW_PLAYING) ||
                   (t == RF_MSG_ACK || t == RF_MSG_PING);
        }
        return 0;
    }
    if (len >= 30 && raw[0] == 0x12) {
        if ((raw[2] & 0xE0) == 0x40 || (raw[2] & 0xE0) == 0x60) {
            uint8_t t = raw[3];
            return (t >= RF_MSG_ACTIVITY_SYNC && t <= RF_MSG_DEVICE_CMD_INDEX) ||
                   (t >= RF_MSG_BUTTON_PRESS && t <= RF_MSG_SLEEP_REQ) ||
                   (t >= RF_MSG_OTA_START && t <= RF_MSG_UI_STATE) ||
                   (t >= RF_MSG_BLOB_START && t <= RF_MSG_PLUGIN_DATA) || /* blobs, IR_PLAY (0x43), plugins */
                   (t == RF_MSG_DIAG_CONTROL) ||
                   (t == RF_MSG_DEVICE_CMD_ICONS) || (t == RF_MSG_KEY_FEEDBACK) || (t == RF_MSG_MEDIA_CONTROL) || (t == RF_MSG_RECEIVER_INFO) ||
                   (t >= RF_MSG_STEP_STATE && t <= RF_MSG_TOUCH_KEY_BIND) || (t == RF_MSG_DEV_GROUP) ||
                   (t == RF_MSG_ACT_SWIPE_ORDER) || (t == RF_MSG_TILE_STYLE) ||
                   (t >= RF_MSG_HA_DEVICE && t <= RF_MSG_NOW_PLAYING) ||
                   (t == RF_MSG_ACK || t == RF_MSG_PING);
        }
        return 0;
    }
    return 0;
}

/* Helper: standard CRC16-CCITT for icon/asset validation */
static inline uint16_t rf_crc16(const uint8_t *data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int j = 0; j < 8; j++) {
            if (crc & 0x8000) crc = (crc << 1) ^ 0x1021;
            else crc <<= 1;
        }
    }
    return crc;
}

/* Which switch an RF_MSG_STEP_STATE belongs to, in one byte: of the activity id as
 * RF_MSG_ACTIVITY_SYNC carries it (at most 10 characters). A remote that shows another switch (a
 * newer request, a start notice that was lost) leaves the frame out. */
static inline uint8_t rf_step_tag(const char *activity_id) {
    size_t n = 0;
    while (activity_id && n < 10 && activity_id[n]) n++;
    return (uint8_t)(rf_crc16((const uint8_t *)activity_id, n) & 0xFF);
}

/* Helper: standard CRC32 for OTA binary verification / resume */
static inline uint32_t rf_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int j = 0; j < 8; j++) {
            crc = (crc >> 1) ^ (0xEDB88320 & (0u - (crc & 1)));
        }
    }
    return ~crc;
}

/* Helper: build ACK frame */
/* A custom icon id becomes part of file names on the remote (/data/assets/custom/<id>.png),
 * so both sides accept only [A-Za-z0-9_-] and 1..RF_ICON_ID_MAX characters. The same rule is
 * used for the icon type. */
static inline int rf_icon_id_valid(const char *id) {
    if (!id || !id[0]) return 0;
    for (size_t n = 0; id[n]; n++) {
        char c = id[n];
        if (n >= RF_ICON_ID_MAX) return 0;
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return 0;
    }
    return 1;
}

/* The chunk counts of a windowed transfer in an ACK: 24 bits, the high byte apart (0 from older
 * remotes, whose transfers stay below 65536 chunks) */
static inline void rf_put_contig(uint8_t *payload, uint32_t c) { /* a data ACK */
    payload[2] = (uint8_t)c;
    payload[3] = (uint8_t)(c >> 8);
    payload[5] = (uint8_t)(c >> 16);
}
/* The ACK of a windowed data frame has 4 bits of a chunk number where others have the number of the frame
 * they answer: with this mark a Hub does not take a late one for the answer to its START or END. The START
 * was then refused or not there yet, and the remote dropped every chunk of the blob until the Hub gave up.
 * payload[14]: the data bytes of the chunks it counts (0 from older remotes). */
static inline void rf_mark_data_ack(uint8_t *payload, uint16_t chunk_bytes) {
    payload[13] = 0xDA;
    payload[14] = (uint8_t)chunk_bytes;
}
static inline bool rf_is_data_ack(const uint8_t *payload) { return payload[13] == 0xDA; }
static inline uint32_t rf_get_contig(const uint8_t *payload) {
    return (uint32_t)payload[2] | (uint32_t)payload[3] << 8 | (uint32_t)payload[5] << 16;
}
static inline void rf_put_resume(uint8_t *payload, uint32_t c) { /* the ACK of a BLOB_START */
    payload[6] = (uint8_t)c;
    payload[7] = (uint8_t)(c >> 8);
    payload[8] = (uint8_t)(c >> 16);
}
static inline uint32_t rf_get_resume(const uint8_t *payload) {
    return (uint32_t)payload[6] | (uint32_t)payload[7] << 8 | (uint32_t)payload[8] << 16;
}

static inline void rf_large_unmix(uint8_t *data, size_t len) {
    uint8_t x = 0x5A;
    for (size_t i = 0; i < len; i++, x = (uint8_t)(x * 109u + 89u)) data[i] ^= x;
}

/* A START ACK's offer of large frames, with the chunk to resume from in those */
static inline void rf_put_large_resume(uint8_t *payload, uint32_t c) {
    payload[9] = RF_LARGE_DATA_BYTES;
    payload[10] = (uint8_t)c;
    payload[11] = (uint8_t)(c >> 8);
    payload[12] = (uint8_t)(c >> 16);
}
static inline uint32_t rf_get_large_resume(const uint8_t *payload) {
    return (uint32_t)payload[10] | (uint32_t)payload[11] << 8 | (uint32_t)payload[12] << 16;
}

static inline void rf_build_ack(rf_frame_t *f, uint8_t dev_slot, uint8_t acked_seq, uint8_t status) {
    memset(f, 0, sizeof(*f));
    f->report_id = RF_REPORT_ID;
    f->dev_slot = dev_slot;
    f->sub_id = 0x12;
    f->seq = acked_seq;
    f->hdr_flag = 0x40 | (acked_seq & 0x0F);
    f->msg_type = RF_MSG_ACK;
    f->flags = RF_FLAG_IS_ACK;
    f->payload[0] = acked_seq;
    f->payload[1] = status;
}

/* Activity icons are stored as keywords and sent over RF as a one-byte type
   (1..RF_ACTIVITY_ICON_COUNT). The remote turns the type back into the keyword and draws its
   themed icon for it; a remote that doesn't know a type draws an icon from the name. New
   keywords go at the end, so types keep their meaning. */
#define RF_ACTIVITY_ICON_COUNT 27
static inline const char *rf_activity_icon_keyword(uint8_t type) {
    static const char *const names[RF_ACTIVITY_ICON_COUNT] = {
        "watchtv", "movie", "music", "game", "ps", "xbox", "switch", "shield", "apple",
        "roku", "firetv", "pc", "smarttv", "sonos", "receiver", "light", "power",
        "projector", "bluray", "satellite", "soundbar", "hifi", "netflix", "night", "fireplace",
        "sunrise", "fan"
    };
    return (type >= 1 && type <= RF_ACTIVITY_ICON_COUNT) ? names[type - 1] : names[0];
}

/* Settings push payload[21]. Append IDs so a previous build keeps its own
   theme for an unknown choice. Zero always means leave unchanged. */
static inline const char *rf_theme_name(uint8_t id) {
    static const char *const names[] = { "classic", "dark", "light", "colourful", "aurora", "dusk", "tide" };
    return (id >= 1 && id <= sizeof(names) / sizeof(names[0])) ? names[id - 1] : NULL;
}

static inline uint8_t rf_theme_id(const char *name) {
    for (uint8_t id = 1; name && rf_theme_name(id); id++) {
        if (strcmp(name, rf_theme_name(id)) == 0) return id;
    }
    return 0;
}

/* The home layouts the Hub can choose in the settings push (payload[22], 1..4): the theme's,
   list, grid or carousel. 0 keeps the remote's own choice. */
static inline const char *rf_layout_name(uint8_t id) {
    static const char *const names[] = { "theme", "list", "grid", "carousel" };
    return (id >= 1 && id <= 4) ? names[id - 1] : NULL;
}

static inline uint8_t rf_layout_id(const char *name) {
    for (uint8_t id = 1; name && rf_layout_name(id); id++) {
        if (strcmp(name, rf_layout_name(id)) == 0) return id;
    }
    return 0;
}

/* SETTINGS_PUSH[22] and REMOTE_CONFIG_BACKUP[21]. Keep 1..4 for the original
 * layouts, all that a remote without RF_CAP13_HOME_TILES gets. A complete display choice uses
 * another block of four IDs per grid/footer pair. 0 still means no change. */
enum { RF_GRID_DEFAULT, RF_GRID_1X2, RF_GRID_1X3, RF_GRID_2X3, RF_GRID_3X5, RF_GRID_1X1, RF_GRID_2X2, RF_GRID_2X4,
       RF_GRID_1X4, RF_GRID_1X5, RF_GRID_2X1, RF_GRID_2X5, RF_GRID_3X1, RF_GRID_3X2, RF_GRID_3X3, RF_GRID_3X4, RF_GRID_COUNT };
enum { RF_FOOTER_THEME, RF_FOOTER_SHOW, RF_FOOTER_HIDE, RF_FOOTER_COUNT };

static inline uint8_t rf_home_options(int layout, int grid, int footer) {
    if (layout < 1 || layout > 4 || grid < 0 || grid >= RF_GRID_COUNT ||
        footer < 0 || footer >= RF_FOOTER_COUNT) return 0;
    /* Preserve the first five presets' wire codes for all three footer choices. */
    int pair = grid < 5 ? grid + 5 * footer :
               grid < 8 ? 15 + grid - 5 + 3 * footer : 24 + grid - 8 + 8 * footer;
    return layout + 4 * (1 + pair);
}

static inline int rf_home_layout(int code) {
    return code >= 1 && code <= 4 * (1 + RF_GRID_COUNT * RF_FOOTER_COUNT)
         ? (code - 1) % 4 + 1 : 0;
}

static inline int rf_home_grid(int code) {
    int pair = (code - 5) / 4;
    return pair < 15 ? pair % 5 : pair < 24 ? 5 + (pair - 15) % 3 : 8 + (pair - 24) % 8;
}

static inline int rf_home_footer(int code) {
    int pair = (code - 5) / 4;
    return pair < 15 ? pair / 5 : pair < 24 ? (pair - 15) / 3 : (pair - 24) / 8;
}

/* True if word occurs in s with no letter directly before or after it, so "ps" matches
   "PS5" and "ps.png" but not "Apps" or "Upstairs". */
static inline int rf_has_word(const char *s, const char *word) {
    size_t n = strlen(word);
    for (const char *p = strstr(s, word); p; p = strstr(p + 1, word)) {
        if ((p == s || !isalpha((unsigned char)p[-1])) && !isalpha((unsigned char)p[n])) return 1;
    }
    return 0;
}

/* True if a lower-case name or icon file names the Nintendo Switch: "nintendo" anywhere, or
   "switch" as the first word ("Switch 2", "Switch OLED", "switch.png", "switch_small.png"). After
   another word ("HDMI Switch", "Light Switch") it is a switch, not the console. */
static inline int rf_names_switch_console(const char *low) {
    return strstr(low, "nintendo") || (strncmp(low, "switch", 6) == 0 && !isalpha((unsigned char)low[6]));
}

/* Icon type for a keyword, activity name or Logitech activity type; 0 when nothing matches. */
static inline uint8_t rf_activity_icon_match(const char *s) {
    char low[64] = {0};
    for (int k = 0; s && s[k] && k < 63; k++) low[k] = (char)tolower((unsigned char)s[k]);
    if (!low[0]) return 0;
    /* Audio equipment before music ("Soundbar Audio"), music before brands ("Apple Music"),
       brands and equipment before generic words ("Apple TV", "Projector TV") */
    if (strstr(low, "soundbar") || strstr(low, "sound bar")) return 21;
    if (strstr(low, "hifi") || strstr(low, "hi-fi") || strstr(low, "vinyl") || strstr(low, "turntable") ||
        strstr(low, "record player")) return 22;
    if (strstr(low, "music") || strstr(low, "audio") || strstr(low, "radio") || strstr(low, "spotify")) return 3;
    if (strstr(low, "netflix")) return 23;
    if (strstr(low, "apple")) return 9;
    if (strstr(low, "roku")) return 10;
    if (strstr(low, "fireplace")) return 25;
    if (strstr(low, "firetv") || strstr(low, "amazon") || rf_has_word(low, "fire")) return 11;
    if (strstr(low, "shield")) return 8;
    if (strstr(low, "xbox")) return 6;
    if (strstr(low, "smarttv") || strstr(low, "smart tv")) return 13;
    if (strstr(low, "projector") || strstr(low, "beamer")) return 18;
    if (strstr(low, "satellite") || rf_has_word(low, "sat") || strstr(low, "freesat") || rf_has_word(low, "dvb")) return 20;
    if (strstr(low, "watchtv") || rf_has_word(low, "tv") || strstr(low, "television")) return 1;
    if (strstr(low, "movie") || strstr(low, "cinema") || strstr(low, "stream") || strstr(low, "plex")) return 2;
    if (strstr(low, "dvd") || strstr(low, "blu") || rf_has_word(low, "disc")) return 19;
    if (strstr(low, "game") || strstr(low, "console")) return 4;
    if (rf_has_word(low, "ps") || strstr(low, "playstation")) return 5;
    if (rf_names_switch_console(low)) return 7;
    if (rf_has_word(low, "pc") || strstr(low, "computer") || strstr(low, "laptop")) return 12;
    if (strstr(low, "sonos")) return 14;
    if (strstr(low, "receiver") || rf_has_word(low, "avr") || rf_has_word(low, "amp") ||
        strstr(low, "heos") || strstr(low, "denon")) return 15;
    if (strstr(low, "light") || strstr(low, "lamp") || strstr(low, "bulb")) return 16;
    if (strstr(low, "power") || rf_has_word(low, "off")) return 17;
    if (strstr(low, "night") || strstr(low, "sleep") || strstr(low, "bedtime") || strstr(low, "moon")) return 24;
    if (strstr(low, "sunrise") || strstr(low, "morning") || rf_has_word(low, "wake")) return 26;
    if (rf_has_word(low, "fan")) return 27;
    return 0;
}

/* Match only an icon string itself (stock Logitech GUID or keyword); 0 when it names neither. */
static inline uint8_t rf_activity_icon_from_icon(const char *icon) {
    static const struct { const char *guid; uint8_t type; } stock[] = {
        { "3bf99e7b-9904-4afa-8d3d-7337cd8e9bfd", 1 },
        { "bab09c4a-e61d-4284-b1f3-84135f562217", 2 },
        { "72d0aab4-2ed8-4644-84d2-0031bdae356e", 3 },
        { "dec07396-b858-47e8-ae50-4ab346af1d98", 5 },
        { "9d24eb35-468b-4148-a6a2-bb764aa9609c", 7 },
        { "0f40f257-68c8-4f24-9561-3cb3441da395", 9 },
        { "6ebd03b8-c815-48be-adbb-d36e06caac5e", 10 },
        { "5f5e0c9d-1d5a-4f6f-9dd4-243afccd8285", 11 },
        { "468668ab-2587-4662-9e89-cf66bd70f314", 12 },
    };
    if (!icon || !icon[0]) return 0;
    const char *base = strrchr(icon, '/');
    base = base ? base + 1 : icon;
    char low[40] = {0};
    for (int k = 0; k < 36 && base[k]; k++) low[k] = (char)tolower((unsigned char)base[k]);
    for (size_t i = 0; i < sizeof(stock) / sizeof(stock[0]); i++) {
        if (strcmp(low, stock[i].guid) == 0) return stock[i].type;
    }
    return rf_activity_icon_match(base);
}

/* Icon type for an activity. Accepts keywords and the stock Logitech image names that
   older web UIs stored; falls back to the activity name, then its type, then TV. */
static inline uint8_t rf_activity_icon_type(const char *icon, const char *name, const char *type) {
    uint8_t t = rf_activity_icon_from_icon(icon);
    if (!t) t = rf_activity_icon_match(name);
    if (!t) t = rf_activity_icon_match(type);
    return t ? t : 1;
}

/* "Music" in the remote's other languages, for an activity's name; rf_activity_icon_match() knows
   "music", which "musica" holds */
static inline int rf_names_music(const char *name) {
    static const char *const words[] = {
        "musik", "musique", "muziek",
        "m\xc3\xbasica", "m\xc3\x9asica",                     /* música, with a small and a capital u */
        "\xd7\x9e\xd7\x95\xd7\x96\xd7\x99\xd7\xa7\xd7\x94", /* Hebrew */
    };
    char low[64] = {0};
    for (int k = 0; name && name[k] && k < 63; k++) low[k] = (char)tolower((unsigned char)name[k]);
    for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++) {
        if (strstr(low, words[i])) return 1;
    }
    return 0;
}

/* Whether an activity is for listening. Its type decides ("ListenToMusic", the stock "VirtualCdMulti");
   a type that names no kind (none, "Custom", "VirtualGeneric") leaves it to the icon, and an icon that
   names none (Custom, an own picture) to the name: music, Sonos or hi-fi. */
static inline int rf_activity_is_music(const char *icon, const char *name, const char *type) {
    if (type && strncmp(type, "VirtualCd", 9) == 0) return 1;
    uint8_t t = rf_activity_icon_match(type);
    if (!t) t = rf_activity_icon_from_icon(icon);
    if (!t) {
        t = rf_activity_icon_match(name);
        if (t != 21 && rf_names_music(name)) return 1; /* a soundbar stays one, as "Soundbar Music" does */
    }
    return t == 3 || t == 14 || t == 22;
}

/* Short button name mapping (key_code -> 12-byte short name) */
static inline const char *rf_short_button_name(uint16_t key_code) {
    switch (key_code) {
        case 0x01EC: return "PwrOff";
        case 0x0052: return "Up";
        case 0x0051: return "Down";
        case 0x0050: return "Left";
        case 0x004F: return "Right";
        case 0x0058: return "Select";
        case 0x0225: return "Back";
        case 0x0065: return "Menu";
        case 0x0094: return "Exit";
        case 0x01FF: return "Info";
        case 0x008D: return "Guide";
        case 0x0089: return "Live";
        case 0x009A: return "Dvr";
        case 0x00E9: return "VolUp";
        case 0x00EA: return "VolDown";
        case 0x00E2: return "Mute";
        case 0x009C: return "ChUp";
        case 0x009D: return "ChDown";
        case 0x0224: return "Back";
        case 0x00B0: return "Play";
        case 0x00B1: return "Pause";
        case 0x00B2: return "Record";
        case 0x00B3: return "FFwd";
        case 0x00B4: return "Rew";
        case 0x00B7: return "Stop";
        case 0x01F7: return "Red";
        case 0x01F6: return "Green";
        case 0x01F5: return "Yellow";
        case 0x01F4: return "Blue";
        case 0x0FF2: return "Ha1";
        case 0x0FF3: return "Ha2";
        case 0x0FF4: return "Ha3";
        case 0x0FF5: return "Ha4";
        case 0x0FF0: return "RockUp";
        case 0x0FF1: return "RockDn";
        /* The number keys (the Companion's, the touch remotes' number pad) */
        case 0x001E: return "Number1";
        case 0x001F: return "Number2";
        case 0x0020: return "Number3";
        case 0x0021: return "Number4";
        case 0x0022: return "Number5";
        case 0x0023: return "Number6";
        case 0x0024: return "Number7";
        case 0x0025: return "Number8";
        case 0x0026: return "Number9";
        case 0x0027: return "Number0";
        case 0x0056: return "NumberPlus";
        case 0x0028: return "NumberEnter";
        /* The gesture screen of the touch remotes */
        case RF_KEY_SWIPE_UP:    return "SwipeUp";
        case RF_KEY_SWIPE_DOWN:  return "SwipeDown";
        case RF_KEY_SWIPE_LEFT:  return "SwipeLeft";
        case RF_KEY_SWIPE_RIGHT: return "SwipeRight";
        case RF_KEY_TAP:         return "Tap";
        case RF_KEY_STAR:        return "Star";
        case RF_KEY_HOME:        return "Home";
        default:     return "Unknown";
    }
}

/* Reverse of map_button_code() / rf_short_button_name() for config key names -> 16-bit code */
static inline uint16_t rf_button_name_to_code(const char *name) {
    if (!name || !name[0]) return 0;
    static const struct { const char *name; uint16_t code; } tbl[] = {
        { "PowerOffActivity", 0x01EC }, { "PwrOff", 0x01EC },
        { "WatchTVActivity",  0x01ED }, { "MusicActivity", 0x01E8 }, { "MovieActivity", 0x01E9 },
        { "UpArrow",          0x004B }, { "DownArrow", 0x004E },
        { "DirectionUp",      0x0052 }, { "Up", 0x0052 },
        { "DirectionDown",    0x0051 }, { "Down", 0x0051 },
        { "DirectionLeft",    0x0050 }, { "Left", 0x0050 },
        { "DirectionRight",   0x004F }, { "Right", 0x004F },
        { "Select",           0x0058 }, { "Ok", 0x0058 },
        { "NumberEnter",      0x0028 }, { "Enter", 0x0028 },
        { "Back",             0x0225 }, { "PrevChannel", 0x0224 },
        { "Menu",             0x0065 }, { "Exit", 0x0094 },
        { "Info",             0x01FF }, { "Guide", 0x008D },
        { "Live",             0x0089 }, { "Dvr", 0x009A },
        { "VolumeUp",         0x00E9 }, { "VolUp", 0x00E9 },
        { "VolumeDown",       0x00EA }, { "VolDown", 0x00EA },
        { "VolumeMute",       0x00E2 }, { "Mute", 0x00E2 },
        { "ChannelUp",        0x009C }, { "ChUp", 0x009C },
        { "ChannelDown",      0x009D }, { "ChDown", 0x009D },
        { "Play",             0x00B0 }, { "Pause", 0x00B1 },
        { "Record",           0x00B2 }, { "FastForward", 0x00B3 }, { "FFwd", 0x00B3 },
        { "Rewind",           0x00B4 }, { "Rew", 0x00B4 }, { "Stop", 0x00B7 },
        { "Red",              0x01F7 }, { "Green", 0x01F6 },
        { "Yellow",           0x01F5 }, { "Blue", 0x01F4 },
        { "Number1",          0x001E }, { "Number2", 0x001F }, { "Number3", 0x0020 },
        { "Number4",          0x0021 }, { "Number5", 0x0022 }, { "Number6", 0x0023 },
        { "Number7",          0x0024 }, { "Number8", 0x0025 }, { "Number9", 0x0026 },
        { "Number0",          0x0027 }, { "NumberPlus", 0x0056 },
        { "Ha1",              0x0FF2 }, { "Ha2", 0x0FF3 }, { "Ha3", 0x0FF4 }, { "Ha4", 0x0FF5 },
        { "RockerUp",         0x0FF0 }, { "RockUp", 0x0FF0 },
        { "RockerDown",       0x0FF1 }, { "RockDn", 0x0FF1 },
        { "SwipeUp",          RF_KEY_SWIPE_UP }, { "SwipeDown", RF_KEY_SWIPE_DOWN },
        { "SwipeLeft",        RF_KEY_SWIPE_LEFT }, { "SwipeRight", RF_KEY_SWIPE_RIGHT },
        { "Tap",              RF_KEY_TAP },
        { "Star",             RF_KEY_STAR },
        { "Home",             RF_KEY_HOME },
    };
    for (size_t i = 0; i < sizeof(tbl) / sizeof(tbl[0]); i++) {
        if (strcasecmp(name, tbl[i].name) == 0) return tbl[i].code;
    }
    return 0;
}

/* Every code whose key the Hub names name (rf_short_button_name()): "Back" is three keys (Back,
 * the Elite's PrevChannel key KEY_PREVIOUS, and 0x0046), the others one. Returns the count. */
static inline int rf_button_name_codes(const char *name, uint16_t out[3]) {
    if (name && strcmp(name, "Back") == 0) {
        out[0] = 0x0225; out[1] = 0x0224; out[2] = 0x0046;
        return 3;
    }
    out[0] = rf_button_name_to_code(name);
    return out[0] ? 1 : 0;
}

#endif /* HARMONY_RF_PROTO_H */
