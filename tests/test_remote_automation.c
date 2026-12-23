/* Exercise the production local-socket protocol and its receipt/lease state
 * machine. Kernel evdev grab and key capabilities are mocked via ioctl. */
#define _GNU_SOURCE
#include "remote_automation.h"
#include "remote_automation_protocol.h"
#include "remote_state.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static bool touch_grab, button_grab, refuse_button_grab;
static int cancellations;
static uint64_t now_ms = 10000;

int __wrap_ioctl(int fd, unsigned long request, ...) {
    va_list ap;
    va_start(ap, request);
    if (request == EVIOCGRAB) {
        int on = va_arg(ap, int);
        va_end(ap);
        bool *grab = fd == g_touch_fd ? &touch_grab : &button_grab;
        if (fd == g_btn_fd && on && refuse_button_grab) { errno = EBUSY; return -1; }
        *grab = on != 0;
        return 0;
    }
    void *arg = va_arg(ap, void *);
    va_end(ap);
    if (request == EVIOCGKEY((KEY_MAX + 8) / 8)) {
        memset(arg, 0, (KEY_MAX + 8) / 8);
        return 0;
    }
    if (request == EVIOCGBIT(EV_KEY, (KEY_MAX + 8) / 8)) {
        memset(arg, 0xff, (KEY_MAX + 8) / 8);
        return 0;
    }
    if (request == EVIOCGABS(ABS_PRESSURE)) {
        memset(arg, 0, sizeof(struct input_absinfo));
        return 0;
    }
    errno = ENOTTY;
    return -1;
}

int __real_getsockopt(int fd, int level, int optname, void *value, socklen_t *len);
int __wrap_getsockopt(int fd, int level, int optname, void *value, socklen_t *len) {
    int rc = __real_getsockopt(fd, level, optname, value, len);
    if (!rc && level == SOL_SOCKET && optname == SO_PEERCRED)
        ((struct ucred *)value)->uid = 0; /* allow the unprivileged test process, never production */
    return rc;
}

static void cancelled(bool touch, int key) {
    (void)touch; (void)key;
    cancellations++;
}

static void pump(void) {
    fd_set fds;
    FD_ZERO(&fds);
    int max_fd = -1;
    struct timeval tv = {0, 0};
    remote_automation_select(&fds, &max_fd, &tv);
    assert(select(max_fd + 1, &fds, NULL, NULL, &tv) >= 0);
    remote_automation_poll(&fds, ++now_ms);
}

static int open_client(void) {
    int fd = socket(AF_UNIX, SOCK_SEQPACKET, 0);
    assert(fd >= 0);
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    memcpy(address.sun_path + 1, REMOTE_AUTOMATION_SOCKET, sizeof(REMOTE_AUTOMATION_SOCKET) - 1);
    socklen_t len = offsetof(struct sockaddr_un, sun_path) + sizeof(REMOTE_AUTOMATION_SOCKET);
    assert(connect(fd, (struct sockaddr *)&address, len) == 0);
    pump();
    return fd;
}

static void command(int fd, unsigned op, int a, int b, int c, int d, unsigned rf, const char *expected) {
    remote_automation_request_t r = {REMOTE_AUTOMATION_VERSION, op, a, b, c, d, rf};
    assert(send(fd, &r, sizeof(r), 0) == sizeof(r));
    pump();
    char reply[REMOTE_AUTOMATION_REPLY_MAX];
    ssize_t n = recv(fd, reply, sizeof(reply) - 1, MSG_DONTWAIT);
    assert(n > 0);
    reply[n] = 0;
    printf("%s\n", reply);
    assert(strstr(reply, expected));
}

