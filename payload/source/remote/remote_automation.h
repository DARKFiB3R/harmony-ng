#ifndef HARMONY_REMOTE_AUTOMATION_H
#define HARMONY_REMOTE_AUTOMATION_H

#include <stdbool.h>
#include <stdint.h>
#include <sys/select.h>

/* All functions except the power-state flag run on remote_ui's main thread. */
void remote_automation_init(void (*cancel)(bool touch, int key));
void remote_automation_select(fd_set *fds, int *max_fd, struct timeval *timeout);
void remote_automation_poll(const fd_set *fds, uint64_t now_ms);
void remote_automation_shutdown(void);

void remote_automation_touch_down(int x, int y);
void remote_automation_touch_move(void);
void remote_automation_touch_up(int x, int y, bool accepted);
bool remote_automation_key(int code, int value, bool capacitive, bool accepted);
void remote_automation_input_lost(void);

#endif
