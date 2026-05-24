#ifndef OTSL_CROSS_GATEWAY_CONTROLLER_H
#define OTSL_CROSS_GATEWAY_CONTROLLER_H

#include "cJSON.h"

int cgc_init(const char *local_gateway_id, const char *local_ip, int http_port);
int cgc_control_remote(const char *target_device_id, const char *pid,
                       cJSON *value, char *out_error, int out_error_size);

#endif
