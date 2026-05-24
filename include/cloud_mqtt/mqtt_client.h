#ifndef OTSL_MQTT_CLIENT_H
#define OTSL_MQTT_CLIENT_H

int mqtt_client_init(const char *broker, int port, const char *client_id);
int mqtt_client_publish(const char *topic, const char *payload);
int mqtt_client_subscribe(const char *topic);

#endif
