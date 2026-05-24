#define MODULE_NAME "DEVICE"
#include "device_query_service/device_query_service.h"
#include "local_device_manager/local_device_manager.h"
#include "home_device_manager/home_device_manager.h"
#include "log.h"
#include <string.h>

int dqs_init(void)
{
    return OTSL_OK;
}

int dqs_is_local(const char *device_id)
{
    return ldm_has_device(device_id);
}

int dqs_get_device_state(const char *device_id, const char *pid,
                         char *out_value, int out_size)
{
    if (ldm_has_device(device_id)) {
        return ldm_get_state(device_id, pid, out_value, out_size);
    }

    if (hdm_has_device(device_id)) {
        return hdm_get_device_state(device_id, pid, out_value, out_size);
    }

    return OTSL_ERR_DEVICE_NOT_FOUND;
}

int dqs_get_device_info(const char *device_id,
                        char *out_gateway_or_type, int out_size,
                        int *out_is_local)
{
    if (ldm_has_device(device_id)) {
        if (out_is_local) *out_is_local = 1;
        if (out_gateway_or_type && out_size > 0) {
            strncpy(out_gateway_or_type, "local", (size_t)(out_size - 1));
            out_gateway_or_type[out_size - 1] = '\0';
        }
        return OTSL_OK;
    }

    struct home_device_info info;
    if (hdm_get_device_info(device_id, &info) == OTSL_OK) {
        if (out_is_local) *out_is_local = 0;
        if (out_gateway_or_type && out_size > 0) {
            size_t cp = strlen(info.gateway_id);
            if (cp >= (size_t)out_size) cp = (size_t)(out_size - 1);
            memcpy(out_gateway_or_type, info.gateway_id, cp);
            out_gateway_or_type[cp] = '\0';
        }
        return OTSL_OK;
    }

    return OTSL_ERR_DEVICE_NOT_FOUND;
}

int dqs_get_all_device_ids(char out_ids[][OTSL_DEVICE_ID_MAX],
                           int max_count, int *out_count)
{
    int local_count = 0;
    int home_count  = 0;
    char local_ids[128][OTSL_DEVICE_ID_MAX];
    char home_ids[128][OTSL_DEVICE_ID_MAX];

    ldm_get_all_device_ids(local_ids, 128, &local_count);
    hdm_get_all_device_ids(home_ids, 128, &home_count);

    int total = 0;
    for (int i = 0; i < local_count && total < max_count; i++) {
        size_t cp = strlen(local_ids[i]);
        if (cp >= (size_t)OTSL_DEVICE_ID_MAX) cp = (size_t)(OTSL_DEVICE_ID_MAX - 1);
        memcpy(out_ids[total], local_ids[i], cp);
        out_ids[total][cp] = '\0';
        total++;
    }

    for (int i = 0; i < home_count && total < max_count; i++) {
        int dup = 0;
        for (int j = 0; j < local_count; j++) {
            if (strcmp(home_ids[i], local_ids[j]) == 0) { dup = 1; break; }
        }
        if (!dup) {
            size_t cp = strlen(home_ids[i]);
            if (cp >= (size_t)OTSL_DEVICE_ID_MAX) cp = (size_t)(OTSL_DEVICE_ID_MAX - 1);
            memcpy(out_ids[total], home_ids[i], cp);
            out_ids[total][cp] = '\0';
            total++;
        }
    }

    if (out_count) *out_count = total;
    return OTSL_OK;
}
