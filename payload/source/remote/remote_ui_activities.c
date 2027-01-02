#include "remote_ui.h"
#include "remote_ui_scroll.h"
#include "remote_fb.h"
#include "remote_config.h"
#include "remote_rf.h"
#include "remote_plugin_app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* true while the progress bar shows a switch the Hub started, not this remote */
static volatile bool s_switch_from_hub = false;

/* Every activity is one the list leaves out (RF_ACT_FLAG_HIDDEN): the device browser is home then */
bool home_lists_nothing(void) {
    if (!g_has_hub_config || g_rf_activity_count <= 0) return false;
    /* from the Hub's table: at the end of a push the RF thread still builds the list from it */
    for (int i = 0; i < g_rf_activity_count; i++)
        if (!(g_rf_activities[i].ui_flags & RF_ACT_FLAG_HIDDEN)) return false;
    return true;
}

bool remote_view_follows_hub(void) {
    /* "Not paired" is left too, as before: an activity from the Hub means the remote is paired
       and that page is out of date (shown when the chip's pairing reply was missed at start) */
    return g_current_view == VIEW_ACTIVITIES || g_current_view == VIEW_DEVICES ||
           g_current_view == VIEW_NUMPAD || g_current_view == VIEW_FAVORITES ||
           g_current_view == VIEW_GESTURES || g_current_view == VIEW_NOT_PAIRED ||
           (g_current_view == VIEW_DEVICE_BROWSER && !device_browser_in_sub() && home_lists_nothing());
}

/* The activity whose first page the remote opened last: a later report of it (the first sync
 * after a restart) leaves the user on the commands when they went back there from the first page */
static char s_first_page_act[sizeof(g_active_activity_id)];

/* The first page of the running activity act_id: the page the remote map asks for (startPage,
 * RF_ACT_START_* of RF_MSG_ACT_FLAGS), its number pad or its favourites, when that page is shown
 * (the pad on, favourites on and not empty), the activity list (RF_ACT_START_ACTIVITIES: the
 * remote stays there), else its commands. The swipe order is independent.
 * Only for the activity the remote holds as running: the page's keys act in that one (a switch the
 * progress bar ended before the Hub reported it lands on the commands). */
static void open_activity_first_page(const char *act_id) {
    snprintf(s_first_page_act, sizeof(s_first_page_act), "%s", act_id ? act_id : "");
    if (act_id && strcmp(act_id, g_active_activity_id) == 0) {
        uint8_t page = activity_start_page();
        if (page == RF_ACT_START_NUMPAD && numpad_open()) return;
        if (page == RF_ACT_START_FAVORITES && favorites_open()) return;
        if (page == RF_ACT_START_ACTIVITIES && !home_lists_nothing()) {
            g_current_view = VIEW_ACTIVITIES;
            return;
        }
    }
    g_current_view = VIEW_DEVICES;
}

/* The number pad, favorites grid and gesture screen stay up while their activity runs: a wake or
 * a query reply that reports the same activity must not close them. A switch to another activity
 * ends on that activity's first page, as a switch from any other view does; switched: a switch
 * just ended, which always opens the first page. */
static void show_activity_screen(const char *act_id, bool switched) {
    bool running = act_id && act_id[0] && strcmp(act_id, "-1") != 0;
    if (running && g_current_view == VIEW_NUMPAD && numpad_is_for(act_id) && activity_numpad_enabled()) return;
    if (running && g_current_view == VIEW_FAVORITES && favorites_is_for(act_id) && activity_favorites_enabled()) return;
    if (running && g_current_view == VIEW_GESTURES && gestures_is_for(act_id)) return;
    if (running && !switched && g_current_view == VIEW_DEVICES && strcmp(act_id, s_first_page_act) == 0) return;
    if (running) {
        open_activity_first_page(act_id);
    } else {
        s_first_page_act[0] = '\0';
        if (!home_lists_nothing()) g_current_view = VIEW_ACTIVITIES;
        else if (switched || g_current_view != VIEW_DEVICE_BROWSER) open_device_browser();
    }
}

void remote_show_switch_target(void) {
    ui_steps_ended();
    if (s_switch_from_hub && !remote_view_follows_hub()) return;
    show_activity_screen(g_switching_target_id, true);
}

void remote_follow_hub_activity(const char *act_id) {
    if (remote_view_follows_hub()) show_activity_screen(act_id, false);
}

void trigger_activity_switch(const char *id, const char *name) {
    if (!g_rf_link_connected) {
        printf("[!] Cannot switch activity '%s': Hub RF connection lost\n", name ? name : "");
        rf_send_sync_query();
        g_screen_dirty = true;
        render_screen();
        return;
    }
    s_switch_from_hub = false;
    g_switch_hub_started = false;
    ui_steps_reset();
    g_is_switching_activity = true;
    strncpy(g_switching_target_id, id ? id : "-1", sizeof(g_switching_target_id) - 1);
    strncpy(g_switching_target_name, name ? name : tr(STR_ACTIVITY_OVERVIEW), sizeof(g_switching_target_name) - 1);
    g_switching_start_ms = get_monotonic_ms();

    rf_act_step_t combined_steps[32];
    uint32_t total_delay = 0;
    int step_cnt = build_combined_activity_sequence(g_active_activity_id, g_switching_target_id,
                                                   combined_steps, 32, &total_delay);
    g_switching_total_ms = total_delay;
    printf("[*] Starting activity switch to '%s' (%s): %d combined steps (stop+start), %ums total delay\n",
           g_switching_target_name, g_switching_target_id, step_cnt, g_switching_total_ms);

    app_open_with(g_switching_target_id);
    rf_send_activity_start(id ? id : "-1");
    record_activity_start(id);
    render_screen();
}

void trigger_activity_switch_external(const char *id, const char *name) {
    s_switch_from_hub = true;
    g_switch_hub_started = false;
    ui_steps_reset();
    g_is_switching_activity = true;
    strncpy(g_switching_target_id, id ? id : "-1", sizeof(g_switching_target_id) - 1);
    strncpy(g_switching_target_name, name ? name : tr(STR_ACTIVITY_OVERVIEW), sizeof(g_switching_target_name) - 1);
    g_switching_start_ms = get_monotonic_ms();

    rf_act_step_t combined_steps[32];
    uint32_t total_delay = 0;
    int step_cnt = build_combined_activity_sequence(g_active_activity_id, g_switching_target_id,
                                                   combined_steps, 32, &total_delay);
    g_switching_total_ms = total_delay;
    printf("[*] External activity switch started for '%s' (%s): %d combined steps (stop+start), %ums total delay\n",
           g_switching_target_name, g_switching_target_id, step_cnt, g_switching_total_ms);

    g_screen_dirty = true;
}

/* Off while no activity runs (#534), confirmed: the stop goes to the Hub with RF_ACT_REQ_RESEND_OFF,
 * and the Hub sends the discrete power offs again (no switch: the remote stays on its page, no
 * progress bar of its own; an older Hub does nothing) */
void trigger_power_off_resend(void) {
    if (!g_rf_link_connected) {
        printf("[!] Cannot send power off again: Hub RF connection lost\n");
        rf_send_sync_query();
        g_screen_dirty = true;
        render_screen();
        return;
    }
    printf("[*] Off while off: asking the Hub to send the power offs again\n");
    rf_send_activity_request("-1", RF_ACT_REQ_RESEND_OFF);
    show_notice(tr(STR_SENDING_POWER_OFF_AGAIN), 2500);
    render_screen();
}

