/*
 * test_remote_activity_pages.c - Settings > Preferences > Activity Pages: the activity list as a
 * Watch and a Music page, or as the pages the user named (RF_MSG_ACT_PAGE). Which activities are music
 * comes from the Hub (RF_ACT_FLAG_MUSIC), sent
 * here as the frames of a config push; the pages are driven with touches and navigation keys.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "remote_test_icon.h"

#include "remote/remote_state.h"
#include "remote/remote_config.h"
#include "remote/remote_fb.h"
#include "remote/remote_i18n.h"
#include "remote/remote_rf.h"
#include "remote/remote_rf_sync.h"
#include "remote/remote_transition.h"
#include "remote/remote_ui.h"
#include "remote/remote_ui_scroll.h"

void handle_screen_touch_tap(int x, int y);
void handle_navigation_key(int code, int value);

bool __wrap_fb_can_animate(void) { return true; }
bool __wrap_fb_present(const uint16_t *frame, bool pace) { (void)frame; (void)pace; return true; }

/* The clock, held at a time of the test's own while s_held_ms is set */
static uint64_t s_held_ms;
uint64_t __real_get_monotonic_ms(void);
uint64_t __wrap_get_monotonic_ms(void) { return s_held_ms ? s_held_ms : __real_get_monotonic_ms(); }

static bool s_app; /* an app of a remote plugin is in front */
bool __wrap_remote_plugin_app_foreground(void) { return s_app; }

static int s_failures, s_checks;
#define CHECK(cond, ...) do { s_checks++; if (!(cond)) { printf("  [FAIL] line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); s_failures++; } } while (0)

enum { TAB_UP = 78, TAB_DOWN = 74, TAB_PREV = 149, TAB_NEXT = 203, TAB_OK = 148, TAB_BACK = 158, TAB_ACTIVITIES = 364 };
enum { PAGE_ACTIVITY = 6 }; /* the row of Settings > Preferences */

static uint8_t s_seq;
static void hub(uint8_t type, const uint8_t *p, size_t len) {
    rf_frame_t f;
    rf_build_frame(&f, 1, type, s_seq++ & 0x0F, 0, p, len);
    handle_hub_frame_remote(&f);
}

typedef struct { const char *id, *name; uint8_t flags; } act_t;

typedef struct { const char *name; uint32_t activities; } page_t;
static const page_t *s_pages; /* the pages of the next push */
static int s_page_count;

/* A config push with these activities */
static void push(const act_t *a, int n) {
    uint8_t p[25] = {0};
    p[1] = 7;
    hub(RF_MSG_CONFIG_END, p, 25);
    for (int i = 0; i < n; i++) {
        uint8_t c[25] = {0};
        c[0] = (uint8_t)i;
        c[1] = (uint8_t)n;
        c[2] = 1;
        strncpy((char *)&c[3], a[i].id, 3);
        strncpy((char *)&c[6], a[i].name, 17);
        hub(RF_MSG_ACTIVITY_LIST_CHUNK, c, 25);
    }
    for (int i = 0; i < s_page_count; i++) {
        uint8_t c[25] = { (uint8_t)i, (uint8_t)s_page_count };
        for (int b = 0; b < 4; b++) c[2 + b] = (uint8_t)(s_pages[i].activities >> (8 * b));
        strncpy((char *)&c[6], s_pages[i].name, 19);
        hub(RF_MSG_ACT_PAGE, c, 25);
    }
    for (int i = 0; i < n; i++) {
        uint8_t c[25] = {0};
        if (!a[i].flags) continue;
        strncpy((char *)c, a[i].id, 11);
        c[12] = a[i].flags;
        hub(RF_MSG_ACT_FLAGS, c, 13);
    }
    p[0] = 1;
    hub(RF_MSG_CONFIG_END, p, 25);
}

static void touch(int x1, int y1, int x2, int y2) {
    g_touch_down_x = x1;
    g_touch_down_y = y1;
    g_touch_down_ms = get_monotonic_ms();
    handle_screen_touch_tap(x2, y2);
}
static void swipe_left(void) { touch(200, 150, 60, 150); }
static void swipe_right(void) { touch(60, 150, 200, 150); }
static void swipe_up(void) { touch(120, 250, 120, 100); }
static void swipe_down(void) { touch(120, 100, 120, 250); }

static void key(int code) { handle_navigation_key(code, 1); }
static void activities_key(void) {
    handle_navigation_key(TAB_ACTIVITIES, 1);
    handle_navigation_key(TAB_ACTIVITIES, 0);
}

static void running(const char *id) { snprintf(g_active_activity_id, sizeof(g_active_activity_id), "%s", id); }

static const char *title(void) { const char *t = ui_page_title(); return t ? t : "(none)"; }

/* The names a finger finds from top to bottom of the shown screen, in the columns of the layout */
static const char *tapped(void) {
    static char out[400];
    int last = -1;
    out[0] = '\0';
    for (int y = UI_CONTENT_Y; y < 316; y++)
        for (int x = 20; x < FB_WIDTH; x += 120) {
            int i = home_activity_at(x, y);
            if (i < 0 || i == last || strstr(out, g_activities[i].id)) continue;
            last = i;
            snprintf(out + strlen(out), sizeof(out) - strlen(out), "%s%s", out[0] ? " " : "", g_activities[i].id);
        }
    return out;
}

static void home(int idx) { g_current_view = VIEW_ACTIVITIES; g_selected_activity = idx; }

static const char *selected(void) { return g_activities[g_selected_activity].id; }

static const char *order(void) {
    static char out[200];
    out[0] = '\0';
    for (int i = 0; i < g_activity_count; i++)
        snprintf(out + strlen(out), sizeof(out) - strlen(out), "%s%s", i ? " " : "", g_activities[i].id);
    return out;
}

