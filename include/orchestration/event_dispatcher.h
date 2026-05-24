#ifndef OTSL_EVENT_DISPATCHER_H
#define OTSL_EVENT_DISPATCHER_H

#include "cJSON.h"

typedef void (*event_callback_t)(const char *device_id, const char *pid,
                                 const char *value_json, int endpoint);

int event_dispatcher_init(void);

int event_dispatcher_dispatch(const char *device_id, const char *pid,
                              cJSON *value, int endpoint);

void event_dispatcher_set_callback(event_callback_t cb);

#endif