/* Restart the running activity (#534): the Hub runs its start sequence again, without its stop
 * and without a switch (RF_ACT_REQ_RESTART; an older Hub does nothing). Ends on its first page. */
void trigger_activity_restart(const char *id, const char *name) {
    if (!id || !id[0] || strcmp(id, "-1") == 0) return;
    if (!g_rf_link_connected) {
        printf("[!] Cannot restart activity '%s': Hub RF connection lost\n", name ? name : "");
        rf_send_sync_query();
        g_screen_dirty = true;
        render_screen();
        return;
    }
    printf("[*] Restarting activity '%s' (%s)\n", name ? name : "", id);
    rf_send_activity_request(id, RF_ACT_REQ_RESTART);
    if (strcmp(id, g_active_activity_id) == 0) open_activity_first_page(id);
    show_notice(tr(STR_RESTARTING_ACTIVITY), 2500);
    render_screen();
}

bool activity_confirm_is_restart(void) {
    /* Only a long press asks for a restart: a switch confirm whose activity starts meanwhile
     * (from the app, an automation, another remote) stays a switch */
    return g_confirm_restart && g_confirm_pending_idx >= 0 && g_confirm_pending_idx < g_activity_count &&
           remote_activity_running() &&
           strcmp(g_activities[g_confirm_pending_idx].id, g_active_activity_id) == 0;
}

void request_activity_tap(int act_idx, bool long_press) {
    if (act_idx < 0 || act_idx >= g_activity_count) return;
    activity_item_t *sel = &g_activities[act_idx];
    if (strcmp(g_active_activity_id, sel->id) != 0 || !remote_activity_running()) {
        request_activity_switch_with_confirm(act_idx);
        return;
    }
    /* The running activity's tile: a tap opens it, as before; a long press (TILE_LONG_PRESS_MS)
     * asks to restart it, and a tap (or OK) on the same tile within 4 s confirms */
    uint64_t now = get_monotonic_ms();
    if (g_confirm_pending_idx == act_idx && now < g_confirm_pending_deadline_ms && activity_confirm_is_restart()) {
        g_confirm_pending_idx = -1;
        g_confirm_pending_deadline_ms = 0;
        g_confirm_restart = false;
        show_notice(NULL, 0);
        trigger_activity_restart(sel->id, sel->name);
        return;
    }
    if (!long_press) {
        request_activity_switch_with_confirm(act_idx); /* opens its first page */
        return;
    }
    g_confirm_pending_idx = act_idx;
    g_confirm_pending_deadline_ms = now + 4000;
    g_confirm_restart = true;
    g_confirm_by_key = false;
    show_notice(NULL, 0); /* the row shows the prompt (activity_confirm_prompt()) */
    render_screen();
}

void ui_clear_activity_confirm(void) {
    if (g_confirm_pending_idx < 0) return;
    g_confirm_pending_idx = -1;
    g_confirm_pending_deadline_ms = 0;
    g_confirm_restart = false;
    /* Confirm owns the notice line while active, so clear it here */
    show_notice(NULL, 0);
}

bool ui_open_running_activity(void) {
    if (!remote_activity_running()) return false;
    ui_clear_activity_confirm();
    g_current_view = VIEW_DEVICES;
    g_selected_device_cmd = 0;
    if (g_theme.footer_navigation) list_scroll_to(0);
    return true;
}

void request_activity_switch_with_confirm(int act_idx) {
    if (act_idx < 0 || act_idx >= g_activity_count) return;
    activity_item_t *sel = &g_activities[act_idx];

    if (strcmp(g_active_activity_id, sel->id) == 0 && ui_open_running_activity()) {
        /* Already running: open its first page, as after a switch. One that stays on this list
         * opens its commands: the tap asks for the activity */
        open_activity_first_page(sel->id);
        if (g_current_view == VIEW_ACTIVITIES) g_current_view = VIEW_DEVICES;
        app_open_with(sel->id);
        render_screen();
        return;
    }

    if (!g_confirm_activity) {
        trigger_activity_switch(sel->id, sel->name);
        return;
    }

    uint64_t now = get_monotonic_ms();
    if (g_confirm_pending_idx == act_idx && now < g_confirm_pending_deadline_ms) {
        g_confirm_pending_idx = -1;
        g_confirm_pending_deadline_ms = 0;
        g_confirm_restart = false;
        trigger_activity_switch(sel->id, sel->name);
    } else {
        g_confirm_pending_idx = act_idx;
        g_confirm_pending_deadline_ms = now + 4000;
        g_confirm_restart = false;
        g_confirm_by_key = g_nav_key_input;
        /* Touch users confirm on the same row. A floating notice here used
         * to obscure the last two tap targets, including the selected one. */
        if (g_confirm_by_key) show_notice(activity_confirm_prompt(), 3000);
        else show_notice(NULL, 0);
        render_screen();
    }
}

const char *activity_confirm_prompt(void) {
    static char buf[64];
    uint16_t sel = g_confirm_by_key ? nav_role_key(RF_NAV_ROLE_SELECT) : 0;
    if (activity_confirm_is_restart()) return tr(g_confirm_by_key ? STR_PRESS_AGAIN_TO_RESTART : STR_TAP_AGAIN_TO_RESTART);
    if (!g_confirm_by_key) return tr(STR_TAP_AGAIN_TO_CONFIRM);
    if (!sel) return tr(STR_PRESS_AGAIN_TO_CONFIRM);
    snprintf(buf, sizeof(buf), tr(STR_PRESS_KEY_TO_CONFIRM), nav_key_label(sel));
    return buf;
}

int home_page_count(void) {
    /* sort_activity_list() puts the pages in order */
    return g_activity_pages && !home_layout_is_carousel() && g_activity_count > 0 ? g_activities[g_activity_count - 1].page + 1 : 1;
}

bool home_has_pages(void) {
    return home_page_count() > 1;
}

static ui_view_t home_page_of(int idx) {
    return home_page_view(home_has_pages() && idx >= 0 && idx < g_activity_count ? g_activities[idx].page : 0);
}

ui_view_t ui_current_page(void) {
    return g_current_view == VIEW_ACTIVITIES ? home_page_of(g_selected_activity) : g_current_view;
}

void home_page_range(ui_view_t page, int *first, int *count) {
    int from = 0, to = g_activity_count;
    if (home_has_pages()) {
        int p = home_page_index(page);
        while (from < to && g_activities[from].page < p) from++;
        to = from;
        while (to < g_activity_count && g_activities[to].page == p) to++;
    }
    *first = from;
    *count = to - from;
}

int activity_list_first(void) {
    int first, count;
    home_page_range(home_page_of(g_selected_activity), &first, &count);
    return first;
}

int activity_list_count(void) {
    int first, count;
    home_page_range(home_page_of(g_selected_activity), &first, &count);
    return count;
}

int activity_list_pos(void) {
    return g_selected_activity - activity_list_first();
}

int home_layout(void) {
    if (g_home_layout != HOME_LAYOUT_THEME) return g_home_layout;
    return g_theme.layout == THEME_LAYOUT_GRID ? HOME_LAYOUT_GRID
         : g_theme.layout == THEME_LAYOUT_CAROUSEL ? HOME_LAYOUT_CAROUSEL : HOME_LAYOUT_LIST;
}

