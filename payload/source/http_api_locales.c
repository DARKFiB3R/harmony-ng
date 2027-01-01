#define _GNU_SOURCE
#include "http_api_locales.h"
#include "http_util.h"
#include "ota_verify.h"
#include "ota_channel.h"
#include "ota_source.h"
#include "config_store.h"
#include "cJSON.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define LOCALES_MANIFEST_MAX_BYTES (256 * 1024)
#define LOCALES_SIG_MAX_BYTES 4096
#define LOCALES_KEY_HASH_MAX 32
#define LOCALES_CODE_MAX 16

static const char *locales_dir(void) {
#ifdef TEST_HARNESS
    const char *p = getenv("HARMONY_TEST_LOCALES_DIR");
    return (p && p[0]) ? p : "/tmp/harmony_test_locales";
#else
    return HARMONY_LOCALES_DIR;
#endif
}

int locale_code_is_valid(const char *code) {
    if (!code) return 0;
    size_t n = strlen(code);
    if (n < 2 || n > LOCALES_CODE_MAX) return 0;
    if (!islower((unsigned char)code[0]) || !islower((unsigned char)code[1])) return 0;
    size_t i = 2;
    while (i < n) {
        if (code[i] != '-') return 0;
        i++;
        if (i >= n || !isalnum((unsigned char)code[i])) return 0;
        while (i < n && isalnum((unsigned char)code[i])) i++;
    }
    return 1;
}

static int hex_str_ok(const char *s, size_t max_len) {
    if (!s || !s[0]) return 0;
    size_t n = strlen(s);
    if (n > max_len) return 0;
    for (size_t i = 0; i < n; i++) {
        if (!isxdigit((unsigned char)s[i])) return 0;
    }
    return 1;
}

static int file_is_gzip(const char *path, long *out_size) {
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size < 20 || st.st_size > HARMONY_LOCALE_MAX_BYTES) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned char hdr[2] = {0, 0};
    size_t nr = fread(hdr, 1, 2, f);
    fclose(f);
    if (nr != 2 || hdr[0] != 0x1f || hdr[1] != 0x8b) return 0;
    if (out_size) *out_size = (long)st.st_size;
    return 1;
}

static void read_meta(const char *dir, const char *code, char *keys_hash, size_t kh_sz,
                      char *sha256, size_t sha_sz) {
    keys_hash[0] = '\0';
    sha256[0] = '\0';
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.meta", dir, code);
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(keys_hash, (int)kh_sz, f)) {
        keys_hash[strcspn(keys_hash, "\r\n")] = '\0';
    }
    if (fgets(sha256, (int)sha_sz, f)) {
        sha256[strcspn(sha256, "\r\n")] = '\0';
    }
    fclose(f);
}

