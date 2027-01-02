#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <assert.h>
#include <stdbool.h>

#include "remote/remote_i18n.h"
/* included, not linked: the test reads the table itself, as tr_lang() hides an empty cell */
#include "remote/remote_i18n.c"

static void extract_fmt_sig(const char *s, char *out, size_t cap) {
    size_t n = 0;
    for (size_t i = 0; s[i] && n + 4 < cap; i++) {
        if (s[i] != '%') continue;
        if (s[i + 1] == '%') {
            i++;
            continue;
        }
        out[n++] = '%';
        size_t j = i + 1;
        while (s[j] && strchr("-+ #0123456789.lh", s[j])) j++;
        if (s[j]) {
            out[n++] = s[j];
            i = j;
        }
    }
    out[n] = '\0';
}

/* Cells that may equal the English text, per row and language: names, units, loan words.
 * Any other cell equal to English is an untranslated copy. */
#define L_de (1u << REMOTE_LANG_DE)
#define L_fr (1u << REMOTE_LANG_FR)
#define L_nl (1u << REMOTE_LANG_NL)
#define L_es (1u << REMOTE_LANG_ES)
#define L_it (1u << REMOTE_LANG_IT)
static const struct { remote_str_id_t id; unsigned langs; } s_same_as_en[] = {
    { STR_HOME_LAYOUT, L_de | L_it },
    { STR_MENUS, L_fr },
    { STR_NO_HUB, L_it },
    { STR_TAB_ACT, L_fr | L_nl | L_es },
    { STR_TAB_CMD, L_fr | L_es | L_it },
    { STR_CAT_CONFIG, L_fr },
    { STR_CAT_DISPLAY, L_de },
    { STR_CAT_SYSTEM, L_de },
    { STR_CAT_UPDATE, L_de | L_nl },
    { STR_DISPLAY_THEME, L_fr },
    { STR_FONT_NORMAL, L_de | L_fr | L_es },
    { STR_TOUCHSCREEN, L_de | L_nl | L_it },
    { STR_HAPTIC_FEEDBACK, L_de | L_fr },
    { STR_HUB_SILENT, L_de | L_fr | L_nl | L_es | L_it },
    { STR_HELP, L_nl },
    { STR_NO, L_es | L_it },
    { STR_NUMPAD_ENTER, L_de | L_nl },
    { STR_SLEEP_MINUTES, L_fr | L_nl | L_es | L_it },
    { STR_SLEEP_HOURS, L_fr | L_es | L_it },
    { STR_SLEEP_HOURS_MINUTES, L_fr | L_es | L_it },
    { STR_DETAIL_FORMAT_UPDATE, L_de },
    { STR_DETAIL_FORMAT_SYNC, L_de | L_fr | L_nl | L_es | L_it },
    { STR_DETAIL_THEME, L_fr },
    { STR_DETAIL_FORMAT_DS, L_de | L_fr | L_nl | L_es | L_it },
    { STR_DETAIL_NORMAL, L_de | L_fr | L_es },
    { STR_DETAIL_FORMAT_DM, L_de | L_fr | L_nl | L_es | L_it },
    { STR_DETAIL_OPEN, L_nl },
    { STR_ICON_THEME, L_fr },
    { STR_ORIGINAL_MENU, L_fr | L_nl | L_es | L_it },
    { STR_IR_LEARN_DETAILS, L_nl },
    { STR_APPS, L_de | L_fr | L_nl | L_es },
    { STR_HOME_ASSISTANT, L_de | L_fr | L_nl | L_es | L_it },
    { STR_BATTERY_CHG_SHORT, L_fr },
    { STR_BADGE_OK, L_de | L_fr | L_nl | L_es | L_it },
    { STR_VOL_DOWN, L_fr | L_nl | L_es | L_it },
    { STR_VOL_UP, L_fr | L_nl | L_es | L_it },
    { STR_FONT_XXLARGE, L_de | L_fr | L_nl | L_es | L_it },
};

static bool may_equal_en(remote_str_id_t id, remote_lang_t lang) {
    for (size_t i = 0; i < sizeof(s_same_as_en) / sizeof(s_same_as_en[0]); i++)
        if (s_same_as_en[i].id == id) return (s_same_as_en[i].langs & (1u << lang)) != 0;
    return false;
}

/* The letters text_accented() (remote_text.inc) makes in every font. A circumflex, and the dots of ï,
 * can be too wide for the letter: then they need the font asset. */
