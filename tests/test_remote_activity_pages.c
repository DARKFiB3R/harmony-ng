/* Verify per-activity opening pages and swipe order, including missing channels. */
#include "remote/remote_ui.h"
#include "rf_proto.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void assert_order(const ui_view_t *expected, int count) {
    ui_view_t pages[3];
    assert(activity_page_order(pages) == count);
    for (int i = 0; i < count; i++) assert(pages[i] == expected[i]);
}

int main(void) {
    g_numpad_enabled = true;
    g_has_hub_config = true;
    g_rf_activity_count = 2;
    strcpy(g_rf_activities[0].id, "1");
    strcpy(g_rf_activities[1].id, "2");
    strcpy(g_active_activity_id, "1");
    g_rf_activities[0].ui_flags = RF_ACT_FLAG_CHANNELS_FIRST | RF_ACT_FLAG_FAVORITES_ENABLED;

    const ui_view_t numpad_first[] = {VIEW_NUMPAD, VIEW_DEVICES};
    assert_order(numpad_first, 2);
    g_current_view = VIEW_ACTIVITIES;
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
    assert(activity_step_page(1) && g_current_view == VIEW_NUMPAD);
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
    puts("[+] Requested opening page, fallback, swipe order and default verified");
    return 0;
}
