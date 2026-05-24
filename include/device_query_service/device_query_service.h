#ifndef OTSL_DEVICE_QUERY_SERVICE_H
#define OTSL_DEVICE_QUERY_SERVICE_H

#include "otsl_types.h"

int dqs_init(void);

int dqs_get_device_state(const char *device_id, const char *pid,
                         char *out_value, int out_size);

int dqs_is_local(const char *device_id);

int dqs_get_device_info(const char *device_id,
                        char *out_gateway_or_type, int out_size,
                        int *out_is_local);

int dqs_get_all_device_ids(char out_ids[][OTSL_DEVICE_ID_MAX],
                           int max_count, int *out_count);

#endif
