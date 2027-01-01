#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "config_store.h"
#include "http_api_locales.h"
#include "ota_verify.h"
#include "tweetnacl.h"

/* Minimal stub for host unit test */
int config_store_get_settings(struct hub_settings *out) {
    memset(out, 0, sizeof(*out));
    return 0;
}

static void sign_file(const unsigned char sk[64], const char *in_path, const char *sig_path) {
    FILE *f = fopen(in_path, "rb");
    assert(f);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *msg = malloc((size_t)n);
    assert(msg);
    assert(fread(msg, 1, (size_t)n, f) == (size_t)n);
    fclose(f);

    unsigned char *sm = malloc((size_t)n + 64);
    unsigned long long smlen = 0;
    assert(crypto_sign(sm, &smlen, msg, (unsigned long long)n, sk) == 0);

    FILE *sf = fopen(sig_path, "wb");
    assert(sf);
    for (int i = 0; i < 64; i++) fprintf(sf, "%02x", sm[i]);
    fprintf(sf, "\n");
    fclose(sf);
    free(msg);
    free(sm);
}

/* Match tests/ota_test_pubkey.txt (secret seed = bytes 1..32) */
static void test_release_sk(unsigned char sk[64]) {
    const unsigned char pk[32] = { OTA_EXTRA_PUBKEY };
    for (int i = 0; i < 32; i++) sk[i] = (unsigned char)(i + 1);
    memcpy(sk + 32, pk, 32);
}