/* The page beside the shown one looks, below the status bar, as it does once it is open */
static void preview_matches(ui_view_t page, const char *what) {
    static uint16_t before[FB_WIDTH * FB_HEIGHT];
    static uint16_t here[FB_WIDTH * FB_HEIGHT];
    int sel = g_selected_activity;
    ui_view_t view = g_current_view;
    render_frame();
    memcpy(here, g_backbuffer, sizeof(here));
    render_adjacent_page(page);
    memcpy(before, g_backbuffer, sizeof(before));
    CHECK(g_selected_activity == sel && g_current_view == view, "%s: drawing the neighbour moved the selection", what);
    home_open_page(page);
    CHECK(ui_current_page() == page, "%s: the page did not open", what);
    render_frame();
    /* the Original footer is no part of a sliding page */
    int from = 36 * FB_WIDTH, to = (g_theme.footer_navigation ? STOCK_FOOTER_Y : FB_HEIGHT) * FB_WIDTH, n = 0;
    for (int i = from; i < to; i++) n += before[i] != g_backbuffer[i];
    CHECK(n == 0, "%s: %d pixels jump when the page lands", what, n);
    CHECK(memcmp(here + from, g_backbuffer + from, sizeof(here) - from * sizeof(*here)) != 0,
          "%s: both pages show the same rows", what);
}

/* The whole of the list below the status bar, as it is drawn */
static void draw(uint16_t *out) {
    render_frame();
    memcpy(out, g_backbuffer + 36 * FB_WIDTH, (FB_HEIGHT - 36) * FB_WIDTH * sizeof(*out));
}

/* A page of `all` looks as a list of only its own activities does, from its `at`th one */
static void looks_alone(const act_t *all, int n, bool music, int at, const char *what) {
    static uint16_t page[FB_WIDTH * FB_HEIGHT], alone[FB_WIDTH * FB_HEIGHT];
    act_t own[MAX_ACTIVITIES];
    int count = 0, first = 0;
    for (int i = 0; i < n; i++) {
        if (((all[i].flags & RF_ACT_FLAG_MUSIC) != 0) == music) own[count++] = all[i];
        else if (music) first++;
    }
    push(all, n);
    home(first + at);
    list_scroll_cancel();
    list_scroll_to(at * 40);
    draw(page);
    push(own, count);
    CHECK(!home_has_pages() && activity_list_count() == count, "%s: the list to compare with", what);
    home(at);
    list_scroll_cancel();
    list_scroll_to(at * 40);
    draw(alone);
    CHECK(memcmp(page, alone, (FB_HEIGHT - 36) * FB_WIDTH * sizeof(*page)) == 0, "%s: it draws something else than its own activities", what);
    push(all, n);
}

#define BIT(id) (1u << ((id) - 1)) /* the place of an activity in the pushes below: its id, from 1 */

/* Four pages, and an activity that runs with a number pad and favorites: nine pages, which a finger
 * drags as it does fewer */
static void nine_pages(const act_t *all, int n, const page_t *four) {
    ui_view_t pages[TOP_NAV_MAX];
    header_layout_t hl;
    act_t with[MAX_ACTIVITIES];
    memcpy(with, all, (size_t)n * sizeof(*all));
    with[3].flags |= RF_ACT_FLAG_FAVORITES_ENABLED;
    s_pages = four;
    s_page_count = 4;
    push(with, n);
    bool numpad = g_numpad_enabled;
    g_numpad_enabled = true;
    running("4");
    memset(&g_rf_buttons[0], 0, sizeof(g_rf_buttons[0]));
    g_rf_buttons[0].context_type = RF_CTYPE_FAVORITE;
    snprintf(g_rf_buttons[0].context_id, sizeof(g_rf_buttons[0].context_id), "4");
    g_rf_button_count = 1;
    home(0);
    int count = ui_top_nav_pages(pages, TOP_NAV_MAX, NULL);
    CHECK(count == 9 && pages[7] == VIEW_DEVICE_BROWSER && pages[8] == VIEW_SETTINGS, "nine pages (%d)", count);
    header_layout(&hl);
    CHECK(page_dots_x(&hl, count) > 0, "which all have their dot");
    g_touch_is_down = true;
    g_settings_subview = SETTINGS_VIEW_CATEGORIES;
    for (int i = 0; i < count; i++) {
        if (home_page_index(pages[i]) >= 0) home(home_page_index(pages[i]));
        else g_current_view = pages[i];
        transition_reset();
        transition_prepare(screen_place());
        CHECK(transition_drag(-20) == (i < count - 1), "page %d dragged to the next one", i);
        CHECK(transition_drag(20) == (i > 0), "page %d dragged to the one before", i);
        transition_drag(0);
    }
    g_touch_is_down = false;
    transition_reset();

    home(3);
    g_rf_activities[3].swipe_order = 0x21; /* number pad, commands, favourites */
    CHECK(ui_go_forward() && ui_current_page() == VIEW_NUMPAD, "the last list page advances to the first custom page");
    CHECK(ui_go_back() && ui_current_page() == VIEW_PAGE_4, "the first custom page returns to the last list page");
    home(0);
    CHECK(ui_go_forward() && ui_current_page() == VIEW_PAGE_2, "a custom order keeps the intermediate list pages");
    g_rf_activities[3].swipe_order = 0;
    home(3);
    screen_place_t last = screen_place();
    g_current_view = VIEW_APP;
    screen_place_t app = screen_place();
    g_current_view = VIEW_DEVICES;
    screen_place_t commands = screen_place();
    CHECK(transition_between(last, app) == TRANSITION_PUSH && transition_between(app, last) == TRANSITION_POP &&
          transition_between(app, commands) == TRANSITION_PUSH, "an app's page slides in between the fourth page and the commands");
    g_numpad_enabled = numpad;
    g_rf_button_count = 0;
    running("-1");
}

/* As many activities as a push can have, six on each of four pages */
static void many_activities(void) {
    static char ids[24][4], names[24][8];
    act_t all[24];
    page_t pages[4] = { { "A", 0 }, { "B", 0 }, { "C", 0 }, { "D", 0 } };
    for (int i = 0; i < 24; i++) {
        snprintf(ids[i], sizeof(ids[i]), "%d", i + 1);
        snprintf(names[i], sizeof(names[i]), "Act %d", i + 1);
        all[i] = (act_t){ ids[i], names[i], 0 };
        pages[i % 4].activities |= 1u << i;
    }
    s_pages = pages;
    s_page_count = 4;
    push(all, 24);
    CHECK(strcmp(order(), "1 5 9 13 17 21 2 6 10 14 18 22 3 7 11 15 19 23 4 8 12 16 20 24") == 0, "each of 24 activities is on its page (%s)", order());
    g_theme.footer_navigation = true;
    home(0);
    for (int p = 1; p < 4; p++) {
        list_scroll_to(1000);
        swipe_left();
        CHECK(home_page_index(ui_current_page()) == p && list_scroll_offset() == 0 && atoi(tapped()) == p + 1,
              "a scrolled page %d leaves page %d at its top (%s)", p, p + 1, tapped());
    }
    g_theme.footer_navigation = false;
    list_scroll_cancel();
}

