#define MODULE_NAME "RUNTIME"
#include "orchestration/event_dispatcher.h"
#include "local_device_manager/local_device_manager.h"
#include "log.h"
#include <stdlib.h>
#include <string.h>

static event_callback_t s_event_cb;

int event_dispatcher_init(void)
{
    s_event_cb = NULL;
    return OTSL_OK;
}

void event_dispatcher_set_callback(event_callback_t cb)
{
    s_event_cb = cb;
}

int event_dispatcher_dispatch(const char *device_id, const char *pid,
                              cJSON *value, int endpoint)
{
    if (!device_id || !pid) return OTSL_ERR_UNKNOWN;

    char *val_str = NULL;
    if (cJSON_IsString(value)) {
        val_str = strdup(value->valuestring);
    } else {
        val_str = cJSON_PrintUnformatted(value);
    }

    if (val_str) {
        ldm_update_state(device_id, pid, val_str, 1);
    }

    LOG_I("event_dispatcher dispatch device_id=%s pid=%s value=%s ep=%d",
          device_id, pid, val_str ? val_str : "null", endpoint);

    if (s_event_cb) {
        s_event_cb(device_id, pid, val_str ? val_str : "null", endpoint);
    }

    if (val_str) {
        if (cJSON_IsString(value)) free(val_str);
        else                       cJSON_free(val_str);
    }

    return OTSL_OK;
}