static int write_meta(const char *dir, const char *code, const char *keys_hash,
                      const char *sha256, long size) {
    char path[512], tmp[528];
    snprintf(path, sizeof(path), "%s/%s.meta", dir, code);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    int ok = (fprintf(f, "%s\n%s\n%ld\n", keys_hash ? keys_hash : "",
                      sha256 ? sha256 : "", size) > 0);
    if (fclose(f) != 0) ok = 0;
    if (!ok) {
        unlink(tmp);
        return -1;
    }
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

static int ensure_dir(const char *dir) {
    struct stat st;
    if (stat(dir, &st) == 0) return S_ISDIR(st.st_mode) ? 0 : -1;
#ifndef TEST_HARNESS
    mkdir("/data/harmony", 0755);
#endif
    return mkdir(dir, 0755) == 0 || errno == EEXIST ? 0 : -1;
}

static int copy_file_atomic(const char *src, const char *dst) {
    char tmp[528];
    snprintf(tmp, sizeof(tmp), "%s.tmp", dst);
    FILE *in = fopen(src, "rb");
    if (!in) return -1;
    FILE *out = fopen(tmp, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }
    unsigned char buf[4096];
    size_t nr;
    int ok = 1;
    while ((nr = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, nr, out) != nr) {
            ok = 0;
            break;
        }
    }
    if (ferror(in)) ok = 0;
    fclose(in);
    if (fclose(out) != 0) ok = 0;
    if (!ok) {
        unlink(tmp);
        return -1;
    }
    if (rename(tmp, dst) != 0) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

static int fetch_ota_rel_file(const char *base_url, const char *rel_path, const char *out_path,
                              long max_bytes, unsigned int max_ms, int timeout_s) {
#ifdef TEST_HARNESS
    const char *local = getenv("HARMONY_TEST_FETCH_DIR");
    if (local && local[0]) {
        (void)base_url;
        (void)max_ms;
        (void)timeout_s;
        char src[512];
        snprintf(src, sizeof(src), "%s/%s", local, rel_path);
        struct stat st;
        if (stat(src, &st) != 0 || st.st_size <= 0 || st.st_size > max_bytes) return -1;
        return copy_file_atomic(src, out_path);
    }
#endif
    char url[512];
    int n = snprintf(url, sizeof(url), "%s/%s", base_url, rel_path);
    if (n <= 0 || (size_t)n >= sizeof(url)) return -1;
    int rc = fetch_url_checked(url, out_path, max_bytes, max_ms, timeout_s);
    if (rc == RUN_NO_FETCH) {
        static const char *const wget_paths[] = { "/cache/bin/busybox", "/data/harmony/bin/busybox" };
        char tsec[12];
        snprintf(tsec, sizeof(tsec), "%d", timeout_s > 0 ? timeout_s : 10);
        for (size_t i = 0; i < sizeof(wget_paths) / sizeof(wget_paths[0]); i++) {
            if (access(wget_paths[i], X_OK) != 0) continue;
            char *argv[] = { (char *)wget_paths[i], "wget", "-q", "--no-check-certificate",
                             "-T", tsec, "-O", (char *)out_path, url, NULL };
            rc = run_argv_limited(argv, out_path, max_bytes, max_ms);
            if (rc == 0 || rc == RUN_TOO_BIG || rc == RUN_TOO_SLOW) break;
        }
    }
    return rc;
}

static void resolve_ota_source(char *out, size_t out_sz) {
    out[0] = '\0';
    ota_channel_t ch;
    ota_channel_read(&ch);
    if (ota_channel_is_dev(&ch) && ota_dev_keys_built_in() > 0) {
        ota_channel_dev_url(&ch, out, out_sz);
        if (out[0]) return;
    }
    struct hub_settings hs;
    memset(&hs, 0, sizeof(hs));
    config_store_get_settings(&hs);
    if (hs.update_repo[0]) {
        char norm[256];
        snprintf(norm, sizeof(norm), "%s", hs.update_repo);
        ota_source_normalize(norm);
        if (ota_source_url_ok(norm)) {
            snprintf(out, out_sz, "%s", norm);
            return;
        }
    }
    FILE *f = fopen("/data/harmony/update_state.conf", "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof(line), f)) {
            if (strncmp(line, "source=", 7) == 0) {
                char *src = line + 7;
                src[strcspn(src, "\r\n")] = '\0';
                if (strncmp(src, HARMONY_OTA_DEV_URL, strlen(HARMONY_OTA_DEV_URL)) != 0 &&
                    ota_source_url_ok(src)) {
                    snprintf(out, out_sz, "%s", src);
                    fclose(f);
                    return;
                }
                break;
            }
        }
        fclose(f);
    }
    snprintf(out, out_sz, "%s", HARMONY_OTA_DEFAULT_URL);
}

static void send_locale_file(int client_fd, const char *method, const char *path) {
    struct stat st;
    FILE *f = fopen(path, "rb");
    if (!f || fstat(fileno(f), &st) != 0 || st.st_size <= 0) {
        if (f) fclose(f);
        send_json_error(client_fd, 404, "Language pack not installed");
        close(client_fd);
        return;
    }
    char hdr[512];
    int hlen = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json\r\n"
        "Content-Encoding: gzip\r\n"
        "Vary: Accept-Encoding\r\n"
        "Cache-Control: no-cache\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Content-Length: %ld\r\n"
        "Connection: close\r\n\r\n",
        (long)st.st_size);
    if (http_send_all(client_fd, hdr, (size_t)hlen) == 0 && strcmp(method, "HEAD") != 0) {
        unsigned char buf[4096];
        size_t nr;
        while ((nr = fread(buf, 1, sizeof(buf), f)) > 0) {
            if (http_send_all(client_fd, buf, nr) != 0) break;
        }
    }
    fclose(f);
    close(client_fd);
}

