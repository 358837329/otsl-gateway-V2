#define MODULE_NAME "RUNTIME"
#include "orchestration/cloud_sync_manager.h"
#include "local_device_manager/local_device_manager.h"
#include "log.h"

static int               s_connected;
static csm_publish_cb_t  s_publish_cb;
static csm_discover_cb_t s_discover_cb;

int csm_init(void)
{
    s_connected   = 0;
    s_publish_cb  = NULL;
    s_discover_cb = NULL;
    LOG_I("csm_init done");
    return OTSL_OK;
}

int csm_set_cloud_connected(int connected)
{
    int was_connected = s_connected;
    s_connected = connected;

    LOG_I("csm cloud connected=%d was=%d", connected, was_connected);

    if (connected && !was_connected) {
        csm_flush_pending_discoveries();
        csm_sync_pending();
    }

    return OTSL_OK;
}

int csm_is_connected(void)
{
    return s_connected;
}

void csm_set_publish_callback(csm_publish_cb_t cb)
{
    s_publish_cb = cb;
}

void csm_set_discover_callback(csm_discover_cb_t cb)
{
    s_discover_cb = cb;
}

int csm_flush_pending_discoveries(void)
{
    if (!s_connected) {
        LOG_D("csm_flush_pending_discoveries skipped (offline)");
        return 0;
    }

    if (!s_discover_cb) {
        LOG_W("csm_flush_pending_discoveries no discover callback set");
        return 0;
    }

    int flushed = ldm_flush_pending_discoveries(
        (ldm_discover_callback_t)(intptr_t)s_discover_cb);
    return flushed;
}

int csm_sync_pending(void)
{
    if (!s_connected) {
        LOG_D("csm sync_pending skipped (offline)");
        return OTSL_OK;
    }

    int synced = ldm_sync_pending(
        (ldm_sync_callback_t)(intptr_t)s_publish_cb, 64);

    if (synced > 0) {
        LOG_I("csm sync_pending synced=%d", synced);
    }

    return OTSL_OK;
}