/* The pages the user named, in place of Watch and Music */
static void named_pages(const act_t *all, int n) {
    static const page_t three[] = {
        { "TV", BIT(4) | BIT(6) | BIT(7) }, { "Theater", BIT(1) | BIT(3) | BIT(8) }, { "Music", BIT(2) | BIT(5) | BIT(9) },
    };
    s_pages = three;
    s_page_count = 3;
    running("-1");
    push(all, n);
    CHECK(strcmp(order(), "4 6 7 1 3 8 2 5 9") == 0, "the activities follow the pages, in the Hub's order on each (%s)", order());

    ui_view_t pages[TOP_NAV_MAX];
    int cur = -1;
    home(0);
    int count = ui_top_nav_pages(pages, TOP_NAV_MAX, &cur);
    CHECK(count == 5 && cur == 0 && pages[0] == VIEW_ACTIVITIES && pages[1] == VIEW_PAGE_2 && pages[2] == VIEW_PAGE_3 &&
          pages[3] == VIEW_DEVICE_BROWSER, "five dots (%d, %d)", count, cur);
    static const char *const want[][2] = { { "TV", "4 6 7" }, { "Theater", "1 3 8" }, { "Music", "2 5 9" } };
    for (int i = 0; i < 3; i++) {
        ui_top_nav_pages(NULL, 0, &cur);
        CHECK(cur == i && strcmp(title(), want[i][0]) == 0 && strcmp(tapped(), want[i][1]) == 0 && activity_list_count() == 3,
              "page %d is %s with %s (%s with %s, dot %d)", i, want[i][0], want[i][1], title(), tapped(), cur);
        swipe_left();
    }
    CHECK(g_current_view == VIEW_DEVICE_BROWSER, "after the last page the devices");
    for (int i = 2; i >= 0; i--) {
        swipe_right();
        CHECK(strcmp(title(), want[i][0]) == 0, "and back through %s (%s)", want[i][0], title());
    }
    swipe_right();
    CHECK(ui_current_page() == VIEW_ACTIVITIES, "the first page is the first");
    home(6);
    CHECK(ui_go_back() && ui_current_page() == VIEW_PAGE_2 && ui_go_back() && ui_current_page() == VIEW_ACTIVITIES && !ui_go_back(),
          "Back goes one page at a time and stops on the first");

    home(0); preview_matches(VIEW_PAGE_2, "TV to Theater");
    preview_matches(VIEW_PAGE_3, "Theater to Music");
    home(0);
    screen_place_t tv = screen_place();
    home(3);
    screen_place_t theater = screen_place();
    home(6);
    screen_place_t music = screen_place();
    CHECK(transition_between(tv, theater) == TRANSITION_PUSH && transition_between(theater, music) == TRANSITION_PUSH &&
          transition_between(music, theater) == TRANSITION_POP, "the pages slide in the order of the dots");

    running("3");
    g_current_view = VIEW_SETTINGS;
    activities_key();
    CHECK(strcmp(title(), "Theater") == 0 && strcmp(selected(), "3") == 0, "the Activities key opens the page of what runs (%s, %s)", title(), selected());
    running("-1");

    g_physical_nav_enabled = true;
    g_touch_enabled = false;
    home(6);
    key(TAB_PREV);
    CHECK(strcmp(title(), "Theater") == 0, "Prev Tab from the third page is the second (%s)", title());
    key(TAB_NEXT);
    CHECK(strcmp(title(), "Music") == 0, "and Next Tab the third again (%s)", title());
    key(TAB_NEXT);
    key(TAB_PREV);
    CHECK(strcmp(title(), "Music") == 0, "Prev Tab from the devices is the last page (%s)", title());
    g_physical_nav_enabled = false;
    g_touch_enabled = true;

    /* each page scrolls on its own in the continuous home */
    g_theme.footer_navigation = true;
    for (int i = 0; i < 2; i++) {
        g_home_layout = i ? HOME_LAYOUT_GRID : HOME_LAYOUT_LIST;
        home(3);
        list_scroll_to(0);
        CHECK(strcmp(tapped(), "1 3 8") == 0, "continuous, the second page (%s)", tapped());
        home(6);
        CHECK(strcmp(tapped(), "2 5 9") == 0, "continuous, the third page (%s)", tapped());
    }
    g_home_layout = HOME_LAYOUT_LIST;
    g_theme.footer_navigation = false;

    g_rf_activity_count = g_activity_count = g_rf_act_page_count = 0;
    load_rf_config();
    home(3);
    CHECK(strcmp(order(), "4 6 7 1 3 8 2 5 9") == 0 && strcmp(title(), "Theater") == 0, "the pages come back after a restart (%s, %s)", order(), title());

    /* a page whose activities did not arrive is left out, with its dot */
    static const page_t gap[] = { { "TV", BIT(1) | BIT(2) | BIT(3) | BIT(4) }, { "Gone", 1u << 23 }, { "Rest", 0x1F0 } };
    s_pages = gap;
    push(all, n);
    home(4);
    CHECK(home_page_count() == 2 && strcmp(title(), "Rest") == 0 && ui_top_nav_pages(NULL, 0, NULL) == 4, "a page without an activity is left out (%d, %s)", home_page_count(), title());

    /* the most pages the bar can have still has its dots */
    static const page_t four[] = { { "A", BIT(1) }, { "B", BIT(2) }, { "C", BIT(3) }, { "D", 0x1F8 } };
    s_pages = four;
    s_page_count = 4;
    push(all, n);
    home(3);
    CHECK(ui_current_page() == VIEW_PAGE_4 && activity_list_count() == 6 && strcmp(title(), "D") == 0, "four pages (%s)", title());

    nine_pages(all, n, four);
    many_activities();
    s_pages = four;
    s_page_count = 4;

    /* a name with control characters is drawn without them */
    static const page_t dirty[] = { { "Big\nRoom\x7f", BIT(1) }, { "B", 0x1FE } };
    s_pages = dirty;
    s_page_count = 2;
    push(all, n);
    home(0);
    CHECK(strcmp(title(), "Big Room ") == 0, "its title has spaces for them (%s)", title());

    /* one page for everything is the one list */
    static const page_t one[] = { { "All", 0x1FF } };
    s_pages = one;
    s_page_count = 1;
    push(all, n);
    CHECK(!home_has_pages() && strcmp(title(), "Activities") == 0 && strcmp(order(), "1 2 3 4 5 6 7 8 9") == 0, "one page: one list (%s)", order());

    /* the setting off: the one list, whatever the Hub sends */
    s_pages = three;
    s_page_count = 3;
    g_activity_pages = false;
    push(all, n);
    CHECK(!home_has_pages() && strcmp(order(), "1 2 3 4 5 6 7 8 9") == 0, "Activity Pages off: one list (%s)", order());
    g_activity_pages = true;

    /* a push without names brings Watch and Music back */
    s_page_count = 0;
    push(all, n);
    home(0);
    CHECK(home_page_count() == 2 && strcmp(title(), "Watch") == 0 && strcmp(order(), "1 3 4 6 7 8 2 5 9") == 0, "no names: Watch and Music (%s, %s)", title(), order());
    g_language = 1;
    CHECK(strcmp(title(), "Ansehen") == 0, "in the language chosen since (%s)", title());
    g_language = 0;
}