static void handle_list(int client_fd) {
    const char *dir = locales_dir();
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", 1);
    cJSON *arr = cJSON_AddArrayToObject(resp, "locales");

    DIR *d = opendir(dir);
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            const char *name = de->d_name;
            size_t len = strlen(name);
            if (len <= 8 || strcmp(name + len - 8, ".json.gz") != 0) continue;
            size_t clen = len - 8;
            if (clen > LOCALES_CODE_MAX) continue;
            char code[LOCALES_CODE_MAX + 1];
            memcpy(code, name, clen);
            code[clen] = '\0';
            if (!locale_code_is_valid(code)) continue;

            char full[512];
            snprintf(full, sizeof(full), "%s/%s", dir, name);
            struct stat st;
            if (stat(full, &st) != 0 || st.st_size <= 0) continue;

            char kh[LOCALES_KEY_HASH_MAX + 1];
            char sha[65];
            read_meta(dir, code, kh, sizeof(kh), sha, sizeof(sha));

            cJSON *item = cJSON_CreateObject();
            cJSON_AddStringToObject(item, "code", code);
            cJSON_AddNumberToObject(item, "size", (double)st.st_size);
            if (kh[0]) cJSON_AddStringToObject(item, "keysHash", kh);
            if (sha[0]) cJSON_AddStringToObject(item, "sha256", sha);
            cJSON_AddItemToArray(arr, item);
        }
        closedir(d);
    }
    send_cjson_resp(client_fd, 200, resp);
    cJSON_Delete(resp);
    close(client_fd);
}

static void handle_install(int client_fd, const char *code, const char *body) {
    if (strcmp(code, "en") == 0) {
        send_json_error(client_fd, 400, "English is built in");
        close(client_fd);
        return;
    }

    char expected_kh[LOCALES_KEY_HASH_MAX + 1] = "";
    if (body && body[0]) {
        cJSON *req_json = cJSON_Parse(body);
        if (req_json) {
            const cJSON *jkh = cJSON_GetObjectItemCaseSensitive(req_json, "expected_keys_hash");
            if (cJSON_IsString(jkh) && jkh->valuestring &&
                hex_str_ok(jkh->valuestring, LOCALES_KEY_HASH_MAX)) {
                snprintf(expected_kh, sizeof(expected_kh), "%s", jkh->valuestring);
            }
            cJSON_Delete(req_json);
        }
    }

    char base_url[512];
    resolve_ota_source(base_url, sizeof(base_url));

    char mpath[] = "/tmp/loc_man_XXXXXX";
    char spath[] = "/tmp/loc_sig_XXXXXX";
    char gpath[] = "/tmp/loc_pkg_XXXXXX";
    int mfd = mkstemp(mpath);
    int sfd = mkstemp(spath);
    int gfd = mkstemp(gpath);
    if (mfd < 0 || sfd < 0 || gfd < 0) {
        if (mfd >= 0) { close(mfd); unlink(mpath); }
        if (sfd >= 0) { close(sfd); unlink(spath); }
        if (gfd >= 0) { close(gfd); unlink(gpath); }
        send_json_error(client_fd, 500, "Cannot create temporary files");
        close(client_fd);
        return;
    }
    close(mfd);
    close(sfd);
    close(gfd);

    char *manifest_text = NULL;
    cJSON *mroot = NULL;
    char err[256] = "";
    int status = 502;

    if (fetch_ota_rel_file(base_url, "manifest.json", mpath, LOCALES_MANIFEST_MAX_BYTES, 10000, 10) != 0 ||
        fetch_ota_rel_file(base_url, "manifest.json.sig", spath, LOCALES_SIG_MAX_BYTES, 10000, 10) != 0) {
        snprintf(err, sizeof(err), "Failed to download release manifest");
        goto fail;
    }

    manifest_text = ota_load_signed_manifest(mpath, spath, err, sizeof(err));
    if (!manifest_text) {
        if (!err[0]) snprintf(err, sizeof(err), "Invalid release manifest signature");
        goto fail;
    }

    char rel_key[64];
    snprintf(rel_key, sizeof(rel_key), "locales/%s.json.gz", code);

    mroot = cJSON_Parse(manifest_text);
    cJSON *files = mroot ? cJSON_GetObjectItemCaseSensitive(mroot, "files") : NULL;
    cJSON *entry = cJSON_IsObject(files) ? cJSON_GetObjectItemCaseSensitive(files, rel_key) : NULL;
    if (!cJSON_IsObject(entry)) {
        status = 404;
        snprintf(err, sizeof(err), "Language pack '%s' is not available in this release", code);
        goto fail;
    }

    char manifest_kh[LOCALES_KEY_HASH_MAX + 1] = "";
    const cJSON *jkh = cJSON_GetObjectItemCaseSensitive(entry, "keysHash");
    if (cJSON_IsString(jkh) && jkh->valuestring && hex_str_ok(jkh->valuestring, LOCALES_KEY_HASH_MAX)) {
        snprintf(manifest_kh, sizeof(manifest_kh), "%s", jkh->valuestring);
    }
    if (expected_kh[0] && manifest_kh[0] && strcasecmp(expected_kh, manifest_kh) != 0) {
        status = 409;
        snprintf(err, sizeof(err), "The update source has this language pack for another version: update the Hub first");
        goto fail;
    }

    if (fetch_ota_rel_file(base_url, rel_key, gpath, HARMONY_LOCALE_MAX_BYTES, 15000, 15) != 0) {
        snprintf(err, sizeof(err), "Failed to download language pack");
        goto fail;
    }

    if (ota_manifest_check_file(manifest_text, rel_key, gpath, err, sizeof(err)) != 0) {
        goto fail;
    }

    long fsz = 0;
    if (!file_is_gzip(gpath, &fsz)) {
        snprintf(err, sizeof(err), "Downloaded language pack is not valid gzip");
        goto fail;
    }

    char sha[65];
    if (ota_file_sha256_hex(gpath, sha) != 0) {
        status = 500;
        snprintf(err, sizeof(err), "Failed to compute language pack checksum");
        goto fail;
    }

    const char *dir = locales_dir();
    if (ensure_dir(dir) != 0) {
        status = 500;
        snprintf(err, sizeof(err), "Failed to create locales directory");
        goto fail;
    }
    char dst[512];
    snprintf(dst, sizeof(dst), "%s/%s.json.gz", dir, code);
    if (copy_file_atomic(gpath, dst) != 0) {
        status = 500;
        snprintf(err, sizeof(err), "Failed to write language pack (flash full?)");
        goto fail;
    }
    write_meta(dir, code, manifest_kh, sha, fsz);

    cJSON_Delete(mroot);
    free(manifest_text);
    unlink(mpath);
    unlink(spath);
    unlink(gpath);

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", 1);
    cJSON_AddStringToObject(resp, "code", code);
    cJSON_AddNumberToObject(resp, "size", (double)fsz);
    cJSON_AddStringToObject(resp, "sha256", sha);
    if (manifest_kh[0]) cJSON_AddStringToObject(resp, "keysHash", manifest_kh);
    send_cjson_resp(client_fd, 200, resp);
    cJSON_Delete(resp);
    close(client_fd);
    return;

fail:
    if (mroot) cJSON_Delete(mroot);
    free(manifest_text);
    unlink(mpath);
    unlink(spath);
    unlink(gpath);
    send_json_error(client_fd, status, err[0] ? err : "Failed to install language pack");
    close(client_fd);
}

