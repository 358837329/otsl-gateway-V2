#define MODULE_NAME "RUNTIME"
#include "cloud_mqtt/mqtt_client.h"
int mqtt_client_init(const char *broker, int port, const char *client_id)
{ (void)broker; (void)port; (void)client_id; return 0; }
int mqtt_client_publish(const char *topic, const char *payload)
{ (void)topic; (void)payload; return 0; }
int mqtt_client_subscribe(const char *topic)
{ (void)topic; return 0; }
