#ifndef OTSL_LOCAL_DEVICE_TYPES_H
#define OTSL_LOCAL_DEVICE_TYPES_H

#include "otsl_types.h"

struct local_device_info {
    char device_id[OTSL_DEVICE_ID_MAX];
    char product_key[64];
    char profile_id[64];
    char protocol[16];
    int endpoint;
    char fw_version[32];
    int online;
    int64_t last_seen;
    int64_t created_at;
    int64_t updated_at;
};

#endif
