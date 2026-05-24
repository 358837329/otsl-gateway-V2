#define MODULE_NAME "PROTO_ZB"
#include "adapters/zigbee_adapter.h"
#include "orchestration/cloud_sync_manager.h"
#include "local_device_manager/local_device_manager.h"
#include "log.h"
#include <stdio.h>

static zigbee_device_discover_cb_t s_discover_cb;

int zigbee_adapter_init(void)
{
    s_discover_cb = NULL;
    LOG_I("zigbee_adapter_init done");
    return 0;
}

int zigbee_adapter_send(const uint8_t *frame, int len)
{
    (void)frame;
    (void)len;
    LOG_D("zigbee_adapter_send stub len=%d", len);
    return -1;
}

void zigbee_adapter_set_discover_callback(zigbee_device_discover_cb_t cb)
{
    s_discover_cb = cb;
}

void zigbee_adapter_simulate_new_device(const char *modelid, const char *mac,
                                        const char *vendor, uint16_t short_addr)
{
    LOG_I("zigbee_adapter new device detected modelid=%s mac=%s vendor=%s addr=0x%04X",
          modelid ? modelid : "?", mac ? mac : "?", vendor ? vendor : "?", short_addr);

    if (s_discover_cb) {
        s_discover_cb(modelid, mac, vendor, short_addr);
    }
}