const char *home_layout_name(void) {
    int l = home_layout();
    return l == HOME_LAYOUT_GRID ? "grid" : l == HOME_LAYOUT_CAROUSEL ? "carousel" : "list";
}

bool home_layout_is_grid(void) {
    return home_layout() == HOME_LAYOUT_GRID;
}

bool home_layout_is_carousel(void) {
    return home_layout() == HOME_LAYOUT_CAROUSEL;
}

bool home_scrolls_continuously(void) {
    return g_theme.footer_navigation && !home_layout_is_carousel();
}

/* Indexed by the stable RF preset ID. */
static const uint8_t grid_dims[RF_GRID_COUNT][2] = {
    {ACT_GRID_COLS, ACT_GRID_ROWS}, {1,2}, {1,3}, {2,3}, {3,5}, {1,1}, {2,2}, {2,4},
    {1,4}, {1,5}, {2,1}, {2,5}, {3,1}, {3,2}, {3,3}, {3,4}
};

void ui_grid_dims(int grid, int *columns, int *rows) {
    *columns = grid_dims[grid][0];
    *rows = grid_dims[grid][1];
}

int home_row_items(void) {
    return home_layout_is_grid() ? grid_dims[g_home_grid][0] : 1;
}

int home_grid_rows(void) {
    return grid_dims[g_home_grid][1];
}

static bool compact_grid(void) {
    return home_grid_rows() >= 4 && home_row_items() > 1;
}

static bool side_grid(void) {
    return home_row_items() == 1 && home_grid_rows() >= 3;
}

/* A theme's tile with the label beside its icon: low tiles have no room below it */
static bool side_tile(void) {
    return side_grid() || (home_row_items() == 2 && home_grid_rows() == 5);
}

static int grid_icon_size(int height) {
    if (compact_grid()) return 36;
    if (side_grid()) return home_grid_rows() == 5 ? 36 : 46;
    if (g_home_grid == RF_GRID_1X1) return height * 3 / 5;
    return home_row_items() == 3 ? 44 : 64;
}

static int grid_icon_y(int height, int size) {
    if (compact_grid() || side_grid()) return (height - size) / 2;
    return g_home_grid == RF_GRID_1X1 ? height / 12 : 6;
}

/* True if no word of a label is wider than w: a line break then never splits one */
static bool words_fit(const char *label, const font_aa_t *face, int w) {
    char word[128];
    while (*label) {
        size_t n = strcspn(label, " ");
        if (n >= sizeof(word)) return false;
        memcpy(word, label, n);
        word[n] = 0;
        if (fb_text_width_aa(word, face) > w) return false;
        label += n + strspn(label + n, " ");
    }
    return true;
}

/* The theme's own icon and label placement for this grid size */
static const theme_tile_t *home_tile(void) {
    return home_layout_is_grid() ? theme_grid_tile(home_row_items(), home_grid_rows()) : NULL;
}

/* Use the same pitch for paged drawing, continuous scrolling, snapping and taps. A theme that
 * places its tiles gets the gap between them above the footer too. */
int home_grid_pitch(void) {
    int space = g_theme.footer_navigation ? STOCK_FOOTER_Y - UI_CONTENT_Y + (home_tile() ? 0 : ACT_CARD_GAP)
                                          : HOME_PAGE_PITCH;
    return space / home_grid_rows();
}

int home_page_bottom(void) {
    return g_theme.footer_navigation ? STOCK_FOOTER_Y - HOME_FOOTER_DOTS_H : UI_CONTENT_Y + HOME_PAGE_PITCH;
}

int activity_page_size(void) {
    return home_layout_is_carousel() ? 1 : home_layout_is_grid() ? home_row_items() * home_grid_rows() : ACT_PAGE_SIZE;
}

static int running_activity_index(void) {
    for (int i = 0; i < g_activity_count; i++)
        if (!strcmp(g_activities[i].id, g_active_activity_id)) return i;
    return -1;
}

int home_page_selection(ui_view_t page) {
    int running = running_activity_index();
    if (!home_has_pages()) /* the carousel starts on the running activity */
        return home_layout_is_carousel() && running >= 0 ? running : g_selected_activity;
    if (home_page_of(g_selected_activity) == page) return g_selected_activity;
    if (running >= 0 && home_page_of(running) == page) return running;
    int first, count;
    home_page_range(page, &first, &count);
    return first;
}

static void home_select(int idx) {
    /* a tap or OK must not confirm an activity on the page that is left */
    if (home_page_of(idx) != home_page_of(g_selected_activity)) ui_clear_activity_confirm();
    g_selected_activity = idx;
}

/* The Activities key: the running activity's page, the first when nothing runs */
void home_select_running(void) {
    home_select(home_page_selection(home_page_of(running_activity_index())));
}

/* Whatever led to the activity list: the device browser when that list leaves every activity out. From
 * render_screen(), before the page is drawn. Not during a push, whose tables are empty for a while. */
void home_settle(void) {
    if (g_current_view == VIEW_ACTIVITIES && !g_is_syncing_config && home_lists_nothing()) open_device_browser();
}

void home_open_page(ui_view_t page) {
    home_select(home_page_selection(page));
    g_current_view = VIEW_ACTIVITIES;
}

ui_view_t home_last_page(void) {
    return home_page_view(home_page_count() - 1);
}

bool home_next_page(void) {
    int next = home_page_index(ui_current_page()) + 1;
    if (next < 1 || next >= home_page_count()) return false;
    home_open_page(home_page_view(next));
    return true;
}

/* Where the activity at position slot of the current page goes */
void activity_slot_rect(int slot, int *x, int *y, int *w, int *h) {
    if (home_layout_is_carousel()) {
        *x = 0;
        *y = UI_CONTENT_Y;
        *w = FB_WIDTH;
        *h = HOME_PAGE_PITCH - ACT_CARD_GAP;
    } else if (home_layout_is_grid()) {
        int cols = home_row_items(), pitch = home_grid_pitch();
        *w = (FB_WIDTH - 12 - (cols - 1) * ACT_CARD_GAP) / cols;
        *h = pitch - ACT_CARD_GAP;
        *x = 6 + (slot % cols) * (*w + ACT_CARD_GAP);
        *y = UI_CONTENT_Y + (slot / cols) * pitch;
    } else {
        *x = 6;
        *w = FB_WIDTH - 12;
        *h = ACT_CARD_H;
        *y = UI_CONTENT_Y + slot * (ACT_CARD_H + ACT_CARD_GAP);
    }
}

/* A tap on the continuous home: the row from the scroll position, then the tile in it */
static int continuous_activity_at(int x, int y) {
    int row = list_item_at(x, y);
    if (row < 0) return -1;
    for (int c = 0; c < home_row_items(); c++) {
        int idx = row * home_row_items() + c, cx, cy, cw, ch;
        activity_slot_rect(c, &cx, &cy, &cw, &ch);
        if (idx < activity_list_count() && (!home_layout_is_grid() || (x >= cx && x < cx + cw + ACT_CARD_GAP)))
            return activity_list_first() + idx;
    }
    return -1;
}