/* The list, the grid and the carousel of a remote with navigation keys, where 1, 3 and 6 are hidden: the
 * keys go round the other three, OK starts the one shown as selected, also while a hidden one runs */
static void keys_skip_hidden(void) {
    static const act_t some[] = {
        { "1", "Watch TV", RF_ACT_FLAG_HIDDEN }, { "2", "Vinyl", 0 }, { "3", "Films", RF_ACT_FLAG_HIDDEN },
        { "4", "Cast", 0 }, { "5", "Streamer", 0 }, { "6", "Games", RF_ACT_FLAG_HIDDEN },
    };
    const bool physical = g_physical_nav_enabled, per_activity = g_nav_keys_per_activity;
    const int layout = g_home_layout;
    g_physical_nav_enabled = true;
    g_nav_keys_per_activity = false;
    for (g_home_layout = HOME_LAYOUT_LIST; g_home_layout <= HOME_LAYOUT_CAROUSEL; g_home_layout++) {
        for (int runs = 0; runs < 2; runs++) {
            const char *name = home_layout_name();
            running("-1");
            push(some, 6);
            running(runs ? "3" : "-1");
            home(0);
            home_select_running();
            CHECK(strcmp(selected(), "2") == 0, "%s, runs %d: opens on %s", name, runs, selected());
            char seen[32] = "";
            for (int i = 0; i < 4; i++) {
                key(TAB_DOWN);
                snprintf(seen + strlen(seen), sizeof(seen) - strlen(seen), "%s ", selected());
            }
            key(TAB_UP);
            key(TAB_UP);
            CHECK(strcmp(seen, "4 5 2 4 ") == 0 && strcmp(selected(), "5") == 0,
                  "%s, runs %d: the keys select %sthen %s", name, runs, seen, selected());
            render_frame();
            for (int i = 0; i < 2 && !g_is_switching_activity; i++) key(TAB_OK); /* the second confirms */
            CHECK(g_is_switching_activity && strcmp(g_switching_target_id, "5") == 0,
                  "%s, runs %d: OK starts %s", name, runs, g_switching_target_id);
            g_is_switching_activity = false;
        }
    }
    running("-1");
    g_home_layout = layout;
    g_physical_nav_enabled = physical;
    g_nav_keys_per_activity = per_activity;
}