static void call_api(const char *method, const char *path, const char *query,
                     const char *body, size_t body_len, int *out_status, char *out_buf, size_t out_sz) {
    int fds[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    char req[512];
    snprintf(req, sizeof(req), "%s %s HTTP/1.1\r\nContent-Length: %zu\r\n\r\n", method, path, body_len);
    int handled = http_api_locales_handle(fds[0], method, path, query, body, req);
    assert(handled == 1);

    size_t total = 0;
    ssize_t r;
    while (total + 1 < out_sz && (r = read(fds[1], out_buf + total, out_sz - 1 - total)) > 0) {
        total += (size_t)r;
    }
    out_buf[total] = '\0';
    close(fds[1]);

    *out_status = 0;
    sscanf(out_buf, "HTTP/1.1 %d", out_status);
}

int main(void) {
    /* 1. Locale code validation */
    assert(locale_code_is_valid("de") == 1);
    assert(locale_code_is_valid("zh-Hant") == 1);
    assert(locale_code_is_valid("pt-BR") == 1);
    assert(locale_code_is_valid("../etc/passwd") == 0);
    assert(locale_code_is_valid("DE") == 0);
    assert(locale_code_is_valid("de/fr") == 0);
    assert(locale_code_is_valid("en-") == 0);
    assert(locale_code_is_valid("a") == 0);

    char loc_dir[] = "/tmp/test_loc_XXXXXX";
    char fetch_dir[] = "/tmp/test_loc_fetch_XXXXXX";
    assert(mkdtemp(loc_dir));
    assert(mkdtemp(fetch_dir));
    setenv("HARMONY_TEST_LOCALES_DIR", loc_dir, 1);
    setenv("HARMONY_TEST_FETCH_DIR", fetch_dir, 1);

    /* Minimal valid gzip stream (29 bytes) */
    const unsigned char sample_gz[] = {
        0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
        0xab, 0x56, 0xca, 0x4f, 0x2d, 0x2e, 0x01, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };

    int st = 0;
    char resp[4096];

    /* 2. Empty list */
    call_api("GET", "/api/locales", "", "", 0, &st, resp, sizeof(resp));
    assert(st == 200);
    assert(strstr(resp, "\"locales\":[]") != NULL);
    call_api("HEAD", "/api/locales", "", "", 0, &st, resp, sizeof(resp));
    assert(st == 200);
    assert(strcmp(strstr(resp, "\r\n\r\n"), "\r\n\r\n") == 0);   /* no body */

    /* 3. Built-in en refused on upload/install/delete */
    call_api("PUT", "/api/locales/en", "", (const char *)sample_gz, sizeof(sample_gz), &st, resp, sizeof(resp));
    assert(st == 400);
    call_api("POST", "/api/locales/en/install", "", "{}", 2, &st, resp, sizeof(resp));
    assert(st == 400);
    call_api("DELETE", "/api/locales/en", "", "", 0, &st, resp, sizeof(resp));
    assert(st == 400);

    /* 4. Reject non-gzip upload, invalid keysHash, and bad sha256 */
    const char *plain = "not gzip at all 1234567890";
    call_api("PUT", "/api/locales/de", "", plain, strlen(plain), &st, resp, sizeof(resp));
    assert(st == 400);
    call_api("PUT", "/api/locales/de", "keysHash=not-hex!", (const char *)sample_gz, sizeof(sample_gz), &st, resp, sizeof(resp));
    assert(st == 400);
    call_api("PUT", "/api/locales/de",
             "sha256=0000000000000000000000000000000000000000000000000000000000000000",
             (const char *)sample_gz, sizeof(sample_gz), &st, resp, sizeof(resp));
    assert(st == 400);

    /* 5. Offline upload with keysHash */
    call_api("PUT", "/api/locales/de", "keysHash=abcdef012345", (const char *)sample_gz, sizeof(sample_gz), &st, resp, sizeof(resp));
    assert(st == 200);
    assert(strstr(resp, "\"code\":\"de\"") != NULL);
    assert(strstr(resp, "\"keysHash\":\"abcdef012345\"") != NULL);

    /* 6. List shows de */
    call_api("GET", "/api/locales", "", "", 0, &st, resp, sizeof(resp));
    assert(st == 200);
    assert(strstr(resp, "\"code\":\"de\"") != NULL);
    assert(strstr(resp, "\"keysHash\":\"abcdef012345\"") != NULL);

    /* 7. GET and HEAD serve gzipped content */
    call_api("GET", "/api/locales/de", "", "", 0, &st, resp, sizeof(resp));
    assert(st == 200);
    assert(strstr(resp, "Content-Encoding: gzip") != NULL);
    call_api("HEAD", "/api/locales/de", "", "", 0, &st, resp, sizeof(resp));
    assert(st == 200);
    assert(strstr(resp, "Content-Encoding: gzip") != NULL);

    /* 8. DELETE removes de and list is empty again */
    call_api("DELETE", "/api/locales/de", "", "", 0, &st, resp, sizeof(resp));
    assert(st == 200);
    call_api("GET", "/api/locales/de", "", "", 0, &st, resp, sizeof(resp));
    assert(st == 404);
    call_api("GET", "/api/locales", "", "", 0, &st, resp, sizeof(resp));
    assert(st == 200);
    assert(strstr(resp, "\"locales\":[]") != NULL);

    /* 9. Signed manifest install (valid, keysHash mismatch, missing locale, tampered file) */
    unsigned char sk[64];
    test_release_sk(sk);

    char loc_sub[512];
    snprintf(loc_sub, sizeof(loc_sub), "%s/locales", fetch_dir);
    assert(mkdir(loc_sub, 0755) == 0);
    char pkg_path[512];
    snprintf(pkg_path, sizeof(pkg_path), "%s/zh-Hant.json.gz", loc_sub);
    FILE *pf = fopen(pkg_path, "wb");
    assert(pf && fwrite(sample_gz, 1, sizeof(sample_gz), pf) == sizeof(sample_gz) && fclose(pf) == 0);

    char sha[65];
    assert(ota_file_sha256_hex(pkg_path, sha) == 0);
    char man_path[512], sig_path[512];
    snprintf(man_path, sizeof(man_path), "%s/manifest.json", fetch_dir);
    snprintf(sig_path, sizeof(sig_path), "%s/manifest.json.sig", fetch_dir);

    FILE *mf = fopen(man_path, "w");
    assert(mf);
    fprintf(mf,
            "{\"version\":\"4.2.0\",\"platform\":\"v4\",\"files\":{"
            "\"locales/zh-Hant.json.gz\":{\"size\":%zu,\"sha256\":\"%s\",\"keysHash\":\"112233445566\"}"
            "}}\n",
            sizeof(sample_gz), sha);
    fclose(mf);
    sign_file(sk, man_path, sig_path);

    /* 9a. Missing locale -> 404 */
    call_api("POST", "/api/locales/ja/install", "", "{}", 2, &st, resp, sizeof(resp));
    assert(st == 404);

    /* 9b. keysHash mismatch -> 409 */
    const char *bad_kh = "{\"expected_keys_hash\":\"deadbeef0000\"}";
    call_api("POST", "/api/locales/zh-Hant/install", "", bad_kh, strlen(bad_kh), &st, resp, sizeof(resp));
    assert(st == 409);

    /* 9c. Valid signed install with matching keysHash -> 200 */
    const char *good_kh = "{\"expected_keys_hash\":\"112233445566\"}";
    call_api("POST", "/api/locales/zh-Hant/install", "", good_kh, strlen(good_kh), &st, resp, sizeof(resp));
    assert(st == 200);
    assert(strstr(resp, "\"code\":\"zh-Hant\"") != NULL);
    assert(strstr(resp, "\"keysHash\":\"112233445566\"") != NULL);

    /* Verify served after signed install */
    call_api("GET", "/api/locales/zh-Hant", "", "", 0, &st, resp, sizeof(resp));
    assert(st == 200);
    assert(strstr(resp, "Content-Encoding: gzip") != NULL);

    /* 9d. Tampered package rejected by SHA-256 -> 502 */
    pf = fopen(pkg_path, "wb");
    assert(pf && fwrite(plain, 1, strlen(plain), pf) == strlen(plain) && fclose(pf) == 0);
    call_api("POST", "/api/locales/zh-Hant/install", "", "{}", 2, &st, resp, sizeof(resp));
    assert(st == 502);

    /* 9e. Tampered manifest signature -> 502 */
    FILE *sf = fopen(sig_path, "w");
    assert(sf);
    for (int i = 0; i < 64; i++) fprintf(sf, "00");
    fprintf(sf, "\n");
    fclose(sf);
    call_api("POST", "/api/locales/zh-Hant/install", "", "{}", 2, &st, resp, sizeof(resp));
    assert(st == 502);

    /* Test cleanup */
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s' '%s'", loc_dir, fetch_dir);
    if (system(cmd) != 0) {}

    printf("PASS test_http_api_locales\n");
    return 0;
}