int home_activity_at(int x, int y) {
    if (home_scrolls_continuously()) return continuous_activity_at(x, y);
    int page_size = activity_page_size();
    int page_start = (activity_list_pos() / page_size) * page_size;
    for (int i = 0; i < page_size && (page_start + i) < activity_list_count(); i++) {
        int cx, cy, cw, ch;
        activity_slot_rect(i, &cx, &cy, &cw, &ch);
        if (y >= cy && y < cy + ch + ACT_CARD_GAP && (!home_layout_is_grid() || (x >= cx && x < cx + cw + ACT_CARD_GAP))) {
            return activity_list_first() + page_start + i;
        }
    }
    return -1;
}

int home_card_device_at(int y) {
    if (!home_layout_is_carousel() || g_selected_activity >= activity_list_count() ||
        strcmp(g_activities[g_selected_activity].id, g_active_activity_id) != 0) return -1;
    const rf_activity_t *act = rf_activity_by_id(g_active_activity_id);
    return act ? activity_card_device_at(act, home_page_bottom(), y) : -1;
}

enum { LIST_MARK = 40, GRID_MARK = 32, LIST_MARK_X = 32, GRID_MARK_Y = 6 };

typedef struct { int ix, iy, size, tx, ty, tw, th; } tile_box_t;

/* The theme's placement: the icon beside its label, or the pair centred in the tile. tw is the
 * room for the label; line is 0 for an icon alone. */
static tile_box_t theme_tile_box(const theme_tile_t *t, int x, int y, int w, int h, int line) {
    tile_box_t b = { .size = t->icon, .tx = x + 6, .tw = w - 12, .th = line };
    if (b.size > w - 4) b.size = w - 4;
    if (b.size > h - 4) b.size = h - 4;
    if (line && side_tile()) {
        b.ix = x + t->pad;
        b.iy = y + (h - b.size) / 2;
        b.tx = b.ix + b.size + t->gap;
        b.tw = x + w - 6 - b.tx;
        b.ty = y + (h - line) / 2;
        return b;
    }
    int gap = line ? t->gap : 0;
    if (b.size > h - 4 - line - gap) b.size = h - 4 - line - gap;
    if (b.size < 8) b.size = 8;
    b.ix = x + (w - b.size) / 2;
    b.iy = y + (h - b.size - gap - line) / 2;
    b.ty = b.iy + b.size + gap;
    return b;
}

bool home_icon_origin(const char *id, int *cx, int *cy, int *size) {
    if (!id || !id[0] || !strcmp(id, "-1") || home_layout_is_carousel()) return false;
    int per = activity_page_size();
    int first = activity_list_first() + activity_list_pos() / per * per;
    int end = activity_list_first() + activity_list_count();
    if (first < 0) return false;
    for (int i = first; i < first + per && i < end; i++) {
        if (strcmp(id, g_activities[i].id) || !g_activities[i].icon_path[0]) continue;
        int x, y, w, h;
        activity_slot_rect(i - first, &x, &y, &w, &h);
        bool grid = home_layout_is_grid();
        const theme_tile_t *tile = g_tile_style ? NULL : home_tile();
        if (tile) {
            tile_box_t b = theme_tile_box(tile, x, y, w, h, tile->label ? theme_grid_tile_font(tile)->height : 0);
            *size = b.size;
            *cx = b.ix + b.size/2;
            *cy = b.iy + b.size/2;
            return true;
        }
        if (grid && g_home_grid && g_home_grid != RF_GRID_2X3) {
            bool side = side_grid();
            *size = grid_icon_size(h);
            *cx = side ? x + 14 + *size/2 : x + w/2;
            *cy = y + grid_icon_y(h, *size) + *size/2;
            return true;
        }
        *size = grid ? GRID_MARK : LIST_MARK;
        *cx = grid ? x + w/2 : LIST_MARK_X;
        *cy = y + (grid ? GRID_MARK_Y + GRID_MARK/2 : h/2);
        return true;
    }
    return false;
}

static void draw_activity_icon(int idx, int x, int y, int size) {
    const char *path = g_activities[idx].icon_path;
    if (path[0] && (home_layout_is_grid() ? blit_png_file(x, y, size, size, path)
                                         : fb_activity_icon(x, y, size, path, false))) return;
    fb_draw_rect(x + 3, y + 5, size - 6, size - 13, RGB_TEXT_MUTED);
    fb_fill_rect(x + size/2 - 1, y + size - 8, 2, 4, RGB_TEXT_MUTED);
    fb_fill_rect(x + size/2 - 6, y + size - 4, 12, 1, RGB_TEXT_MUTED);
}

static void draw_textured_tile_label(int x, int w, int y, const char *text, uint16_t color, bool outline) {
    char fit[sizeof(g_activities[0].name)];
    fb_fit_text_aa(fit, sizeof(fit), text, &g_font_main, w - 8);
    int tx = x + (w - fb_text_width_aa(fit, &g_font_main)) / 2;
    /* Keep the label legible over the tile artwork. */
    if (outline) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx || dy) fb_draw_text_aa(tx + dx, y + dy, fit, 0x18c3, &g_font_main);
            }
        }
    } else fb_draw_text_aa(tx + 1, y + 1, fit, 0x0000, &g_font_main);
    fb_draw_text_aa(tx, y, fit, color, &g_font_main);
}

/* Align icons and wrapped labels across each row. Textured tiles use a tighter icon inset and
   a text shadow for contrast over the artwork. */
static void render_grid_tile_content(int idx, int x, int y, int w, int h, bool confirm) {
    const activity_item_t *act = &g_activities[idx];
    bool outline = g_theme.grid_art_outline;
    int down = outline ? 3 : 0;
    int text_top = y + h - 2 * g_font_main.height - 7;
    int icon_room = text_top - y - 7;

    char label[sizeof(g_activities[0].name)];
    char full_label[sizeof(label)];
    const char *name = theme_grid_label(act->id, act->name);
    snprintf(full_label, sizeof(full_label), "%s", name);
    if (g_theme.grid_uppercase) {
        for (char *p = full_label; *p; ++p) {
            if (*p >= 'a' && *p <= 'z') *p -= 'a' - 'A';
        }
    }
    snprintf(label, sizeof(label), "%s", full_label);
    const char *second_line = confirm ? activity_confirm_prompt() : NULL;
    if (!confirm && fb_text_width_aa(label, &g_font_main) > w - 8) {
        for (char *space = strrchr(label, ' '); space && space != label; space = strrchr(label, ' ')) {
            *space = '\0';
            if (fb_text_width_aa(label, &g_font_main) <= w - 8) {
                const char *tail = full_label + (space - label) + 1;
                if (*tail) second_line = tail;
                break;
            }
        }
        if (!second_line) snprintf(label, sizeof(label), "%s", full_label);
    }
    text_top += down;
    if (!second_line) text_top += g_font_main.height / 2;

    int icon_top = y + down + 4;
    if (g_theme.grid_icon_offset_y) {
        icon_top += g_theme.grid_icon_offset_y;
        int available = text_top - icon_top - 2;
        if (available < icon_room) icon_room = available;
    }
    int icon_size = icon_room > 44 ? 44 : icon_room;
    if (icon_size >= 16) {
        int ix = x + (w - icon_size) / 2;
        int iy = icon_top + (icon_room - icon_size) / 2;
        bool drawn = false;
        for (size_t i = 0; i < sizeof(g_theme.grid_wide_icons) / sizeof(g_theme.grid_wide_icons[0]); ++i) {
            if (!g_theme.grid_wide_icons[i][0]) break;
            if (strcmp(act->id, g_theme.grid_wide_icons[i]) != 0) continue;
            int logo_width = 58;
            drawn = blit_png_logo(x + (w - logo_width) / 2, icon_top,
                                  logo_width, icon_room, act->icon_path, true, outline);
            break;
        }
        if (!drawn && outline) drawn = blit_png_logo(ix, iy, icon_size, icon_size, act->icon_path, false, true);
        if (!drawn && !blit_png_file(ix, iy, icon_size, icon_size, act->icon_path)) {
            fb_draw_rect(ix + 4, iy + 4, icon_size - 8, icon_size - 8, g_theme.pal.icon_outline);
        }
    }

    draw_textured_tile_label(x, w, text_top, label, RGB_WHITE, outline);
    if (second_line) {
        draw_textured_tile_label(x, w, text_top + g_font_main.height, second_line, confirm ? RGB_YELLOW : RGB_WHITE, outline);
    }
}

