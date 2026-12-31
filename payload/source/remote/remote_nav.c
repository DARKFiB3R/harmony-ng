/* Going back one screen, by the Back key or a left-to-right swipe. Screens have no
 * Back rows: a confirmation goes back to its page, a Settings page to the categories, a
 * select's options to its device, a device to the device list (one opened from an activity's card:
 * to that card) and the gesture screen to the activity screen. The main pages go back one at a
 * time, in the order of the status bar's dots. */
#include "remote_ui.h"
#include "remote_rf.h"
#include "remote_transition.h"
#include "remote_plugin_app.h"

#include <string.h>

/* Follow the same page list that draws the dots and previews a swipe in progress. */
static bool step_page(int direction) {
    ui_view_t pages[TOP_NAV_MAX];
    int cur;
    int count = ui_top_nav_pages(pages, TOP_NAV_MAX, &cur);
    int next = cur < 0 ? 0 : cur + direction;
    if (next < 0 || next >= count) return false;

    if (g_current_view == VIEW_ACTIVITIES) ui_clear_activity_confirm();
    switch (pages[next]) {
        case VIEW_DEVICE_BROWSER: open_device_browser(); break;
        case VIEW_FAVORITES: return favorites_open();
        case VIEW_NUMPAD: return numpad_open();
        case VIEW_ACTIVITIES:
        case VIEW_PAGE_2:
        case VIEW_PAGE_3:
        case VIEW_PAGE_4:         home_open_page(pages[next]); break;
        case VIEW_APP: return app_page_open();
        case VIEW_DEVICES:
            if (g_current_view == VIEW_ACTIVITIES || g_current_view == VIEW_APP)
                return ui_open_running_activity();
            g_current_view = VIEW_DEVICES;
            break;
        case VIEW_SETTINGS:
            g_current_view = VIEW_SETTINGS;
            if (direction > 0) {
                g_settings_subview = SETTINGS_VIEW_CATEGORIES;
                g_selected_sub_item = 0;
            }
            break;
        default: g_current_view = pages[next]; break;
    }
    return true;
}

bool ui_go_forward(void) {
    if (g_current_view == VIEW_DEVICE_BROWSER && device_browser_in_sub()) return false;
    switch (g_current_view) {
        case VIEW_ACTIVITIES:
        case VIEW_APP:
        case VIEW_DEVICES:
        case VIEW_NUMPAD:
        case VIEW_FAVORITES:
        case VIEW_DEVICE_BROWSER:
        case VIEW_NOT_PAIRED:
            if (!step_page(1)) return false;
            transition_hint_forward();
            return true;
        default:
            return false;
    }
}

static bool go_back(void) {
    switch (g_current_view) {
        case VIEW_ACTIVITIES:
            return home_page_index(ui_current_page()) > 0 && step_page(-1);
        case VIEW_APP:
            return step_page(-1);
        case VIEW_DEVICE_BROWSER:
            if (!device_browser_in_sub()) return step_page(-1);
            device_browser_back();
            return true;
        case VIEW_DEVICES:
            if (activity_swipe_order() && remote_activity_running()) return step_page(-1);
            if (!app_page_open()) home_open_page(home_last_page());
            return true;
        case VIEW_FAVORITES:
            if (activity_swipe_order()) return step_page(-1);
            if (!numpad_open()) g_current_view = VIEW_DEVICES;
            return true;
        case VIEW_NUMPAD:
            if (activity_swipe_order()) return step_page(-1);
            g_current_view = VIEW_DEVICES;
            return true;
        case VIEW_GESTURES:
            g_current_view = VIEW_DEVICES;
            return true;
        case VIEW_PAIRING:
            if (unpair_prompt_open()) {
                g_unpair_step = UNPAIR_OFF;
            } else if (!is_remote_paired()) {
                g_current_view = VIEW_NOT_PAIRED;
            } else {
                g_current_view = VIEW_SETTINGS;
                g_settings_subview = SETTINGS_VIEW_SYSTEM;
                g_selected_sub_item = 0;
            }
            g_selected_pair_opt = 0;
            return true;
        case VIEW_SETTINGS:
            return settings_go_back() || step_page(-1);
        default:
            return false;
    }
}

bool ui_go_back(void) {
    if (!go_back()) return false;
    transition_hint_back();
    return true;
}
