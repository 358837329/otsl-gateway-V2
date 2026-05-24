#ifndef OTSL_HOME_DEVICE_TYPES_H
#define OTSL_HOME_DEVICE_TYPES_H

#include "otsl_types.h"

struct home_device_info {
    char device_id[OTSL_DEVICE_ID_MAX];
    char gateway_id[32];
    char product_key[64];
    char profile_id[64];
    char protocol[16];
    int online;
    int64_t last_seen;
    int64_t last_updated;
};

#endif
