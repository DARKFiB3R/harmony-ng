#ifndef HARMONY_RF_OTA_H
#define HARMONY_RF_OTA_H

#include "rf_state.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

void ota_set_progress(uint32_t sent_bytes, uint16_t sent_chunks);
void ota_set_status(int status, bool in_prog, const char *err);
void ota_note_chunk_ack(uint8_t slot, const uint8_t *payload); /* every RF_MSG_ACK; uses windowed OTA chunk ACKs of the remote being updated only */
void *rf_ota_sender_worker(void *arg);
/* Sends RF_OTA_SYSTEM_IMAGE (kernel and root file system) to the remote of slot arg; progress and
 * result as the remote_ui update's (g_rf_ota). The remote checks it, installs it and restarts. */
void *rf_system_ota_worker(void *arg);
/* The windowed transfer of RF_OTA_HDR_DATA frames (OTA and blobs), large ones where both radios have
 * them. start_ack: payload of the remote's START ACK (what it takes, where to resume). progress (may be
 * NULL) gets the bytes the remote has. True when it has all of them, else err says why (can resume). */
bool rf_send_windowed(FILE *f, uint8_t target_slot, const uint8_t *start_ack, uint32_t tot_bytes,
                      void (*progress)(uint32_t sent, uint32_t total), const char *label, char *err, size_t err_sz);
bool rf_ota_verify_manifest(const uint8_t *digest, char *err_buf, size_t err_sz);
/* The same for the image named name in the manifest's bin/arm/ (RF_OTA_STATIC_IMAGE or
 * RF_OTA_SHARED_IMAGE) */
bool rf_ota_verify_manifest_for(const char *name, const uint8_t *digest, char *err_buf, size_t err_sz);
/* The two remote images of a release (scripts/publish_ota.py, bin/arm/): the static one runs on
 * every remote of the platform; the shared-library one, smaller, needs the C library of the
 * Linux 6.18 root file system and goes to remotes whose root file system reports that library
 * (rf_remote_takes_shared_image) */
#define RF_OTA_STATIC_IMAGE "remote_ui.ota.gz"
#define RF_OTA_SHARED_IMAGE "remote_ui-shared.ota.gz"
/* The Linux 6.18 system of a screen remote (build/build_remote_system.sh) */
#define RF_OTA_SYSTEM_IMAGE "remote_system.tar"
#define RF_OTA_SYSTEM_IMAGE_RECORD "/tmp/remote_system.channel"
/* The channel a retained remote image (/tmp/remote_ui.ota.gz) was checked for, next to it */
#define RF_OTA_IMAGE_RECORD "/tmp/remote_ui.ota.channel"
#define RF_OTA_SHARED_IMAGE_RECORD "/tmp/remote_ui-shared.ota.channel"
/* Downloads the remote image name (RF_OTA_*_IMAGE) of the update source to path, with its signed
 * manifest in /tmp: 0 when it is there, 3 when the release lists no such image, else another
 * value. update.sh fetch-remote-ota, else hub_fetch; tests replace it. */
extern int (*g_rf_ota_fetch)(const char *name, const char *path);
/* One download of it without update.sh: url to path with hub_fetch, 0 when it ended well; tests
 * replace it */
extern int (*g_rf_ota_hub_fetch)(const char *url, const char *path, int timeout_s);
/* The manifest file names bin/arm/<name>. Only whether to ask for it: the check of the signature
 * and the digest is rf_ota_verify_manifest_for */
bool rf_ota_manifest_lists(const char *manifest, const char *name);
void rf_ota_record_image_channel(const char *record_path, const uint8_t digest[32]);
bool rf_ota_retained_image_usable(const char *image_path, const char *record_path, char *why, size_t why_sz);
/* The update source for a remote image download: source= of update_state.conf when it fits
 * out_sz and has only URL characters the update API accepts, else the project's default */
void get_ota_repo_source(char *out_repo, size_t out_sz);

/* Active remote OTA marker (holds hub_rf pid): prevents Hub OTA from racing a remote download/transfer. */
#define REMOTE_OTA_ACTIVE_FLAG "/tmp/remote_ota_active"
/* Marks whether a remote OTA download/transfer is active (writes/removes REMOTE_OTA_ACTIVE_FLAG). */
static inline void rf_ota_mark_active(bool active) {
    if (active) {
        FILE *f = fopen(REMOTE_OTA_ACTIVE_FLAG ".tmp", "w");
        if (f) {
            fprintf(f, "%ld\n", (long)getpid());
            fclose(f);
            rename(REMOTE_OTA_ACTIVE_FLAG ".tmp", REMOTE_OTA_ACTIVE_FLAG);
        }
    } else {
        unlink(REMOTE_OTA_ACTIVE_FLAG);
    }
}
/* The owner of update.sh's lock runs: its pid, and the start time (field 22 of /proc/<pid>/stat)
 * that tells it from a later process with the same pid (update.sh, apply_lock_owner_runs) */
static inline bool rf_ota_update_lock_held(void) {
    char path[48], stat_line[512], start[24] = "", now[24] = "";
    long pid = 0;
    FILE *f = fopen("/tmp/ota_update.lock/pid", "r");
    if (!f) return false;
    if (fscanf(f, "%ld", &pid) != 1) pid = 0;
    fclose(f);
    if (pid <= 0) return false;
    snprintf(path, sizeof(path), "/proc/%ld/stat", pid);
    if (!(f = fopen(path, "r"))) return false;
    size_t n = fread(stat_line, 1, sizeof(stat_line) - 1, f);
    fclose(f);
    stat_line[n] = '\0';
    if ((f = fopen("/tmp/ota_update.lock/start", "r"))) {
        if (fscanf(f, "%23s", start) != 1) start[0] = '\0';
        fclose(f);
    }
    if (!start[0]) return true;
    const char *p = strrchr(stat_line, ')'); /* the name before it may have spaces */
    if (!p || sscanf(p + 1, "%*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %23s", now) != 1)
        return true;
    return strcmp(start, now) == 0;
}
/* A version report: the remote may take large frames now, also if it did not before */
void rf_ota_remote_heard(uint8_t slot);

#define RF_OTA_HUB_UPDATING_TEXT "A Hub update is running or waiting for a restart: finish it before updating a remote"
/* True when a Hub software update runs or has a root file system staged for the restart. What a
 * killed update.sh left does not count: a lock without its owner, a flag older than 30 minutes (as
 * update_run_active in http_api_ota.c). The flag covers the second before update.sh has the lock. */
static inline bool rf_ota_hub_updating(void) {
    struct stat st;
    if (access("/cache/kernel6/rootfs.sqfs", F_OK) == 0 || rf_ota_update_lock_held()) return true;
    if (stat("/tmp/hub_updating.flag", &st) != 0) return false;
    time_t now = time(NULL);
    return now >= st.st_mtime && now - st.st_mtime < 1800;
}

#ifdef __cplusplus
}
#endif

#endif /* HARMONY_RF_OTA_H */