int main(void) {
    g_touch_fd = open("/dev/null", O_RDONLY | O_NONBLOCK);
    g_btn_fd = open("/dev/null", O_RDONLY | O_NONBLOCK);
    assert(g_touch_fd >= 0 && g_btn_fd >= 0);
    g_screen_on = g_touch_enabled = g_cap_buttons_enabled = true;
    g_key_hint_pending = false;
    g_screen_dirty = false;
    remote_automation_init(cancelled);

    /* A failed second grab rolls back the first. */
    int fd = open_client();
    refuse_button_grab = true;
    command(fd, RA_ACQUIRE, 0, 0, 0, 0, 0, "grab_failed");
    assert(!touch_grab && !button_grab && !g_input_automation_active);
    refuse_button_grab = false;
    command(fd, RA_ACQUIRE, 0, 0, 0, 0, 0, "\"status\":\"acquired\"");
    assert(touch_grab && button_grab && g_input_automation_active);

    /* A second controller cannot acquire while the first owns the session. */
    int other = open_client();
    char denied[128];
    assert(recv(other, denied, sizeof(denied), MSG_DONTWAIT) > 0);
    close(other);
    assert(touch_grab && button_grab);

    /* A jump selects a destination, renders only that page and produces no
     * contact/key receipt. A modal or an invalid destination is refused. */
    command(fd, RA_JUMP, RA_DEST_PREFERENCES, 0, 0, 0, 0, "\"status\":\"jumped\"");
    assert(g_current_view == VIEW_SETTINGS && g_settings_subview == SETTINGS_VIEW_ACTIVITIES);
    command(fd, RA_JUMP, RA_DEST_POWER, 0, 0, 0, 0, "\"settings_page\":\"power\"");
    g_menu_open = true;
    command(fd, RA_JUMP, RA_DEST_ACTIVITIES, 0, 0, 0, 0, "modal_active");
    assert(g_current_view == VIEW_SETTINGS && g_settings_subview == SETTINGS_VIEW_POWER);
    g_menu_open = false;
    command(fd, RA_JUMP, 999, 0, 0, 0, 0, "destination_unavailable");
    command(fd, RA_JUMP, RA_DEST_DEVICE, 999, 0, 0, 0, "destination_unavailable");
    command(fd, RA_JUMP, RA_DEST_ACTIVITIES, 0, 0, 0, 0, "\"view\":\"activities\"");
    command(fd, RA_JUMP, RA_DEST_DEVICES, 0, 0, 0, 0, "\"view\":\"devices\"");
    command(fd, RA_JUMP, RA_DEST_ACTIVITIES, 0, 0, 0, 0, "\"jump_target\":1");

    command(fd, RA_BEGIN_TOUCH, 10, 20, 100, 120, 0, "\"status\":\"armed\"");
    remote_automation_touch_down(10, 20);
    remote_automation_touch_move();
    remote_automation_touch_up(100, 120, true);
    command(fd, RA_FINISH, 2, 0, 0, 0, 0, "\"status\":\"verified\"");

    /* A potentially RF-producing key requires opt-in at the firmware too. */
    g_current_view = VIEW_ACTIVITIES;
    command(fd, RA_BEGIN_KEY, 115, 0, 0, 0, 0, "rf_permission_required");
    g_current_view = VIEW_SETTINGS;
    g_settings_subview = SETTINGS_VIEW_CATEGORIES;
    g_selected_category = 2;
    g_selected_sub_item = 5;
    command(fd, RA_STATE, 0, 0, 0, 0, 0, "\"settings_selection\":2");
    g_settings_subview = SETTINGS_VIEW_DISPLAY;
    command(fd, RA_STATE, 0, 0, 0, 0, 0, "\"settings_selection\":5");
    g_settings_subview = SETTINGS_VIEW_CATEGORIES;
    command(fd, RA_BEGIN_KEY, 74, 0, 0, 0, 0, "\"status\":\"armed\"");
    assert(remote_automation_key(74, 1, false, true));
    assert(remote_automation_key(74, 0, false, true));
    command(fd, RA_FINISH, 0, 0, 0, 0, 0, "\"status\":\"verified\"");

    /* Recheck local-only key handling if the context changes. */
    command(fd, RA_BEGIN_KEY, 74, 0, 0, 0, 0, "\"status\":\"armed\"");
    g_current_view = VIEW_ACTIVITIES;
    assert(!remote_automation_key(74, 1, false, true));
    command(fd, RA_FINISH, 0, 0, 0, 0, 0, "input_mismatch");
    assert(!touch_grab && !button_grab && !g_input_automation_active);
    close(fd);

    /* Failed touch verification cannot report success or keep the lease. */
    fd = open_client();
    command(fd, RA_ACQUIRE, 0, 0, 0, 0, 0, "acquired");
    command(fd, RA_BEGIN_TOUCH, 10, 20, 100, 120, 0, "armed");
    remote_automation_touch_down(11, 20);
    remote_automation_touch_up(100, 120, true);
    command(fd, RA_FINISH, 1, 0, 0, 0, 0, "input_mismatch");
    assert(!touch_grab && !button_grab && !g_input_automation_active);
    close(fd);

    /* Disconnect mid-action invokes cancellation and releases the devices. */
    fd = open_client();
    command(fd, RA_ACQUIRE, 0, 0, 0, 0, 0, "acquired");
    command(fd, RA_BEGIN_TOUCH, 10, 20, 10, 20, 0, "armed");
    remote_automation_touch_down(10, 20);
    int before = cancellations;
    close(fd);
    pump();
    assert(cancellations == before + 1 && !touch_grab && !button_grab);

    /* Explicit release and the renewable lease both clear the grabs. */
    fd = open_client();
    command(fd, RA_ACQUIRE, 0, 0, 0, 0, 0, "acquired");
    now_ms += 55000;
    command(fd, RA_STATE, 0, 0, 0, 0, 0, "\"grabbed\":true");
    now_ms += 10000;
    pump();
    assert(touch_grab && button_grab);
    now_ms += REMOTE_AUTOMATION_LEASE_MS;
    pump();
    assert(!touch_grab && !button_grab && !g_input_automation_active);
    close(fd);
    fd = open_client();
    command(fd, RA_ACQUIRE, 0, 0, 0, 0, 0, "acquired");
    command(fd, RA_RELEASE, 0, 0, 0, 0, 0, "\"grabbed\":false");
    assert(!touch_grab && !button_grab);
    close(fd);

    remote_automation_shutdown();
    close(g_touch_fd);
    close(g_btn_fd);
    puts("[+] remote automation: socket ownership, receipts, RF guard, rollback and lease expiry passed");
    return 0;
}
