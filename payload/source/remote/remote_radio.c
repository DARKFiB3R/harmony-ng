/* Settings > System > Faster radio: remote_radio.h */
#include "remote_radio.h"

#include <fcntl.h>
#include <pthread.h>

#define CC2544_REMOTE
#include "cc2544_fast.h"
#include "remote_fb.h"
#include "remote_i18n.h"
#include "remote_power.h"
#include "remote_present.h"
#include "remote_state.h"
#include "remote_ui.h"

static void draw_progress(void) {
    if (!g_fb_mem || !g_screen_on) return;
    fb_fill_rect(0, 0, FB_WIDTH, FB_HEIGHT, RGB_BG);
    ui_status_title(tr(STR_RADIO_SPEED));
    ui_label(10, 110, 220, 44, tr(STR_RADIO_WRITING), &g_font_title, RGB_WHITE, true);
    ui_label(10, 160, 220, 32, tr(STR_RADIO_ABOUT_A_MINUTE), g_theme.font_main_base, RGB_TEXT_MUTED, true);
    ui_label(10, 192, 220, 32, tr(STR_RADIO_KEEP_BATTERY), g_theme.font_main_base, RGB_YELLOW, true);
    fb_present(g_backbuffer, false);
}

static volatile bool s_feeding;
static void *feed_watchdog(void *arg) {
    while (s_feeding) {
        remote_wdt_ping();
        usleep(500000);
    }
    return arg;
}

void remote_radio_run(int want) {
    if (!cc2544_fw_due(RADIO_PENDING_FILE, want)) return;
    draw_progress();
    remote_wdt_init();
    pthread_t feeder;
    s_feeding = true;
    /* Without the feeder the watchdog would cut the write */
    if (pthread_create(&feeder, NULL, feed_watchdog, NULL) != 0) {
        show_notice(tr(STR_RADIO_FAILED), 6000);
        return;
    }
    bool fast;
    cc2544_fw_result_t result = cc2544_fw_change(&cc2544_remote, RADIO_PENDING_FILE, want, &fast);
    s_feeding = false;
    pthread_join(feeder, NULL);
    if (result == CC2544_FW_DONE && fast) {
        int fd = open(RADIO_FAST_FILE, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
        if (fd >= 0) close(fd);
    } else if (result == CC2544_FW_DONE) {
        unlink(RADIO_FAST_FILE);
    }
    if (result != CC2544_FW_NONE)
        show_notice(tr(result == CC2544_FW_DONE ? STR_RADIO_DONE : result == CC2544_FW_UNKNOWN ? STR_RADIO_UNKNOWN : STR_RADIO_FAILED), 6000);
}
