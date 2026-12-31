#include "hub_mqtt_topics.h"

#include <stdio.h>

void hub_mqtt_subscribe_own_topics(const char *base, const char *discovery_prefix, mqtt_msg_cb on_cmd,
                                   mqtt_msg_cb on_state_report, mqtt_msg_cb on_alias) {
    char t[256];
    snprintf(t, sizeof(t), "%s/cmd", base);
    mqtt_subscribe(t, on_cmd, NULL);
    snprintf(t, sizeof(t), "%s/device_state/report", base);
    mqtt_subscribe(t, on_state_report, (void *)"/api/device-state");
    snprintf(t, sizeof(t), "%s/ir/raw", base);
    mqtt_subscribe(t, on_cmd, NULL);
    static const struct {
        const char *topic, *route;
    } aliases[] = {
        { "activity/set", "/api/activity" },     { "send_command", "/api/ir-send" },
        { "command/#", "/api/ir-send" },         { "sync", "/api/sync" },
        { "remote/+/sleep", "/api/rf/sleep" },   { "remote/sleep", "/api/rf/sleep" },
        { "sleep_timer/set", "/api/sleep-timer" }, { "led/set", "/api/settings" },
    };
    for (size_t i = 0; i < sizeof(aliases) / sizeof(aliases[0]); i++) {
        snprintf(t, sizeof(t), "%s/%s", base, aliases[i].topic);
        mqtt_subscribe(t, on_alias, (void *)aliases[i].route);
    }
    mqtt_subscribe("harmony/ir/pronto", on_alias, (void *)"/api/ir-send");
    snprintf(t, sizeof(t), "%s/status", discovery_prefix);
    mqtt_subscribe(t, on_alias, NULL);
}