static void draw_tile_outline(int x, int y, int w, int h, uint16_t colour) {
    fb_draw_rect(x, y, w, h, colour);
    fb_draw_rect(x + 1, y + 1, w - 2, h - 2, colour);
}

/* Compose directly over the current background so transparent corners work while scrolling. */
static bool draw_tile_background(int x, int y, int w, int h,
                                          bool active, bool selected, bool confirm) {
    char tile_path[112];
    int cols = home_row_items(), rows = home_grid_rows();
    if (!theme_tile_art(cols, rows, false, tile_path, sizeof(tile_path)) ||
        !blit_png_file(x, y, w, h, tile_path)) return false;

    bool drew_overlay = false;
    if (active && !confirm && theme_tile_art(cols, rows, true, tile_path, sizeof(tile_path))) {
        drew_overlay = blit_png_file(x, y, w, h, tile_path);
    }
    if (confirm || (active && !drew_overlay)) {
        draw_tile_outline(x, y, w, h, confirm ? RGB_YELLOW : RGB_GREEN);
    } else if (selected && !active) {
        draw_tile_outline(x - 2, y - 2, w + 4, h + 4, RGB_TEAL);
    }
    return true;
}

static bool render_textured_grid_activity(int idx, int x, int y, int w, int h,
                                          bool active, bool selected, bool confirm) {
    if (!draw_tile_background(x, y, w, h, active, selected, confirm)) return false;
    render_grid_tile_content(idx, x, y, w, h, confirm);
    return true;
}

/* The theme supplies a background and an optional active overlay, shared or per grid size.
 * The cached PNG loader resamples art that is not the size of the tile. */
enum { TILE_AUTO, TILE_TOP, TILE_BOTTOM, TILE_LEFT, TILE_RIGHT, TILE_CENTRE, TILE_HIDDEN };

static int opposite_edge(int edge) {
    if (edge == TILE_TOP) return TILE_BOTTOM;
    if (edge == TILE_BOTTOM) return TILE_TOP;
    if (edge == TILE_RIGHT) return TILE_LEFT;
    return TILE_RIGHT;
}

/* 0x8000: size, icon X/Y and label X/Y in five 3-bit fields.
 * Bits 16..21 refine icon X and Y. Zero still follows the grid. */
static int tile_axis(int origin, int span, int size, int shift, int fallback) {
    int level = (g_tile_style >> shift) & 7;
    if (!level) return fallback;
    int steps = shift < 9 ? 8 : 4;
    int fine_shift = shift == 3 ? 16 : shift == 6 ? 19 : shift == 9 ? 22 : 24;
    int offset = (level - 4) * steps + ((g_tile_style >> fine_shift) & (steps - 1));
    int pos = fallback + offset;
    if (pos < origin) return origin;
    if (pos > origin + span - size) return origin + span - size;
    return pos;
}

static tile_box_t adjusted_tile(int x, int y, int w, int h, int line, const char *label, const font_aa_t *font) {
    bool side = side_grid();
    int pad = w / 12;
    int width = w - 2 * pad;
    int height = h - 6;
    int limit = side ? height - 6 : height - line - 3;
    if (limit > width) limit = width;
    if (g_home_grid == RF_GRID_1X1 && limit > width * 10 / 13) limit = width * 10 / 13;
    int scale = g_tile_style & 7;
    int oversize = (g_tile_style >> 29) & 3;
    int size = scale ? limit * (30 + (scale + oversize)*10) / 100 : limit * 9 / 10;
    if (size > width) size = width;
    if (size > height) size = height;
    if (size < 8) size = 8;

    /* Centre the pair together. Manual offsets are framebuffer pixels, so a
     * label's length and the space left around an icon never change the step. */
    int ix = side ? x + pad : x + (w-size)/2;
    int iy = side ? y + (h-size)/2 : y + (h-size-line-3)/2;
    int tx = side ? ix + size + 8 : x + pad;
    int ty = side ? y + (h-line)/2 : iy + size + 3;
    int room = x + w - pad - tx;
    /* Reserve equal room for manual travel even on full-width labels. */
    if (!side && (g_tile_style & (7 << 9)) && room > w-28) room = w-28;
    int tw = fb_text_width_aa(label, font);
    if (!side && tw < room) tx += (room-tw)/2;
    if (tw > room) tw = room;
    tile_box_t b = {0};
    b.size = size;
    /* Oversized artwork can pan under the edge of its own tile. */
    b.ix = tile_axis(x-size+6, w+2*size-12, size, 3, ix);
    b.iy = tile_axis(y-size+6, h+2*size-12, size, 6, iy);
    b.tx = tile_axis(x+2, w-4, tw, 9, tx);
    b.ty = tile_axis(y+2, h-4, line, 12, ty);
    b.tw = tw;
    b.th = line;
    return b;
}

static tile_box_t tile_box(int x, int y, int w, int h, int line) {
    int icon = (g_tile_style >> 2) & 7, text = (g_tile_style >> 5) & 7;
    if (icon > TILE_HIDDEN) icon = TILE_AUTO;
    if (text > TILE_HIDDEN) text = TILE_AUTO;

    if (icon == TILE_AUTO) icon = text == TILE_HIDDEN ? TILE_CENTRE :
        text ? opposite_edge(text) : side_grid() ? TILE_LEFT : TILE_TOP;
    if (!text) text = icon == TILE_HIDDEN ? TILE_CENTRE : opposite_edge(icon);
    tile_box_t b = {0, 0, 0, x+4, y+3, w-8, h-6};
    if (icon == TILE_HIDDEN) return b;
    bool horizontal = text == TILE_LEFT || text == TILE_RIGHT;
    int room = text == TILE_HIDDEN ? h-8 : horizontal ? h-8 : h-line-10;
    int limit = horizontal ? (w-12)/2 : w-10;
    if (room > limit) room = limit;
    if (room < 14) return b;
    static const int pct[] = {0, 50, 75, 100};
    int scale = pct[g_tile_style & 3];
    b.size = scale ? room * scale / 100 : grid_icon_size(h);
    if (b.size > room) b.size = room;
    if (b.size < 14) b.size = 14;
    int left = x+4, top = y+4, width = w-8, height = h-8;
    if (text == TILE_HIDDEN) b.th = 0;
    else if (horizontal) {
        b.tw -= b.size+4;
        if (text == TILE_RIGHT) b.tx += b.size+4;
        else left += b.tw+4;
        width = b.size;
    } else {
        int label = h-b.size-10;
        if (label > line*2 && icon != TILE_CENTRE) label = line*2;
        b.th = label;
        if (text == TILE_TOP) top += label+2;
        else b.ty = y+h-3-label;
        height -= label+2;
    }
    b.ix = left + (width-b.size)/2;
    b.iy = top + (height-b.size)/2;
    if (icon == TILE_LEFT) b.ix = left;
    if (icon == TILE_RIGHT) b.ix = left+width-b.size;
    if (icon == TILE_TOP) b.iy = top;
    if (icon == TILE_BOTTOM) b.iy = top+height-b.size;
    return b;
}