static bool drawn_accent(unsigned cp) {
    static const char *const drawn = "ÀÁÃÄÈÉËÌÍÑÒÓÕÖÙÚÜÝàáãäèéëìíñòóõöùúüýÿ";
    for (const unsigned char *p = (const unsigned char *)drawn; *p; p += 2)
        if ((unsigned)(((p[0] & 0x1F) << 6) | (p[1] & 0x3F)) == cp) return true;
    return false;
}

int main(void) {
    g_language = REMOTE_LANG_HE;
    assert(remote_lang_is_rtl()); /* embedded-assets build */
    assert(strcmp(tr(STR_HOME_KEY), tr_lang(STR_HOME_KEY, REMOTE_LANG_EN)) != 0);
    assert(strcmp(tr(STR_KEY_HINT_HOME_ACTIVITIES), tr_lang(STR_KEY_HINT_HOME_ACTIVITIES, REMOTE_LANG_EN)) != 0);
    /* The Elite family's names for the same keys are their own strings, translated too */
    assert(strcmp(tr(STR_DEVICES_KEY), tr_lang(STR_DEVICES_KEY, REMOTE_LANG_EN)) != 0);
    assert(strcmp(tr(STR_KEY_HINT_DEVICES_ACTIVITIES), tr_lang(STR_KEY_HINT_DEVICES_ACTIVITIES, REMOTE_LANG_EN)) != 0);
    assert(strcmp(tr_lang(STR_DEVICES_KEY, REMOTE_LANG_EN), "Devices key") == 0);
    assert(strcmp(tr_lang(STR_HOME_KEY, REMOTE_LANG_EN), "Home key") == 0);
    g_language = REMOTE_LANG_EN;
    assert(!remote_lang_is_rtl());

    printf("[*] Running remote i18n tests...\n");

    /* 1. Verify language code mapping */
    assert(strcmp(remote_lang_code(REMOTE_LANG_EN), "en") == 0);
    assert(strcmp(remote_lang_code(REMOTE_LANG_DE), "de") == 0);
    assert(strcmp(remote_lang_code(REMOTE_LANG_FR), "fr") == 0);
    assert(strcmp(remote_lang_code(REMOTE_LANG_NL), "nl") == 0);
    assert(strcmp(remote_lang_code(REMOTE_LANG_ES), "es") == 0);
    assert(strcmp(remote_lang_code(REMOTE_LANG_IT), "it") == 0);

    /* 2. Verify language from code parser */
    assert(remote_lang_from_code("en") == REMOTE_LANG_EN);
    assert(remote_lang_from_code("de") == REMOTE_LANG_DE);
    assert(remote_lang_from_code("DE") == REMOTE_LANG_DE);
    assert(remote_lang_from_code("fr") == REMOTE_LANG_FR);
    assert(remote_lang_from_code("nl") == REMOTE_LANG_NL);
    assert(remote_lang_from_code("es") == REMOTE_LANG_ES);
    assert(remote_lang_from_code("it") == REMOTE_LANG_IT);
    assert(remote_lang_from_code("invalid") == REMOTE_LANG_EN);
    assert(remote_lang_from_code(NULL) == REMOTE_LANG_EN);

    /* 3. Verify cycling through languages */
    g_language = REMOTE_LANG_EN;
    remote_lang_cycle();
    assert(g_language == REMOTE_LANG_DE);
    remote_lang_cycle();
    assert(g_language == REMOTE_LANG_FR);
    remote_lang_cycle();
    assert(g_language == REMOTE_LANG_NL);
    remote_lang_cycle();
    assert(g_language == REMOTE_LANG_ES);
    remote_lang_cycle();
    assert(g_language == REMOTE_LANG_IT);
    remote_lang_cycle();
    assert(g_language == REMOTE_LANG_HE);
    assert(strcmp(tr(STR_ACTIVITIES), "פעילויות") == 0);
    remote_lang_cycle();
    assert(g_language == REMOTE_LANG_EN);

    /* 4. Verify all strings across all languages are non-empty, drawable without the font asset (except HE),
     * match EN printf format specifiers, and are not left copy-pasted from EN. */
    for (int s = 0; s < STR_COUNT; s++) {
        remote_str_id_t id = (remote_str_id_t)s;
        const char *en = tr_lang(id, REMOTE_LANG_EN);
        char en_sig[32];
        extract_fmt_sig(en, en_sig, sizeof(en_sig));

        for (int l = 0; l < REMOTE_LANG_COUNT; l++) {
            remote_lang_t lang = (remote_lang_t)l;
            const char *str = g_remote_strings[s][l];
            if (!str || !str[0]) {
                fprintf(stderr, "[-] Missing text for str_id %d lang %s\n", s, remote_lang_code(lang));
                assert(false);
            }

            for (size_t i = 0; i < strlen(str); i++) {
                unsigned char c = (unsigned char)str[i];
                /* The remote makes some accented letters from the theme's font. The others need the
                 * font asset, which a remote may not have. */
                unsigned char d = (unsigned char)str[i + 1];
                if (lang != REMOTE_LANG_HE && c == 0xC3 && d >= 0x80 && d <= 0xBF && drawn_accent(0xC0 + d - 0x80)) {
                    i++;
                    continue;
                }
                if (lang != REMOTE_LANG_HE && (c < 32 || c > 126)) {
                    fprintf(stderr, "[-] Character the remote may not draw, 0x%02X at pos %zu in lang %s (str_id %d): '%s'\n",
                            c, i, remote_lang_code(lang), s, str);
                    assert(false);
                }
            }

            if (lang != REMOTE_LANG_EN) {
                char lang_sig[32];
                extract_fmt_sig(str, lang_sig, sizeof(lang_sig));
                if (strcmp(en_sig, lang_sig) != 0) {
                    fprintf(stderr, "[-] Format mismatch for str_id %d lang %s: EN='%s' (%s) vs '%s' (%s)\n",
                            s, remote_lang_code(lang), en, en_sig, str, lang_sig);
                    assert(false);
                }
                if (lang != REMOTE_LANG_HE && strcasecmp(str, en) == 0 && !may_equal_en(id, lang)) {
                    fprintf(stderr, "[-] Untranslated string str_id %d lang %s: '%s'\n", s, remote_lang_code(lang), en);
                    assert(false);
                }
            }
        }
    }

    /* 5. Verify basic translations & ON/OFF regression checks */
    assert(strcmp(tr_lang(STR_DETAIL_ON, REMOTE_LANG_EN), "On") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_ON, REMOTE_LANG_DE), "Ein") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_ON, REMOTE_LANG_FR), "Actif") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_ON, REMOTE_LANG_NL), "Aan") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_ON, REMOTE_LANG_ES), "Si") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_ON, REMOTE_LANG_IT), "Sì") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_ON, REMOTE_LANG_HE), "פעיל") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_OFF, REMOTE_LANG_EN), "Off") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_OFF, REMOTE_LANG_DE), "Aus") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_OFF, REMOTE_LANG_FR), "Inactif") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_OFF, REMOTE_LANG_NL), "Uit") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_OFF, REMOTE_LANG_ES), "No") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_OFF, REMOTE_LANG_IT), "No") == 0);
    assert(strcmp(tr_lang(STR_DETAIL_OFF, REMOTE_LANG_HE), "כבוי") == 0);

    g_language = REMOTE_LANG_EN;
    assert(strcmp(tr(STR_ACTIVITIES), "Activities") == 0);
    assert(strcmp(tr(STR_LANGUAGE), "Language") == 0);

    g_language = REMOTE_LANG_DE;
    assert(strcmp(tr(STR_ACTIVITIES), "Aktivitäten") == 0);
    assert(strcmp(tr(STR_LANGUAGE), "Sprache") == 0);

    g_language = REMOTE_LANG_FR;
    assert(strcmp(tr(STR_ACTIVITIES), "Activites") == 0);
    assert(strcmp(tr(STR_LANGUAGE), "Langue") == 0);

    g_language = REMOTE_LANG_NL;
    assert(strcmp(tr(STR_ACTIVITIES), "Activiteiten") == 0);
    assert(strcmp(tr(STR_LANGUAGE), "Taal") == 0);

    g_language = REMOTE_LANG_ES;
    assert(strcmp(tr(STR_ACTIVITIES), "Actividades") == 0);
    assert(strcmp(tr(STR_LANGUAGE), "Idioma") == 0);

    g_language = REMOTE_LANG_IT;
    assert(strcmp(tr(STR_ACTIVITIES), "Attività") == 0);
    assert(strcmp(tr(STR_LANGUAGE), "Lingua") == 0);

    printf("[+] All remote i18n tests passed successfully!\n");
    return 0;
}
