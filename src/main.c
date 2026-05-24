#define MODULE_NAME "CORE"
#include "db_core.h"
#include "db_schema.h"
#include "otsl/cap_id_map.h"
#include "otsl/mapping_pool.h"
#include "otsl/config_validator.h"
#include "local_device_manager/local_device_manager.h"
#include "home_device_manager/home_device_manager.h"
#include "device_query_service/device_query_service.h"
#include "orchestration/property_handler.h"
#include "orchestration/event_dispatcher.h"
#include "orchestration/cloud_sync_manager.h"
#include "adapters/zigbee_adapter.h"
#include "adapters/uart_adapter.h"
#include "cloud_mqtt/mqtt_client.h"
#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

static volatile int s_running = 1;
static sqlite3 *s_db = NULL;

static void sig_handler(int sig)
{
    (void)sig;
    s_running = 0;
}

static void on_zigbee_discover(const char *modelid, const char *mac,
                               const char *vendor, uint16_t short_addr)
{
    if (csm_is_connected()) {
        char payload[256];
        snprintf(payload, sizeof(payload),
                 "{\"modelid\":\"%s\",\"mac\":\"%s\",\"vendor\":\"%s\","
                 "\"short_addr\":\"0x%04X\",\"protocol\":\"zigbee\"}",
                 modelid ? modelid : "",
                 mac ? mac : "",
                 vendor ? vendor : "",
                 short_addr);
        mqtt_client_publish("v1/GW-001/up/device/discover", payload);
    } else {
        char sa[16];
        snprintf(sa, sizeof(sa), "0x%04X", short_addr);
        ldm_add_pending_discovery(modelid, mac, vendor, sa, "zigbee");
    }
}

static void on_event_mqtt(const char *device_id, const char *pid,
                          const char *value_json, int endpoint)
{
    char topic[128];
    char payload[384];
    snprintf(topic, sizeof(topic), "v1/GW-001/up/device/state");
    snprintf(payload, sizeof(payload),
             "{\"device_id\":\"%s\",\"pid\":\"%s\",\"value\":%s,"
             "\"endpoint\":%d}",
             device_id, pid, value_json, endpoint);
    mqtt_client_publish(topic, payload);
}

static void on_csm_state_publish(const char *device_id, const char *pid,
                                 const char *value_json, int64_t timestamp)
{
    char topic[128];
    char payload[384];
    snprintf(topic, sizeof(topic), "v1/GW-001/up/device/state");
    snprintf(payload, sizeof(payload),
             "{\"device_id\":\"%s\",\"pid\":\"%s\",\"value\":%s,"
             "\"timestamp\":%lld}",
             device_id, pid, value_json, (long long)timestamp);
    mqtt_client_publish(topic, payload);
}

static void on_csm_discover_publish(const char *modelid, const char *mac,
                                    const char *vendor, const char *short_addr,
                                    const char *protocol)
{
    char payload[256];
    snprintf(payload, sizeof(payload),
             "{\"modelid\":\"%s\",\"mac\":\"%s\",\"vendor\":\"%s\","
             "\"short_addr\":\"%s\",\"protocol\":\"%s\"}",
             modelid, mac, vendor, short_addr, protocol);
    mqtt_client_publish("v1/GW-001/up/device/discover", payload);
}

static int init_all_modules(const char *db_base, const char *config_dir)
{
    int rc;
    char path_buf[256];

    if (!config_dir) config_dir = "configs";

    rc = db_init(db_base, &s_db);
    if (rc != OTSL_OK) { LOG_E("db_init failed"); return -1; }

    rc = db_schema_ensure(s_db, "sql/schema.sql");
    if (rc != OTSL_OK) { LOG_E("schema ensure failed"); return -1; }

    snprintf(path_buf, sizeof(path_buf), "%s/cap_id_map.json", config_dir);
    rc = cap_id_map_load(path_buf);
    if (rc != OTSL_OK) {
        LOG_W("cap_id_map_load failed path=%s, continuing", path_buf);
    } else {
        LOG_I("cap_id_map loaded path=%s", path_buf);
    }

    config_validate_all(config_dir);

    snprintf(path_buf, sizeof(path_buf), "%s/mappings", config_dir);
    rc = mapping_pool_load(path_buf);
    if (rc != OTSL_OK) {
        LOG_W("mapping_pool_load failed dir=%s, continuing", path_buf);
    }

    ldm_init(s_db);
    hdm_init(s_db);
    dqs_init();
    property_handler_init();
    event_dispatcher_init();
    csm_init();
    zigbee_adapter_init();
    uart_adapter_init();
    mqtt_client_init("mqtt.orserver.com", 1883, "gateway_GW-001");

    event_dispatcher_set_callback(on_event_mqtt);
    csm_set_publish_callback((csm_publish_cb_t)(intptr_t)on_csm_state_publish);
    csm_set_discover_callback((csm_discover_cb_t)(intptr_t)on_csm_discover_publish);
    zigbee_adapter_set_discover_callback(on_zigbee_discover);

    snprintf(path_buf, sizeof(path_buf), "v1/%s/up", "GW-001");

    csm_set_cloud_connected(1);

    LOG_I("all modules initialized");
    return 0;
}

static void shutdown_all(void)
{
    LOG_I("shutting down");
    s_running = 0;
    csm_set_cloud_connected(0);
    hdm_shutdown();
    ldm_shutdown();
    if (s_db) { db_checkpoint(s_db); db_close(s_db); s_db = NULL; }
    LOG_I("shutdown complete");
}

int main(int argc, char **argv)
{
    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    const char *db_base = "/data/otsl";
    const char *config_dir = "configs";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--db") == 0 && i + 1 < argc)
            db_base = argv[++i];
        else if (strcmp(argv[i], "--config") == 0 && i + 1 < argc)
            config_dir = argv[++i];
    }

    if (init_all_modules(db_base, config_dir) != 0) {
        LOG_E("init failed, exiting");
        return 1;
    }

    LOG_I("otsl-gateway running db=%s config=%s", db_base, config_dir);

    while (s_running) {
        sleep(1);
    }

    shutdown_all();
    return 0;
}
