/* Link stubs for rf_plugin.c (remote plugins), for the unit tests that link rf_api.c, rf_ota.c or
 * rf_config_push.c without the rest of hub_rf. No transfer ever runs. */
#ifndef RF_PLUGIN_STUBS_H
#define RF_PLUGIN_STUBS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "rf_plugin.h"

bool rf_plugin_busy(void) { return false; }
#ifndef RF_PLUGIN_STUBS_BUSY_ONLY
__attribute__((weak)) void rf_diag_api(int fd,int slot,int op,unsigned src,unsigned kb) { (void)fd;(void)slot;(void)op;(void)src;(void)kb; }
bool rf_plugin_stage_path_ok(const char *path) { (void)path; return false; }
int rf_plugin_install_start(int slot, const char *path, const char *id) { (void)slot; (void)path; (void)id; return -2; }
int rf_plugin_status_json(char *buf, size_t len) { return snprintf(buf, len, "{\"state\":\"idle\"}"); }
int rf_plugin_ctrl(int slot, uint8_t op, uint8_t arg, const char *id, uint8_t *status) {
    (void)slot; (void)op; (void)arg; (void)id; (void)status; return -1;
}
int rf_plugin_list(int slot, rf_plugin_entry_t *out, int max, int timeout_ms) {
    (void)slot; (void)out; (void)max; (void)timeout_ms; return -1;
}
bool rf_plugin_open_app(uint8_t slot, const char *id) { (void)slot; (void)id; return false; }
void rf_plugin_space(int slot, rf_plugin_space_t *out) { (void)slot; *out = (rf_plugin_space_t){ 0 }; }
int rf_plugin_app_state(int slot, char *id, size_t id_sz) { (void)slot; if (id_sz) id[0] = '\0'; return 0; }
void rf_plugin_note_ctrl(uint8_t slot, const rf_frame_t *f) { (void)slot; (void)f; }
void rf_plugin_note_data(uint8_t slot, const rf_frame_t *f) { (void)slot; (void)f; }
static size_t g_stub_sent_len; /* the last message for an app: "<id>\\0<text>" */
static uint8_t g_stub_sent[RF_PLUGIN_ID_MAX + 1 + RF_PLUGIN_MSG_MAX];
int rf_plugin_send_data(int slot, const uint8_t *msg, size_t len) {
    (void)slot;
    g_stub_sent_len = len;
    if (len <= sizeof(g_stub_sent)) memcpy(g_stub_sent, msg, len);
    return 0;
}
#endif
#endif
