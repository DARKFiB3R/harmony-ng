/* Verify per-activity opening pages and swipe order, including missing channels. */
#include "remote/remote_ui.h"
#include "remote/remote_input.h"
#include "remote/remote_config.h"
#include "remote/remote_fb.h"
#include "remote/remote_rf_sync.h"
#include "remote/remote_transition.h"
#include "remote/remote_ui_scroll.h"
#include "rf_proto.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void assert_order(const ui_view_t *expected, int count) {
    ui_view_t pages[3];
    assert(activity_page_order(pages) == count);
    for (int i = 0; i < count; i++) assert(pages[i] == expected[i]);
}

static void swipe(int dx, int dy) {
    g_touch_down_x = 120;
    g_touch_down_y = 170;
    handle_screen_touch_tap(120 + dx, 170 + dy);
}

static void assert_dots(int pages, int current) {
    int index;
    assert(activity_pages(&index) == pages && index == current);
}

int main(void) {
    g_touch_enabled = true;
    g_touch_sensitivity = 2;
    g_numpad_enabled = true;
    g_has_hub_config = true;
    g_rf_link_connected = true;
    g_key_hint_pending = false;
    g_activity_count = 1;
    strcpy(g_activities[0].id, "1");
    strcpy(g_activities[0].name, "Virgin TV");
    g_rf_activity_count = 2;
    strcpy(g_rf_activities[0].id, "1");
    strcpy(g_rf_activities[1].id, "2");
    strcpy(g_active_activity_id, "1");
    g_rf_activities[0].ui_flags = RF_ACT_FLAG_CHANNELS_FIRST | RF_ACT_FLAG_FAVORITES_ENABLED;

    const ui_view_t numpad_first[] = {VIEW_NUMPAD, VIEW_DEVICES};
    assert_order(numpad_first, 2);
    g_current_view = VIEW_ACTIVITIES;
    assert_dots(3, 0);
    g_touch_down_x = 120;
    g_touch_down_y = 170;
    assert(!handle_activity_page_swipe(105, 171));
    assert(handle_activity_page_swipe(99, 174));
    assert(g_current_view == VIEW_NUMPAD && numpad_is_for("1"));
    assert(g_screen_dirty);
    assert_dots(3, 1);
    screen_place_t number_pad = screen_place();
    swipe(-29, 15);
    assert(g_current_view == VIEW_DEVICES);
    assert_dots(3, 2);
    assert(transition_between(number_pad, screen_place()) == TRANSITION_PUSH);
    swipe(29, 15);
    assert(g_current_view == VIEW_NUMPAD);
    swipe(29, 8);
    assert(g_current_view == VIEW_ACTIVITIES);
    swipe(-18, 11);
    assert(g_current_view == VIEW_ACTIVITIES);
    swipe(-28, 29);
    assert(g_current_view == VIEW_ACTIVITIES);
    remote_follow_hub_activity("1");
    assert(g_current_view == VIEW_NUMPAD && numpad_is_for("1"));
    assert(!activity_step_page(-1));
    assert(activity_step_page(1) && g_current_view == VIEW_DEVICES);
    assert(!activity_step_page(1));

    g_rf_button_count = 1;
    strcpy(g_rf_buttons[0].context_id, "1");
    g_rf_buttons[0].context_type = RF_CTYPE_FAVORITE;
    const ui_view_t with_favorites[] = {VIEW_FAVORITES, VIEW_NUMPAD, VIEW_DEVICES};
    assert_order(with_favorites, 3);
    g_current_view = VIEW_ACTIVITIES;
    remote_follow_hub_activity("1");
    assert(g_current_view == VIEW_FAVORITES && favorites_is_for("1"));
    assert_dots(4, 1);
    screen_place_t favorites = screen_place();
    assert(activity_step_page(1) && g_current_view == VIEW_NUMPAD);
    assert_dots(4, 2);
    assert(transition_between(favorites, screen_place()) == TRANSITION_PUSH);
    assert(activity_step_page(-1) && g_current_view == VIEW_FAVORITES);
    assert(ui_go_back() && g_current_view == VIEW_ACTIVITIES);
    g_rf_activities[0].ui_flags |= RF_ACT_FLAG_NUMPAD_DISABLED;
    const ui_view_t favorites_only[] = {VIEW_FAVORITES, VIEW_DEVICES};
    assert_order(favorites_only, 2);

    strcpy(g_active_activity_id, "2");
    const ui_view_t default_order[] = {VIEW_DEVICES, VIEW_NUMPAD};
    assert_order(default_order, 2);
    remote_follow_hub_activity("2");
    assert(g_current_view == VIEW_DEVICES);

    /* A physical Off press uses the existing activity trigger. Highlight follows the Hub. */
    strcpy(g_active_activity_id, "1");
    g_current_view = VIEW_ACTIVITIES;
    g_home_layout = HOME_LAYOUT_GRID;
    init_act_triggers();
    int x, y, w, h;
    activity_slot_rect(0, &x, &y, &w, &h);
    render_activities_screen();
    assert(g_backbuffer[(y + 1) * FB_WIDTH + x + 1] == RGB_GREEN);
    assert(!remote_key_down(linux_to_harmony_rf_key(116)));
    assert(g_is_switching_activity && !strcmp(g_switching_target_id, "-1"));
    assert(!strcmp(g_active_activity_id, "1"));
    rf_frame_t frame;
    uint8_t payload[25] = "-1";
    payload[24] = RF_ACT_SYNC_COMPLETE;
    rf_build_frame(&frame, 1, RF_MSG_ACTIVITY_SYNC, 10, 0, payload, sizeof(payload));
    handle_hub_frame_remote(&frame);
    assert(!g_is_switching_activity && !strcmp(g_active_activity_id, "-1"));
    assert(g_current_view == VIEW_ACTIVITIES && g_selected_activity == 0);
    memset(g_backbuffer, 0, FB_SIZE);
    render_activities_screen();
    assert(g_backbuffer[(y + 1) * FB_WIDTH + x + 1] == RGB_CARD);
    assert_dots(1, 0);
    swipe(-29, 0);
    assert(g_current_view == VIEW_ACTIVITIES);

    /* Holding the same touch against the edge must respond as soon as it reverses. */
    g_activity_count = ACT_GRID_COLS * ACT_GRID_ROWS + 1;
    home_scroll_touch_down(110, 100, 10);
    assert(home_scroll_touch_move(110, 300, 45));
    int edge = home_scroll_offset();
    assert(edge > 0);
    assert(home_scroll_touch_move(110, 280, 55));
    assert(home_scroll_offset() < edge);
    assert(home_scroll_touch_move(110, 60, 85) && home_scroll_offset() < 0);
    assert(home_scroll_touch_move(110, 125, 100) && home_scroll_offset() > -60);
    home_scroll_cancel();
    puts("[+] Activity opening pages, swipe order, dots, transitions and Off highlight verified");
    return 0;
}
