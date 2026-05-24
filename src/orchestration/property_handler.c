#define MODULE_NAME "RUNTIME"
#include "orchestration/property_handler.h"
#include "orchestration/cloud_sync_manager.h"
#include "device_query_service/device_query_service.h"
#include "local_device_manager/local_device_manager.h"
#include "otsl/mapping_pool.h"
#include "otsl/cap_id_map.h"
#include "otsl/zigbee_builder.h"
#include "otsl/uart_builder.h"
#include "log.h"
#include <string.h>

int property_handler_init(void)
{
    LOG_I("property_handler_init done");
    return OTSL_OK;
}

int property_handler_set(const char *device_id, const char *pid,
                         cJSON *value)
{
    if (!device_id || !pid || !value) return OTSL_ERR_UNKNOWN;

    if (!ldm_has_device(device_id)) {
        LOG_W("property_handler device not local device_id=%s", device_id);
        return OTSL_ERR_DEVICE_NOT_FOUND;
    }

    cap_id_t cap_id;
    int rc = cap_id_map_pid_to_capid(pid, &cap_id);
    if (rc != OTSL_OK) {
        LOG_W("property_handler unknown pid pid=%s", pid);
        return OTSL_ERR_UNSUPPORTED_CAP;
    }

    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strncpy(ep.device_id, device_id, OTSL_DEVICE_ID_MAX - 1);

    struct local_device_info info;
    if (ldm_get_device_info(device_id, &info) == OTSL_OK) {
        ep.endpoint = (uint8_t)info.endpoint;
        if (strcmp(info.protocol, "zigbee") == 0) ep.protocol = OTSL_PROTO_ZIGBEE;
        else                                      ep.protocol = OTSL_PROTO_UART;
    }

    int source = OTSL_RESOLVE_NONE;
    const struct otsl_mapping *m = mapping_pool_resolve(&ep, cap_id, &source);
    if (!m) {
        LOG_E("property_handler no mapping device_id=%s pid=%s cap_id=%u",
              device_id, pid, cap_id);
        return OTSL_ERR_NO_MAPPING;
    }

    LOG_I("property_handler set device_id=%s pid=%s cap_id=%u mapping_id=%s "
          "source=%d",
          device_id, pid, cap_id, m->mapping_id, source);

    uint8_t frame[OTSL_FRAME_MAX];
    int flen = 0;

    if (m->protocol == OTSL_PROTO_ZIGBEE) {
        rc = zigbee_builder_build((struct otsl_mapping *)m, &ep,
                                  value, frame, &flen);
    } else {
        rc = uart_builder_build((struct otsl_mapping *)m, &ep,
                                value, frame, &flen);
    }

    if (rc != OTSL_OK) {
        LOG_E("property_handler build frame failed device_id=%s pid=%s",
              device_id, pid);
        return OTSL_ERR_SEND_FAILED;
    }

    char *val_str = cJSON_PrintUnformatted(value);
    ldm_update_state(device_id, pid, val_str, !csm_is_connected());
    cJSON_free(val_str);

    (void)flen;

    LOG_I("property_handler set success device_id=%s pid=%s value=%d protocol=%s",
          device_id, pid,
          cJSON_IsTrue(value) ? 1 : (cJSON_IsFalse(value) ? 0 : (int)cJSON_GetNumberValue(value)),
          m->protocol == OTSL_PROTO_ZIGBEE ? "zigbee" : "uart");

    return OTSL_OK;
}
