#ifndef HARMONY_HUB_MQTT_TOPICS_H
#define HARMONY_HUB_MQTT_TOPICS_H

#include "mqtt_client.h"

/* The topics the Hub takes commands on (docs/MQTT.md): <base>/cmd, <base>/ir/raw,
 * <base>/device_state/report, the aliases under <base>, harmony/ir/pronto and
 * <discovery prefix>/status. hub_mqtt.c registers them with mqtt_subscribe(); the remote plugin
 * gateway refuses every topic the client is subscribed to (mqtt_topic_subscribed()), so the two
 * lists cannot drift apart.
 * on_state_report and on_alias get as user data the POST route that does the same as the topic: who
 * may use the route may use the topic. NULL for <discovery prefix>/status, which is no command. */
void hub_mqtt_subscribe_own_topics(const char *base, const char *discovery_prefix, mqtt_msg_cb on_cmd,
                                   mqtt_msg_cb on_state_report, mqtt_msg_cb on_alias);

#endif