int main(void) {
    int p[2];
    if (pipe(p) != 0) { perror("pipe"); return 1; }
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    fcntl(p[1], F_SETFL, O_NONBLOCK);
    g_rf_fd = p[1];
    g_remote_slot = 1;
    g_pairing_state = 2;
    g_rf_link_connected = true;
    g_screen_on = true;
    g_touch_enabled = true;
    g_cap_buttons_enabled = true;
    g_key_hint_pending = false;
    g_confirm_activity = true;

    /* Watch and music mixed, as they were made: 1 3 4 6 7 8 watch, 2 5 9 music */
    static const act_t mixed[] = {
        { "1", "Watch TV", 0 }, { "2", "Vinyl", RF_ACT_FLAG_MUSIC }, { "3", "Films", RF_ACT_FLAG_NUMPAD_DISABLED },
        { "4", "Cast", 0 }, { "5", "Streamer", RF_ACT_FLAG_MUSIC | RF_ACT_FLAG_NUMPAD_DISABLED }, { "6", "Games", 0 },
        { "7", "Disc", 0 }, { "8", "Box", 0 }, { "9", "Radio", RF_ACT_FLAG_MUSIC },
    };
    const int n = sizeof(mixed) / sizeof(mixed[0]);
    running("-1");
    push(mixed, n);

    /* Off, as it is until someone turns it on: one list in the Hub's order */
    CHECK(!g_activity_pages, "Activity Pages starts off");
    CHECK(strcmp(order(), "1 2 3 4 5 6 7 8 9") == 0, "off: the Hub's order (%s)", order());
    home(0);
    CHECK(!home_has_pages() && activity_list_count() == n && strcmp(title(), "Activities") == 0,
          "off: one list of %d titled %s", activity_list_count(), title());
    swipe_left();
    CHECK(g_current_view == VIEW_DEVICE_BROWSER, "off: a swipe from the list goes to the devices");

    /* The Settings row turns it on, and the choice survives a restart */
    g_current_view = VIEW_SETTINGS;
    g_settings_subview = SETTINGS_VIEW_ACTIVITIES;
    CHECK(get_settings_sub_count() == PAGE_ACTIVITY + 1, "Preferences has its row");
    g_selected_activity = 4;
    execute_settings_action(PAGE_ACTIVITY);
    CHECK(g_activity_pages && g_selected_activity == 0, "the row turns it on");
    snprintf(g_app_page, sizeof(g_app_page), "weather");
    save_settings_conf();
    g_activity_pages = false;
    g_app_page[0] = '\0';
    load_settings_conf();
    CHECK(g_activity_pages, "the choice is read back from the settings file");
    CHECK(strcmp(g_app_page, "weather") == 0, "and so is the app that is a page (%s)", g_app_page);
    g_app_page[0] = '\0';
    save_settings_conf();
    load_settings_conf();
    CHECK(g_app_page[0] == '\0', "and that there is none (%s)", g_app_page);
    g_touch_enabled = g_cap_buttons_enabled = true;
    g_key_hint_pending = false;

    CHECK(strcmp(order(), "1 3 4 6 7 8 2 5 9") == 0, "on: music last, each kind in the Hub's order (%s)", order());
    home(0);
    CHECK(home_has_pages() && activity_list_count() == 6 && strcmp(title(), "Watch") == 0, "the Watch page has 6 (%d)", activity_list_count());
    CHECK(strcmp(tapped(), "1 3 4 6 7") == 0, "the first screen of Watch (%s)", tapped());
    swipe_up();
    CHECK(strcmp(tapped(), "8") == 0, "the second screen of Watch ends with its last activity, no music (%s)", tapped());
    swipe_up();
    CHECK(ui_current_page() == VIEW_ACTIVITIES && strcmp(selected(), "8") == 0, "up at the end stays on Watch");
    swipe_down();
    CHECK(strcmp(tapped(), "1 3 4 6 7") == 0, "down goes back to the first screen (%s)", tapped());

    /* Nothing runs: Watch, Music, the devices, and the same way back */
    ui_view_t pages[TOP_NAV_MAX];
    int cur = -1, count = ui_top_nav_pages(pages, TOP_NAV_MAX, &cur);
    CHECK(count == 4 && cur == 0 && pages[0] == VIEW_ACTIVITIES && pages[1] == VIEW_PAGE_2 &&
          pages[2] == VIEW_DEVICE_BROWSER && pages[3] == VIEW_SETTINGS, "four dots, the first filled (%d, %d)", count, cur);
    swipe_right();
    CHECK(ui_current_page() == VIEW_ACTIVITIES, "a swipe back on Watch stays: it is the first page");
    swipe_left();
    ui_top_nav_pages(NULL, 0, &cur);
    CHECK(ui_current_page() == VIEW_PAGE_2 && cur == 1 && strcmp(title(), "Music") == 0, "one swipe opens Music (%s, dot %d)", title(), cur);
    CHECK(g_current_view == VIEW_ACTIVITIES, "Music is the activity list to everything else");
    CHECK(strcmp(tapped(), "2 5 9") == 0 && activity_list_count() == 3, "Music holds the music (%s)", tapped());
    swipe_left();
    CHECK(g_current_view == VIEW_DEVICE_BROWSER, "the next swipe goes to the devices");
    swipe_right();
    CHECK(ui_current_page() == VIEW_PAGE_2, "back from the devices is Music, the page before them");
    swipe_right();
    CHECK(ui_current_page() == VIEW_ACTIVITIES, "and back again Watch");

    /* An activity runs: its commands come after Music, whatever its kind */
    running("3");
    home(0);
    swipe_left();
    CHECK(ui_current_page() == VIEW_PAGE_2, "with an activity running the swipe still goes to Music first");
    swipe_left();
    CHECK(g_current_view == VIEW_DEVICES, "then to the running activity's commands");
    swipe_right();
    CHECK(ui_current_page() == VIEW_PAGE_2, "back from the commands is Music");
    CHECK(ui_go_back() && ui_current_page() == VIEW_ACTIVITIES && !ui_go_back(), "Back goes on to Watch and stops there");

    /* The Activities key opens the page of what runs */
    g_current_view = VIEW_SETTINGS;
    g_selected_activity = 0;
    running("5");
    activities_key();
    CHECK(ui_current_page() == VIEW_PAGE_2 && strcmp(selected(), "5") == 0, "music runs: the Activities key opens Music (%s)", selected());
    running("8");
    activities_key();
    CHECK(ui_current_page() == VIEW_ACTIVITIES && strcmp(selected(), "8") == 0 && strcmp(tapped(), "8") == 0,
          "a film runs: the key opens Watch, on the screen that has it (%s)", tapped());
    running("-1");
    home(6);
    activities_key();
    CHECK(ui_current_page() == VIEW_ACTIVITIES, "nothing runs: the key opens Watch");

    /* A tap starts what it hits, and a question left on one page is not answered on the other */
    int x, y, w, h;
    home(6);
    activity_slot_rect(1, &x, &y, &w, &h);
    touch(x + w / 2, y + h / 2, x + w / 2, y + h / 2);
    CHECK(g_confirm_pending_idx >= 0 && strcmp(g_activities[g_confirm_pending_idx].id, "5") == 0, "the second row of Music asks for its own activity");
    swipe_right();
    CHECK(ui_current_page() == VIEW_ACTIVITIES && g_confirm_pending_idx == -1, "leaving the page drops its question");
    touch(x + w / 2, y + h / 2, x + w / 2, y + h / 2);
    CHECK(g_confirm_pending_idx >= 0 && strcmp(g_activities[g_confirm_pending_idx].id, "3") == 0, "the same spot on Watch is Watch's second row");
    swipe_left();
    CHECK(ui_current_page() == VIEW_PAGE_2 && g_confirm_pending_idx == -1, "the other way too");
    activity_slot_rect(3, &x, &y, &w, &h);
    touch(x + w / 2, y + h / 2, x + w / 2, y + h / 2);
    CHECK(g_confirm_pending_idx == -1, "the empty place under the last music row is no activity");

    /* A push while Music is up keeps the page and the activity */
    home(7);
    push(mixed, n);
    CHECK(ui_current_page() == VIEW_PAGE_2 && strcmp(selected(), "5") == 0, "a config push keeps the selection (%s)", selected());

    /* Most used first sorts inside each page */
    g_activity_order = ACTIVITY_ORDER_MOST_USED;
    for (int i = 0; i < 5; i++) record_activity_start("9");
    for (int i = 0; i < 3; i++) record_activity_start("8");
    record_activity_start("4");
    CHECK(strcmp(order(), "8 4 1 3 6 7 9 2 5") == 0, "most used first, music still last (%s)", order());
    g_activity_order = ACTIVITY_ORDER_YOURS;
    build_activity_list();

    /* Dragging and landing: the neighbour is offered, and lands without a jump */
    g_touch_is_down = true;
    home(0);
    transition_reset();
    transition_prepare(screen_place());
    CHECK(transition_drag(-20), "Watch can be dragged to Music");
    CHECK(!transition_drag(20), "there is nothing left of Watch");
    transition_drag(0);
    screen_place_t watch = screen_place();
    home(6);
    screen_place_t music = screen_place();
    transition_reset();
    transition_prepare(music);
    CHECK(transition_drag(20) && transition_drag(-20), "Music can be dragged both ways");
    transition_drag(0);
    g_touch_down_x = 200; g_touch_down_y = 150; g_touch_cur_x = 140; g_touch_cur_y = 150; g_touch_is_down = true;
    s_app = true;
    CHECK(!transition_track_swipe(false), "a finger on an app moves no page of the remote");
    s_app = false;
    CHECK(transition_track_swipe(false), "without an app the same finger does");
    g_touch_is_down = false;
    transition_drag(0);
    transition_reset();
    transition_prepare(music);
    g_touch_is_down = false;
    g_current_view = VIEW_DEVICES;
    screen_place_t commands = screen_place();
    CHECK(transition_between(watch, music) == TRANSITION_PUSH && transition_between(music, watch) == TRANSITION_POP &&
          transition_between(music, commands) == TRANSITION_PUSH && transition_between(commands, music) == TRANSITION_POP,
          "the pages slide in the order of the dots");
    transition_reset();

    running("-1");
    home(0); preview_matches(VIEW_PAGE_2, "list, Watch to Music");
    preview_matches(VIEW_ACTIVITIES, "list, Music to Watch");
    running("8");
    home(6); preview_matches(VIEW_ACTIVITIES, "list, Music to a Watch page running on its second screen");
    running("-1");
    g_home_layout = HOME_LAYOUT_GRID;
    home(0); preview_matches(VIEW_PAGE_2, "grid, Watch to Music");
    CHECK(strcmp(tapped(), "2 5 9") == 0, "the grid of Music (%s)", tapped());
    home(0);
    CHECK(strcmp(tapped(), "1 3 4 6 7 8") == 0 , "the grid of Watch (%s)", tapped());

    /* Original's continuous home, list and grid */
    g_theme.footer_navigation = true;
    static const int layouts[] = { HOME_LAYOUT_LIST, HOME_LAYOUT_GRID };
    for (int i = 0; i < 2; i++) {
        g_home_layout = layouts[i];
        home(0);
        list_scroll_to(0);
        CHECK(home_scrolls_continuously() && strncmp(tapped(), "1 3 4", 5) == 0 && !strstr(tapped(), "2"), "continuous Watch (%s)", tapped());
        preview_matches(VIEW_PAGE_2, i ? "continuous grid" : "continuous list");
        CHECK(strcmp(tapped(), "2 5 9") == 0, "continuous Music (%s)", tapped());
        swipe_right();
        CHECK(ui_current_page() == VIEW_ACTIVITIES, "back to Watch");
        list_scroll_to(1000);
        CHECK(strstr(tapped(), "8") && !strstr(tapped(), "9"), "Watch scrolls to its own end (%s)", tapped());
        swipe_left();
        CHECK(ui_current_page() == VIEW_PAGE_2 && strcmp(tapped(), "2 5 9") == 0, "Music opens at its top (%s)", tapped());
        swipe_left();
        CHECK(ui_current_page() == VIEW_PAGE_2, "nothing runs: Music is the last page of this theme");
    }
    g_home_layout = HOME_LAYOUT_LIST;
    running("5");
    home(7);
    list_scroll_to(0);
    g_confirm_pending_idx = -1;
    touch(35, UI_CONTENT_Y + STOCK_ROW_PITCH + 36, 35, UI_CONTENT_Y + STOCK_ROW_PITCH + 36);
    CHECK(strcmp(g_switching_target_id, "-1") == 0 && g_is_switching_activity, "the power icon of a running music row turns it off");
    g_is_switching_activity = false;
    running("-1");
    g_theme.footer_navigation = false;

    /* Both kinds longer than a screen: 1 3 4 6 7 8 watch, 2 5 9 10 11 12 13 music */
    static const act_t many[] = {
        { "1", "Watch TV", 0 }, { "2", "Vinyl", RF_ACT_FLAG_MUSIC }, { "3", "Films", 0 }, { "4", "Cast", 0 },
        { "5", "Streamer", RF_ACT_FLAG_MUSIC }, { "6", "Games", 0 }, { "7", "Disc", 0 }, { "8", "Box", 0 },
        { "9", "Radio", RF_ACT_FLAG_MUSIC }, { "10", "Tape", RF_ACT_FLAG_MUSIC }, { "11", "Piano", RF_ACT_FLAG_MUSIC },
        { "12", "Choir", RF_ACT_FLAG_MUSIC }, { "13", "Drums", RF_ACT_FLAG_MUSIC },
    };
    const int m = sizeof(many) / sizeof(many[0]);
    for (int i = 0; i < 4; i++) {
        static const char *const what[] = { "list", "grid", "continuous list", "continuous grid" };
        g_theme.footer_navigation = i >= 2;
        g_home_layout = layouts[i % 2];
        looks_alone(many, m, false, 0, what[i]);
        looks_alone(many, m, false, 5, what[i]);
        looks_alone(many, m, true, 0, what[i]);
        looks_alone(many, m, true, 6, what[i]);
    }
    g_theme.footer_navigation = false;
    g_home_layout = HOME_LAYOUT_LIST;
    push(many, m);

    home(6);
    CHECK(strcmp(tapped(), "2 5 9 10 11") == 0, "the first screen of a long Music page (%s)", tapped());
    swipe_up();
    CHECK(strcmp(selected(), "12") == 0 && strcmp(tapped(), "12 13") == 0, "a swipe up shows its second screen (%s)", tapped());
    swipe_down();
    CHECK(strcmp(selected(), "2") == 0, "a swipe down its first (%s)", selected());

    /* the same with the finger on the page, and the page following it */
    uint64_t t = get_monotonic_ms();
    home_scroll_touch_down(120, 280, t);
    home_scroll_touch_move(120, 200, t + 40);
    home_scroll_touch_move(120, 120, t + 80);
    CHECK(home_scroll_touch_up(120, 100, t + 100), "the page follows the finger");
    for (int i = 1; i <= 40; i++) home_scroll_tick(t + 100 + i * 10);
    CHECK(strcmp(selected(), "12") == 0, "and settles on the second screen of Music (%s)", selected());
    t += 1000;
    home_scroll_touch_down(120, 100, t);
    home_scroll_touch_move(120, 180, t + 40);
    home_scroll_touch_move(120, 260, t + 80);
    home_scroll_touch_up(120, 280, t + 100);
    for (int i = 1; i <= 40; i++) home_scroll_tick(t + 100 + i * 10);
    CHECK(strcmp(selected(), "2") == 0, "and back on its first (%s)", selected());

    home(5);
    activities_key();
    CHECK(strcmp(selected(), "8") == 0, "the Activities key leaves the open page where it was (%s)", selected());

    /* In the continuous home each page has a scroll of its own */
    g_theme.footer_navigation = true;
    home(0);
    list_scroll_to(1000);
    swipe_left();
    CHECK(strncmp(tapped(), "2 5 9", 5) == 0, "a scrolled Watch does not scroll Music (%s)", tapped());
    list_scroll_to(1000);
    preview_matches(VIEW_ACTIVITIES, "continuous list, from a scrolled Music");

    /* The grid of Music rests and reveals a tile as that of Watch does */
    g_home_layout = HOME_LAYOUT_GRID;
    for (int snap = 0; snap < 2; snap++) {
        g_snap_rows = snap;
        home(6);
        list_scroll_to(0);
        t = get_monotonic_ms();
        list_scroll_touch_down(120, 200, t);
        list_scroll_touch_move(120, 180, t + 100);
        list_scroll_touch_move(120, 170, t + 200);
        list_scroll_touch_up(120, 170, t + 600);
        for (int i = 1; i <= 100; i++) list_scroll_tick(t + 600 + i * 10);
        CHECK((list_scroll_offset() == 0) == (snap == 1), "Snap to rows %s: Music rests at %d", snap ? "on" : "off", list_scroll_offset());
    }
    g_snap_rows = false;
    home(6);
    list_scroll_to(0);
    g_touch_enabled = false;
    for (int i = 0; i < 6 && strcmp(selected(), "13") != 0; i++) key(TAB_DOWN);
    g_touch_enabled = true;
    t = get_monotonic_ms();
    for (int i = 1; i <= 100; i++) list_scroll_tick(t + i * 10);
    int below = 4 * ACT_FOOTER_GRID_PITCH - ACT_CARD_GAP - (STOCK_FOOTER_Y - UI_CONTENT_Y);
    CHECK(strcmp(selected(), "13") == 0 && list_scroll_offset() == below,
          "the keys bring the fourth row of Music just into view (%s at %d, not %d)", selected(), list_scroll_offset(), below);
    g_home_layout = HOME_LAYOUT_LIST;
    g_theme.footer_navigation = false;

    /* A drag that is let go carries on from where the finger left it. A frame each 10 ms of the
     * test's own clock: a slow machine draws as many. */
    s_held_ms = get_monotonic_ms();
    static uint16_t shown[FB_WIDTH * FB_HEIGHT], next[FB_WIDTH * FB_HEIGHT];
    home(6);
    render_frame();
    memcpy(next, g_backbuffer, sizeof(next));
    home(0);
    transition_reset();
    transition_prepare(screen_place());
    render_frame();
    g_touch_is_down = true;
    CHECK(transition_drag(-200) && transition_prepare(screen_place()) == TRANSITION_FOLLOW, "Watch follows the finger");
    transition_play(TRANSITION_FOLLOW);
    g_touch_is_down = false;
    home_next_page();
    transition_hint_forward();
    transition_t slide = transition_prepare(screen_place());
    render_frame();
    CHECK(slide == TRANSITION_PUSH, "and slides on to Music");
    int frames = 0, worst = 240 * 140; /* of Music's pixels, right by the 40 px the finger had left to go or less */
    transition_play(slide);
    do {
        memcpy(shown, g_backbuffer, sizeof(shown));
        int best = 0;
        for (int shift = 0; shift <= 40; shift++) {
            int same = 0;
            for (int yy = 60; yy < 300; yy++)
                for (int xx = 60; xx < 200; xx++) same += shown[yy * FB_WIDTH + xx] == next[yy * FB_WIDTH + xx - shift];
            if (same > best) best = same;
        }
        if (best < worst) worst = best;
        frames++;
        s_held_ms += 10;
        transition_t t2 = transition_prepare(screen_place());
        render_frame();
        transition_play(t2);
    } while (transition_active() && frames < 200);
    CHECK(frames > 3 && frames < 200, "the slide takes some frames (%d)", frames);
    CHECK(worst > 240 * 140 * 99 / 100, "every frame after the release goes on from where the drag was (%d)", worst);
    transition_reset();
    s_held_ms = 0;

    /* Starting an activity from Music takes its icon along, as from Watch */
    FILE *icon = fopen("/data/icon.png", "wb");
    if (!icon) { perror("icon.png"); return 1; }
    fwrite(k_png, 1, sizeof(k_png), icon);
    fclose(icon);
    for (int i = 0; i < 2; i++) {
        home(i ? 6 : 0);
        snprintf(g_activities[g_selected_activity].icon_path, sizeof(g_activities[0].icon_path), "/data/icon.png");
        transition_reset();
        transition_prepare(screen_place());
        snprintf(g_switching_target_id, sizeof(g_switching_target_id), "%s", selected());
        g_is_switching_activity = true;
        CHECK(transition_prepare(screen_place()) == TRANSITION_REVEAL, "a start is revealed");
        CHECK(transition_stage_icon("/data/icon.png", FB_WIDTH / 2, 120, 70), "%s: the row's icon travels to the start screen", i ? "Music" : "Watch");
        g_is_switching_activity = false;
    }
    transition_reset();
    push(mixed, n);

    /* The bottom keys */
    g_physical_nav_enabled = true;
    g_touch_enabled = false;
    home(0);
    key(TAB_UP);
    CHECK(strcmp(selected(), "8") == 0, "up from the first wraps to Watch's last (%s)", selected());
    key(TAB_DOWN);
    CHECK(strcmp(selected(), "1") == 0, "and down to its first (%s)", selected());
    key(TAB_NEXT);
    CHECK(strcmp(selected(), "2") == 0, "Next Tab opens Music (%s)", selected());
    key(TAB_DOWN);
    key(TAB_DOWN);
    key(TAB_UP);
    CHECK(strcmp(selected(), "5") == 0, "up walks Music (%s)", selected());
    key(TAB_DOWN);
    CHECK(strcmp(selected(), "9") == 0, "down walks Music (%s)", selected());
    key(TAB_DOWN);
    CHECK(strcmp(selected(), "2") == 0, "and wraps to its first (%s)", selected());
    key(TAB_NEXT);
    CHECK(g_current_view == VIEW_DEVICE_BROWSER, "Next Tab from Music goes to the devices");
    g_selected_activity = 0;
    key(TAB_PREV);
    CHECK(ui_current_page() == VIEW_PAGE_2, "Prev Tab from the devices is Music");
    key(TAB_PREV);
    CHECK(ui_current_page() == VIEW_ACTIVITIES, "Prev Tab again is Watch");
    key(TAB_PREV);
    CHECK(g_current_view == VIEW_SETTINGS, "and then the settings");
    g_selected_activity = 7;
    key(TAB_NEXT);
    CHECK(ui_current_page() == VIEW_ACTIVITIES, "Next Tab from the settings starts at Watch");
    home(6);
    key(TAB_BACK);
    CHECK(ui_current_page() == VIEW_ACTIVITIES, "Back on Music is Watch");
    key(TAB_BACK);
    CHECK(g_current_view == VIEW_SETTINGS, "Back on Watch opens the settings, as on the one list");
    running("3");
    g_current_view = VIEW_DEVICES;
    key(TAB_PREV);
    CHECK(ui_current_page() == VIEW_PAGE_2, "Prev Tab from the commands is Music");
    running("-1");
    g_physical_nav_enabled = false;
    g_touch_enabled = true;

    /* The carousel keeps its one row of cards: its sideways swipe is taken */
    g_home_layout = HOME_LAYOUT_CAROUSEL;
    home(0);
    CHECK(!home_has_pages() && activity_list_count() == n && strcmp(title(), "Activities") == 0, "the carousel has all %d", activity_list_count());
    g_home_layout = HOME_LAYOUT_LIST;

    /* One kind of activity: one list, with nothing to swipe to */
    push(mixed, 1);
    home(0);
    CHECK(!home_has_pages() && strcmp(title(), "Activities") == 0, "only Watch activities: one list");
    static const act_t only_music[] = { { "2", "Vinyl", RF_ACT_FLAG_MUSIC }, { "9", "Radio", RF_ACT_FLAG_MUSIC } };
    push(only_music, 2);
    home(0);
    CHECK(!home_has_pages() && activity_list_count() == 2 && strcmp(tapped(), "2 9") == 0, "only music: one list (%s)", tapped());
    /* an older Hub sends no kinds */
    static const act_t old_hub[] = { { "1", "Watch TV", 0 }, { "2", "Vinyl", 0 } };
    push(old_hub, 2);
    CHECK(!home_has_pages() && activity_list_count() == 2, "a Hub that sends no kinds: one list");

    /* The kinds are kept with the saved config: the pages are there after a restart */
    push(mixed, n);
    g_rf_activity_count = g_activity_count = 0;
    load_rf_config();
    CHECK(home_has_pages() && strcmp(order(), "1 3 4 6 7 8 2 5 9") == 0, "the pages come back after a restart (%s)", order());

    named_pages(mixed, n);

    /* Off again */
    g_settings_subview = SETTINGS_VIEW_ACTIVITIES;
    execute_settings_action(PAGE_ACTIVITY);
    CHECK(!home_has_pages() && strcmp(order(), "1 2 3 4 5 6 7 8 9") == 0, "off again: the Hub's order (%s)", order());

    /* Original's swipe onward ends at the commands, but where every activity is hidden the device list is
     * home, and the preview shows it. Back there does what it does at home. */
    const bool touch_on = g_touch_enabled, numpad_on = g_numpad_enabled;
    g_numpad_enabled = false;
    g_theme.footer_navigation = true;
    s_page_count = 0;
    for (int hidden = 0; hidden < 2; hidden++) {
        const act_t one = { "1", "Watch TV", hidden ? RF_ACT_FLAG_HIDDEN : 0 };
        push(&one, 1);
        running("1");
        g_current_view = VIEW_DEVICES;
        g_touch_enabled = true;
        swipe_left();
        CHECK(g_current_view == (hidden ? VIEW_DEVICE_BROWSER : VIEW_DEVICES), "swiped on from the commands, hidden %d: view %d", hidden, g_current_view);
        running("-1");
        open_device_browser();
        g_touch_enabled = false;
        key(158);
        CHECK(g_current_view == (hidden ? VIEW_SETTINGS : VIEW_ACTIVITIES), "Back on the device list, hidden %d: view %d", hidden, g_current_view);
    }
    g_theme.footer_navigation = false;
    g_touch_enabled = touch_on;
    g_numpad_enabled = numpad_on;

    keys_skip_hidden();

    /* A remote that is unpaired forgets the pages of its Hub */
    static const page_t two[] = { { "A", BIT(1) }, { "B", 0x1FE } };
    s_pages = two;
    s_page_count = 2;
    push(mixed, n);
    CHECK(g_rf_act_page_count == 2, "two pages");
    int fd = g_rf_fd;
    g_rf_fd = open("/dev/null", O_RDWR);
    rf_perform_unpair_cleanup(false);
    close(g_rf_fd);
    g_rf_fd = fd;
    CHECK(g_rf_act_page_count == 0 && !home_has_pages(), "unpaired: no pages (%d)", g_rf_act_page_count);

    if (s_failures) {
        printf("[-] test_remote_activity_pages: %d of %d checks failed\n", s_failures, s_checks);
        return 1;
    }
    printf("[+] test_remote_activity_pages: all %d checks passed\n", s_checks);
    return 0;
}