/* Draw a single activity tile in the grid (textured theme tile or standard #742 cell); sel: the
   selection of its page. */
static void render_grid_tile(int idx, int sel, int x, int y, int w, int h, const font_aa_t *detail) {
    bool focused = ui_key_focus() && idx == sel;
    const font_aa_t *tile_font = g_font_size == RF_FONT_XLARGE ? ui_display_font() :
                                 g_font_size == RF_FONT_LARGE ? &g_font_title : &g_font_main;
    bool pressed = ui_pressed(x, y, w + ACT_CARD_GAP, h + ACT_CARD_GAP);
    bool active = !strcmp(g_activities[idx].id, g_active_activity_id);
    bool confirm = g_confirm_pending_idx == idx;
    /* The user's own tile adjustments win over the theme's placement */
    const theme_tile_t *tile = g_tile_style ? NULL : home_tile();
    if (g_tile_style || g_home_grid || tile) {
        bool art = g_theme.textured_grid && !confirm &&
                   draw_tile_background(x, y, w, h, active, focused || pressed, false);
        if (confirm) ui_confirm_key(x, y, w, h);
        else if (!art) ui_cell(x, y, w, h, focused, pressed);
        if (active && !confirm && !art) draw_tile_outline(x, y, w, h, RGB_GREEN);
        const char *label = theme_grid_label(g_activities[idx].id, g_activities[idx].name);
        if (!confirm && tile) {
            const font_aa_t *face = theme_grid_tile_font(tile);
            const char *path = g_activities[idx].icon_path;
            tile_box_t b = theme_tile_box(tile, x, y, w, h, tile->label ? face->height : 0);
            bool drawn = path[0] && blit_png_file(b.ix, b.iy, b.size, b.size, path);
            if (b.th && side_tile() && home_row_items() == 2 && fb_text_width_aa(label, face) > b.tw &&
                words_fit(label, face, b.tw))
                ui_label(b.tx, y + 2, b.tw, h - 4, label, face, RGB_WHITE, false); /* on two lines */
            else if (b.th) {
                char fitted[128];
                fb_fit_text_aa(fitted, sizeof(fitted), label, face, b.tw);
                int left = b.tx + (side_tile() ? 0 : (b.tw - fb_text_width_aa(fitted, face)) / 2);
                fb_draw_text_aa(left, b.ty, fitted, RGB_WHITE, face);
            } else if (!drawn) ui_label(x + 3, y + 2, w - 6, h - 4, label, face, RGB_WHITE, true);
            return;
        }
        if (!confirm) {
            int extra = ((g_tile_style >> 26) & 7) * 2;
            int normal = h < 55 ? 12 : h < 75 ? 14 : w < 120 ? 16 : 18;
            int target = normal + 2 * g_font_size + extra;
            const font_aa_t *face = theme_tile_face(detail, target - detail->height);
            tile_box_t b = (!g_tile_style || (g_tile_style & 0x8000))
                ? adjusted_tile(x, y, w, h, face->height, label, face)
                : tile_box(x, y, w, h, face->height);
            const char *path = g_activities[idx].icon_path;
            bool drawn = b.size && path[0] && blit_tile_logo(x, y, w, h, b.ix, b.iy, b.size, path, g_theme.grid_art_outline);
            if (!b.th && !drawn) ui_label(x+3, y+2, w-6, h-4, label, face, RGB_WHITE, true);
            else if (b.th) {
                char fitted[128];
                fb_fit_text_aa(fitted, sizeof(fitted), label, face, b.tw);
                int left = b.tx + (b.tw - fb_text_width_aa(fitted, face))/2;
                fb_draw_text_aa(left, b.ty, fitted, RGB_WHITE, face);
            }
            return;
        }
        bool side = side_grid();
        int size = grid_icon_size(h);

        int ix = side ? x + 14 : x + (w-size)/2;
        int iy = y + grid_icon_y(h, size);
        draw_activity_icon(idx, ix, iy, size);
        int left = side ? ix + size + 10 : x + 6;
        int top = side ? y + 4 : iy + size + 2;
        int height = side ? h - 8 : y + h - top - 2;
        int prompt = confirm ? detail->height : 0;
        int room = x + w - left - 6;
        if (g_home_grid == RF_GRID_1X1) {
            const font_aa_t *face = g_font_size == RF_FONT_NORMAL ? g_theme.font_main_base : &g_font_main;
            if (!face) face = &g_font_main;
            if (g_font_size == RF_FONT_XLARGE && 2 * fb_text_width_aa(label, &g_font_title) <= room &&
                2 * g_font_title.height <= height - prompt) face = &g_font_title;
            int tw = 2 * fb_text_width_aa(label, face);
            if (tw <= room && 2 * face->height <= height - prompt) {
                fb_draw_text_double(left + (room - tw)/2, top + (height - prompt)/2 - face->height,
                                    label, RGB_WHITE, face);
            } else ui_label(left, top, room, height - prompt, label, tile_font, RGB_WHITE, true);
        } else ui_label(left, top, room, height - prompt, label, tile_font, RGB_WHITE, !side);
        if (confirm) ui_label(left, top + height - prompt, x + w - left - 6, prompt,
                              activity_confirm_prompt(), detail, RGB_YELLOW, !side);
        return;
    }
    if (g_theme.textured_grid &&
        render_textured_grid_activity(idx, x, y, w, h, active,
                                      idx == sel && ui_key_focus(),
                                      confirm)) return;
    const char *name = g_activities[idx].name;
    const char *status = confirm ? activity_confirm_prompt()
                                : active ? tr(STR_ACTIVE) : NULL;
    uint16_t tint = confirm ? RGB_YELLOW : RGB_GREEN;
    if (confirm) ui_confirm_key(x, y, w, h);
    else ui_cell(x, y, w, h, focused, pressed);
    int room = w - 10;
    int size = GRID_MARK;
    int iy = y + GRID_MARK_Y;
    draw_activity_icon(idx, x + (w - size) / 2, iy, size);
    int label_y = iy + size + 2;
    int label_h = y + h - 4 - label_y - (status ? detail->height : 0);
    ui_label(x + 5, label_y, room, label_h, name, &g_font_main, RGB_WHITE, true);
    if (status) ui_label(x + 4, label_y + label_h, w - 8, detail->height,
                         confirm ? tr(STR_CONFIRM_QUESTION) : status, detail, tint, true);
}