static void handle_upload(int client_fd, const char *code, const char *query,
                          const char *body, const char *req) {
    if (strcmp(code, "en") == 0) {
        send_json_error(client_fd, 400, "English is built in");
        close(client_fd);
        return;
    }
    char cl_str[32] = "";
    if (!http_header_value(req, "Content-Length", cl_str, sizeof(cl_str))) {
        send_json_error(client_fd, 400, "Missing Content-Length");
        close(client_fd);
        return;
    }
    char *end = NULL;
    long body_len = strtol(cl_str, &end, 10);
    if (end == cl_str || body_len < 20 || body_len > HARMONY_LOCALE_MAX_BYTES) {
        send_json_error(client_fd, 400, "Invalid language pack size");
        close(client_fd);
        return;
    }
    const unsigned char *bytes = (const unsigned char *)body;
    if (bytes[0] != 0x1f || bytes[1] != 0x8b) {
        send_json_error(client_fd, 400, "Language pack must be gzipped JSON");
        close(client_fd);
        return;
    }

    char keys_hash[LOCALES_KEY_HASH_MAX + 1] = "";
    char expected_sha[65] = "";
    if (query && query[0]) {
        http_query_param(query, "keysHash", keys_hash, sizeof(keys_hash));
        if (keys_hash[0] && !hex_str_ok(keys_hash, LOCALES_KEY_HASH_MAX)) {
            send_json_error(client_fd, 400, "Invalid keysHash parameter");
            close(client_fd);
            return;
        }
        http_query_param(query, "sha256", expected_sha, sizeof(expected_sha));
        if (expected_sha[0] && (strlen(expected_sha) != 64 || !hex_str_ok(expected_sha, 64))) {
            send_json_error(client_fd, 400, "Invalid sha256 parameter");
            close(client_fd);
            return;
        }
    }

    const char *dir = locales_dir();
    if (ensure_dir(dir) != 0) {
        send_json_error(client_fd, 500, "Failed to create locales directory");
        close(client_fd);
        return;
    }
    char dst[512], tmp[528];
    snprintf(dst, sizeof(dst), "%s/%s.json.gz", dir, code);
    snprintf(tmp, sizeof(tmp), "%s.tmp", dst);
    FILE *f = fopen(tmp, "wb");
    int wrote_ok = 0;
    if (f) {
        wrote_ok = (fwrite(bytes, 1, (size_t)body_len, f) == (size_t)body_len);
        if (fclose(f) != 0) wrote_ok = 0;
    }
    if (!wrote_ok) {
        unlink(tmp);
        send_json_error(client_fd, 500, "Failed to write language pack (flash full?)");
        close(client_fd);
        return;
    }

    char sha[65];
    if (ota_file_sha256_hex(tmp, sha) != 0) {
        unlink(tmp);
        send_json_error(client_fd, 500, "Failed to compute language pack checksum");
        close(client_fd);
        return;
    }
    if (expected_sha[0] && strcasecmp(sha, expected_sha) != 0) {
        unlink(tmp);
        send_json_error(client_fd, 400, "Language pack SHA-256 mismatch");
        close(client_fd);
        return;
    }
    if (rename(tmp, dst) != 0) {
        unlink(tmp);
        send_json_error(client_fd, 500, "Failed to save language pack");
        close(client_fd);
        return;
    }
    write_meta(dir, code, keys_hash, sha, body_len);

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", 1);
    cJSON_AddStringToObject(resp, "code", code);
    cJSON_AddNumberToObject(resp, "size", (double)body_len);
    cJSON_AddStringToObject(resp, "sha256", sha);
    if (keys_hash[0]) cJSON_AddStringToObject(resp, "keysHash", keys_hash);
    send_cjson_resp(client_fd, 200, resp);
    cJSON_Delete(resp);
    close(client_fd);
}

