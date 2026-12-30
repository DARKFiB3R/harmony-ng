#ifndef HARMONY_MEDIA_CONTROL_H
#define HARMONY_MEDIA_CONTROL_H

/*
 * Now Playing and Media Sources (docs/NOW_PLAYING_DESIGN.md).
 *
 * Per Section 10 (Phasing), PR 3 switches the feature on by default.
 */
#ifndef HARMONY_NOW_PLAYING_V2
#define HARMONY_NOW_PLAYING_V2 1
#endif

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Standard controls (Section 3, bit positions 0..12). */
enum {
    MC_PLAY = 0,
    MC_PAUSE,
    MC_PLAY_PAUSE,
    MC_STOP,
    MC_NEXT,
    MC_PREVIOUS,
    MC_SEEK_TO,
    MC_SET_VOLUME,
    MC_VOLUME_UP,
    MC_VOLUME_DOWN,
    MC_MUTE,
    MC_SHUFFLE,
    MC_REPEAT,
    MC_COUNT
};

#define MC_BIT(c) (1u << (c))

static inline const char *media_control_name(int c) {
    static const char *const names[MC_COUNT] = {
        "Play", "Pause", "PlayPause", "Stop", "Next", "Previous",
        "SeekTo", "SetVolume", "VolumeUp", "VolumeDown", "Mute",
        "Shuffle", "Repeat"
    };
    return (c >= 0 && c < MC_COUNT) ? names[c] : NULL;
}

static inline int media_control_from_name(const char *name) {
    if (!name || !name[0]) return -1;
    for (int i = 0; i < MC_COUNT; i++) {
        if (strcmp(name, media_control_name(i)) == 0) return i;
    }
    return -1;
}

static inline int media_control_requires_value(int c) {
    return c == MC_SEEK_TO || c == MC_SET_VOLUME;
}

static inline int media_control_allows_value(int c) {
    return c == MC_SEEK_TO || c == MC_SET_VOLUME || c == MC_MUTE || c == MC_SHUFFLE || c == MC_REPEAT;
}

static inline int media_control_holdable(int c) {
    return c == MC_VOLUME_UP || c == MC_VOLUME_DOWN;
}

#ifdef __cplusplus
}
#endif

#endif /* HARMONY_MEDIA_CONTROL_H */
