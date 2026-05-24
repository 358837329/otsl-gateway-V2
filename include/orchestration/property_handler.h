#ifndef OTSL_PROPERTY_HANDLER_H
#define OTSL_PROPERTY_HANDLER_H

#include "cJSON.h"

int property_handler_set(const char *device_id, const char *pid,
                         cJSON *value);

int property_handler_init(void);

#endif