static void handle_delete(int client_fd, const char *code) {
    if (strcmp(code, "en") == 0) {
        send_json_error(client_fd, 400, "English is built in");
        close(client_fd);
        return;
    }
    const char *dir = locales_dir();
    char gz[512], meta[512];
    snprintf(gz, sizeof(gz), "%s/%s.json.gz", dir, code);
    snprintf(meta, sizeof(meta), "%s/%s.meta", dir, code);
    unlink(gz);
    unlink(meta);

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", 1);
    cJSON_AddStringToObject(resp, "code", code);
    send_cjson_resp(client_fd, 200, resp);
    cJSON_Delete(resp);
    close(client_fd);
}

int http_api_locales_handle(int client_fd, const char *method, const char *clean_path,
                            const char *query, const char *body, const char *req) {
    if (strcmp(clean_path, "/api/locales") == 0) {
        if (strcmp(method, "HEAD") == 0) {
            static const char hdr[] = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n";
            http_send_all(client_fd, hdr, sizeof(hdr) - 1);
            close(client_fd);
            return 1;
        }
        if (strcmp(method, "GET") == 0) {
            handle_list(client_fd);
            return 1;
        }
        send_json_error(client_fd, 405, "Method not allowed");
        close(client_fd);
        return 1;
    }

    if (strncmp(clean_path, "/api/locales/", 13) != 0) return 0;

    const char *rest = clean_path + 13;
    const char *slash = strchr(rest, '/');
    char code[LOCALES_CODE_MAX + 1];
    if (!slash) {
        if (strlen(rest) > LOCALES_CODE_MAX) {
            send_json_error(client_fd, 400, "Invalid locale code");
            close(client_fd);
            return 1;
        }
        strcpy(code, rest);
        if (!locale_code_is_valid(code)) {
            send_json_error(client_fd, 400, "Invalid locale code");
            close(client_fd);
            return 1;
        }
        if (strcmp(method, "GET") == 0 || strcmp(method, "HEAD") == 0) {
            char path[512];
            snprintf(path, sizeof(path), "%s/%s.json.gz", locales_dir(), code);
            send_locale_file(client_fd, method, path);
            return 1;
        }
        if (strcmp(method, "PUT") == 0) {
            handle_upload(client_fd, code, query, body, req);
            return 1;
        }
        if (strcmp(method, "DELETE") == 0) {
            handle_delete(client_fd, code);
            return 1;
        }
        send_json_error(client_fd, 405, "Method not allowed");
        close(client_fd);
        return 1;
    }

    if (strcmp(slash, "/install") == 0) {
        size_t clen = (size_t)(slash - rest);
        if (clen == 0 || clen > LOCALES_CODE_MAX) {
            send_json_error(client_fd, 400, "Invalid locale code");
            close(client_fd);
            return 1;
        }
        memcpy(code, rest, clen);
        code[clen] = '\0';
        if (!locale_code_is_valid(code)) {
            send_json_error(client_fd, 400, "Invalid locale code");
            close(client_fd);
            return 1;
        }
        if (strcmp(method, "POST") == 0) {
            handle_install(client_fd, code, body);
            return 1;
        }
        send_json_error(client_fd, 405, "Method not allowed");
        close(client_fd);
        return 1;
    }

    return 0;
}