/* One screen of activities from page_start, before end, drawn y_off pixels below its place */
static void render_activity_page(int page_start, int end, int sel, int y_off) {
    int page_size = activity_page_size();
    bool grid = home_layout_is_grid();
    const font_aa_t *detail = g_theme.font_main_base;
    for (int i = 0; i < page_size && page_start + i < end; i++) {
        int idx = page_start + i;
        int x, y, w, h;
        activity_slot_rect(i, &x, &y, &w, &h);
        y += y_off;
        if (y + h <= UI_CONTENT_Y || y >= UI_CONTENT_Y + HOME_PAGE_PITCH) continue;
        if (grid) {
            render_grid_tile(idx, sel, x, y, w, h, detail);
        } else {
            bool focused = ui_key_focus() && idx == sel;
            bool pressed = ui_pressed(0, y, FB_WIDTH, h + ACT_CARD_GAP);
            bool active = !strcmp(g_activities[idx].id, g_active_activity_id);
            bool confirm = g_confirm_pending_idx == idx;
            const char *name = g_activities[idx].name;
            const char *status = confirm ? activity_confirm_prompt()
                                        : active ? tr(STR_ACTIVE) : NULL;
            uint16_t tint = confirm ? RGB_YELLOW : RGB_GREEN;
            bool more = i + 1 < page_size && idx + 1 < end;
            if (g_has_wallpaper) fb_fill_rect(0, y, FB_WIDTH, h, RGB_CARD);
            if (status || focused || pressed) {
                uint16_t ink = confirm ? RGB_YELLOW : pressed || focused ? RGB_TEAL : RGB_GREEN;
                if (g_theme.glass_controls) ui_highlight(0, y, FB_WIDTH, h, ink, pressed);
                else fb_light(20, y + h/2, 292, 43, ink, pressed ? 15 : 8);
                fb_fill_rect(1, y + 8, 3, h - 16, ink);
            }
            int tx = 58, room = FB_WIDTH - tx - (focused && !active ? 26 : 12);
            draw_activity_icon(idx, LIST_MARK_X - LIST_MARK/2, y + (h - LIST_MARK) / 2, LIST_MARK);
            if (more) fb_fill_rect(tx, y + h + 1, FB_WIDTH - 14 - tx, 1, RGB_DIVIDER);
            const font_aa_t *name_font = ui_display_font();
            bool playing = active && !confirm;
            bool wide = fb_text_width_aa(name, &g_font_title) > room;
            if (!status || (playing && wide)) {
                if (playing) {
                    room -= 17;
                    ui_playing_mark(FB_WIDTH - 26, y + h/2, tint);
                }
                ui_label(tx, y, room, h, name, name_font, RGB_WHITE, false);
            } else {
                int name_h = h - detail->height - 2;
                if (name_font->height > name_h || fb_text_width_aa(name, name_font) > room) name_font = &g_font_title;
                if (!wide && name_font->height < name_h) name_h = name_font->height;
                int ty = y + (h - name_h - detail->height - 2) / 2;
                ui_label(tx, ty, room, name_h, name, name_font, RGB_WHITE, false);
                int lead = playing ? 20 : 0;
                if (playing) ui_playing_mark(tx, ty + name_h + 2 + detail->height/2, tint);
                ui_label(tx + lead, ty + name_h + 2, room - lead, detail->height, status, detail, tint, false);
            }
            if (focused && !playing) fb_chevron(FB_WIDTH - 17, y + h / 2, false, status ? tint : RGB_TEAL);
        }
    }
}

/* Grid tiles scrolled offset pixels, clipped above the footer. Tile artwork scales to the
   shorter tile, so themes need no separate images. */
static void render_continuous_grid(int first, int count, int sel, int offset) {
    const font_aa_t *detail = g_theme.font_main_base;
    for (int i = 0; i < count; i++) {
        int x, y, w, h;
        activity_slot_rect(i, &x, &y, &w, &h);
        y -= offset;
        if (y + h + 2 <= UI_CONTENT_Y || y - 2 >= STOCK_FOOTER_Y) continue;
        render_grid_tile(first + i, sel, x, y, w, h, detail);
    }
}

/* The activity at idx as a card filling the content area, x_off pixels right of its place */
static void render_carousel_page(int idx, int x_off) {
    rf_activity_t fallback = {0};
    const rf_activity_t *act = rf_activity_by_id(g_activities[idx].id);
    if (!act) {
        /* Activities from a local file have no Hub record: the card shows the name and the
           icon the name matches */
        snprintf(fallback.id, sizeof(fallback.id), "%s", g_activities[idx].id);
        snprintf(fallback.name, sizeof(fallback.name), "%s", g_activities[idx].name);
        act = &fallback;
    }
    bool active = strcmp(g_activities[idx].id, g_active_activity_id) == 0;
    bool confirm = g_confirm_pending_idx == idx;
    draw_activity_card(act, x_off, home_page_bottom(),
                       confirm ? activity_confirm_prompt() : active ? tr(STR_ACTIVE) : NULL,
                       confirm ? RGB_YELLOW : RGB_GREEN);
}

/* Use the same moving mark on the carousel. A smaller end dot
 * indicates more activities beyond this window. */
static void render_page_dots(int page, int pages) {
    if (pages <= 1) return;
    int shown = pages > 15 ? 15 : pages;
    int first = page - shown/2;
    if (first < 0) first = 0;
    if (first + shown > pages) first = pages - shown;
    int left = (FB_WIDTH - (shown - 1) * PAGE_DOT_PITCH - PAGE_MARK_W) / 2;
    int travel = (page - first) * FB_WIDTH - home_scroll_offset();
    if (travel < 0) travel = 0;
    if (travel > (shown - 1) * FB_WIDTH) travel = (shown - 1) * FB_WIDTH;
    int position = (travel * 256 + FB_WIDTH/2) / FB_WIDTH;
    ui_page_marks(left, home_page_bottom() + 4, shown, PAGE_DOT_PITCH,
                  position, first != 0, first + shown < pages);
}

void render_activities_screen(void) {
    render_activities_page(home_page_of(g_selected_activity));
}

