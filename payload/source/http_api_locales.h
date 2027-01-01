#ifndef HTTP_API_LOCALES_H
#define HTTP_API_LOCALES_H

#ifdef __cplusplus
extern "C" {
#endif

/* Installed on-demand web UI language packs (<code>.json.gz + <code>.meta). */
#define HARMONY_LOCALES_DIR "/data/harmony/locales"
#define HARMONY_LOCALE_MAX_BYTES (256 * 1024)

/* Returns 1 if code is a valid BCP 47 locale tag filename (`[a-z]{2}(-[A-Za-z0-9]+)*`, <= 16 chars). */
int locale_code_is_valid(const char *code);

/* Handles /api/locales, /api/locales/<code>, and /api/locales/<code>/install.
 * Returns 1 if handled (and closes client_fd), 0 otherwise. */
int http_api_locales_handle(int client_fd, const char *method, const char *clean_path,
                            const char *query, const char *body, const char *req);

#ifdef __cplusplus
}
#endif

#endif /* HTTP_API_LOCALES_H */