void render_activities_page(ui_view_t view) {
    int first, total;
    home_page_range(view, &first, &total);
    int sel = ui_current_page() == view ? g_selected_activity : home_page_selection(view);
    if (home_scrolls_continuously() && total > 0) {
        list_geom_t geom;
        int offset=list_render_offset(view,&geom);
        fb_clip_rows(UI_CONTENT_Y,STOCK_FOOTER_Y);
        if (home_layout_is_grid()) {
            /* The rows may not divide the space evenly: keep the next row out of the rest */
            if (home_tile()) fb_clip_rows(UI_CONTENT_Y, UI_CONTENT_Y + home_grid_rows() * home_grid_pitch());
            render_continuous_grid(first, total, sel, offset);
            fb_clip_reset(); return;
        }
        for(int i=first;i<first+total;i++) {
            int y=UI_CONTENT_Y+(i-first)*STOCK_ROW_PITCH-offset;
            if(y+STOCK_ROW_PITCH<=UI_CONTENT_Y || y>=STOCK_FOOTER_Y)continue;
            bool active=!strcmp(g_activities[i].id,g_active_activity_id);
            bool confirm = g_confirm_pending_idx == i || (active && power_tile_pending(get_monotonic_ms()));
            if(confirm)fb_fill_rect(0,y,240,STOCK_ROW_PITCH,g_theme.pal.warning_bg);
            else if (g_theme.glass_rows)
                fb_glass_card(6, y + 3, FB_WIDTH - 12, STOCK_ROW_PITCH - 6, active ? RGB_CARD_SEL : RGB_CARD);
            else if (!g_theme.flat_rows)
                fb_fill_rect(4, y + 2, FB_WIDTH - 8, STOCK_ROW_PITCH - 4,
                             i == sel ? RGB_CARD_SEL : RGB_CARD);
            int icon_y = y + (STOCK_ROW_PITCH - 72) / 2;
            if (active && g_theme.glass_rows) fb_glass_card(12, icon_y + 15, 44, 42, g_theme.pal.icon_well_sel);
            else if(active && spacious_list())fb_fill_rect(0,y,STOCK_POWER_W,STOCK_ROW_PITCH,g_theme.pal.icon_well_sel);
            else if(active)fb_fill_rect(9,icon_y+12,48,48,g_theme.pal.icon_well_sel);
            if (i == sel && ui_key_focus())
                fb_fill_rect(0, y, 4, STOCK_ROW_PITCH - 1, RGB_WHITE);
            if (active) {
                if (!blit_png_file_tinted(19, icon_y + 20, 32, 32, "/opt/luadraws/appscommon/asset/home/power_icon.png", g_theme.pal.accent)) {
                    /* Keep the off target recognizable even without stock assets. */
                    for (int dy = -11; dy <= 11; dy++)
                        for (int dx = -11; dx <= 11; dx++) {
                            int r2 = dx * dx + dy * dy;
                            if (r2 >= 81 && r2 <= 121 && (dy >= 0 || abs(dx) >= 5))
                                fb_fill_rect(35 + dx, icon_y + 37 + dy, 1, 1, g_theme.pal.accent);
                        }
                    fb_fill_rect(34, icon_y + 23, 3, 13, g_theme.pal.accent);
                }
            } else
            if (!g_activities[i].icon_path[0] ||
                !blit_png_file(12, icon_y + 15, 42, 42, g_activities[i].icon_path)) {
                fb_draw_rect(19, icon_y + 25, 28, 18, RGB_WHITE);
                fb_fill_rect(28, icon_y + 45, 10, 2, RGB_WHITE);
            }
            char caps[128];
            stock_label(spacious_list()?70:65,y,g_theme.glass_rows ? 154 : spacious_list()?162:166,STOCK_ROW_PITCH,confirm?activity_confirm_prompt():list_caption(caps,sizeof(caps),g_activities[i].name),RGB_WHITE,!confirm);
            if (g_theme.flat_rows) fb_fill_rect(spacious_list()?0:8,y+STOCK_ROW_PITCH-1,spacious_list()?240:224,1,RGB_DIVIDER);
        }
        fb_clip_reset(); return;
    }
    int page_size = activity_page_size();

    if (total <= 0) {
        ui_empty(tr(STR_NO_ACTIVITIES), tr(STR_SYNCING_WITH_HUB), NULL);
        return;
    }

    int page = (sel - first) / page_size;
    int total_pages = (total + page_size - 1) / page_size;

    if (home_layout_is_carousel()) {
        /* One activity per page; a drag slides the page sideways and its neighbour in */
        int off = home_scroll_offset();
        fb_clip_rows(UI_CONTENT_Y, home_page_bottom());
        render_carousel_page(page, off);
        if (off > 0 && page > 0) render_carousel_page(page - 1, off - FB_WIDTH);
        if (off < 0 && page + 1 < total) render_carousel_page(page + 1, off + FB_WIDTH);
        fb_clip_reset();
        render_page_dots(page, total);
        return;
    }

    /* While dragging, the page moves with the finger and its neighbour follows it in;
       both are clipped to the rows between the status bar and the page indicator */
    int off = home_scroll_offset();
    fb_clip_rows(UI_CONTENT_Y, UI_CONTENT_Y + HOME_PAGE_PITCH);
    int start = first + page * page_size, end = first + total;
    render_activity_page(start, end, sel, off);
    if (off > 0 && page > 0) render_activity_page(start - page_size, end, sel, off - HOME_PAGE_PITCH);
    if (off < 0 && page + 1 < total_pages) render_activity_page(start + page_size, end, sel, off + HOME_PAGE_PITCH);
    fb_clip_reset();

    render_page_indicator(page + 1, total_pages);
}

void render_switching_view(void) {
    bool off = strcmp(g_switching_target_id, "-1") == 0;
    const rf_activity_t *act = rf_activity_by_id(g_switching_target_id);
    const char *name = off ? tr(STR_POWERING_OFF_ALL) : g_switching_target_name;
    ui_status_title(tr(STR_SWITCHING_ACTIVITY));
    char icon[192] = {0};
    if (off) {
        if (!theme_keyword_icon("power", icon, sizeof(icon)))
            snprintf(icon, sizeof(icon), "/opt/luadraws/appscommon/asset/home/power_icon.png");
    } else resolve_activity_icon_for_id(g_switching_target_id, act ? act->icon_id : 0, act ? act->icon : NULL,
                                      name, icon, sizeof(icon));
    bool drawn = icon[0] && ui_activity_mark(FB_WIDTH/2, SWITCH_ICON_Y, SWITCH_ICON_SIZE, icon);
    ui_label(12, drawn ? SWITCH_LABEL_Y : 78, 216, SWITCH_LABEL_H, name, ui_display_font(), RGB_WHITE, true);
    if (ui_steps_render()) return; /* the Hub says where it is; without that, an estimate: */

    rf_act_step_t steps[32];
    uint32_t total = 0;
    int count = build_combined_activity_sequence(g_active_activity_id, g_switching_target_id, steps, 32, &total);
    if (!total) total = g_switching_total_ms ? g_switching_total_ms : 2000;
    uint64_t elapsed = ms_since(get_monotonic_ms(), g_switching_start_ms);
    int step = 0;
    uint64_t end = 0;
    while (step + 1 < count && elapsed >= (end += steps[step].delay_ms)) step++;

    /* Time is only an estimate. A full bar must not imply the Hub is done. */
    int progress = elapsed >= total ? 100 : (int)(elapsed * 100 / total);
    /* Keep moving while the Hub finishes, even after its time estimate. */
    ui_progress(180, elapsed >= total ? -1 : progress, RGB_TEAL);
    const char *detail = count && steps[step].name[0] ? steps[step].name :
                         tr(off ? STR_PLEASE_WAIT : STR_CONFIGURING_DEVICES);
    /* remote_rf.c names these two steps in English, as it compares them with the Hub's names */
    if (strcmp(detail, "Stop old act") == 0) detail = tr(STR_STEP_STOP_OLD_ACT);
    else if (strcmp(detail, "Activity switched") == 0) detail = tr(STR_STEP_ACTIVITY_SWITCHED);
    ui_label(12, 192, 216, 48, detail, &g_font_main, RGB_TEAL, true);
    char timing[64], part[24] = "";
    if (count > 0) snprintf(part, sizeof(part), "%d / %d    ", step + 1, count);
    if (elapsed >= total) snprintf(timing, sizeof(timing), "%s%s", part, tr(STR_WAIT_FOR_HUB));
    else {
        unsigned tenths = (unsigned)((total - elapsed + 99) / 100);
        snprintf(timing, sizeof(timing), "%s~%u.%u s", part, tenths / 10, tenths % 10);
    }
    ui_label(10, 242, 220, 30, timing, g_theme.font_main_base, RGB_TEXT_MUTED, true);
    ui_label(10, 275, 220, 42, tr(STR_SCREEN_LOCKED_SWITCH), g_theme.font_main_base, RGB_TEXT_MUTED, true);
}
