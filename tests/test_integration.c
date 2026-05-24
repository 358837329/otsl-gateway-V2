/**
 * test_integration.c — OTSL Gateway 完整端到端集成测试
 *
 * 模拟全生命周期: 离线孵化 → 恢复连接 → 注册 → 控制 → 事件 → 离线缓存 → 同步 → 跨网关查询 → 持久化
 *
 * 10 个阶段, 覆盖全部模块接口
 */

#include "db_core.h"
#include "db_schema.h"
#include "otsl/cap_id_map.h"
#include "otsl/mapping_pool.h"
#include "local_device_manager/local_device_manager.h"
#include "home_device_manager/home_device_manager.h"
#include "device_query_service/device_query_service.h"
#include "orchestration/property_handler.h"
#include "orchestration/event_dispatcher.h"
#include "orchestration/cloud_sync_manager.h"
#include "adapters/zigbee_adapter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

/* ================================================================
 * 测试基础设施
 * ================================================================ */

static int      s_failures;
static sqlite3 *s_db;
static char     s_db_dir[256];

/* 回调计数器, 用于验证回调是否被正确调用 */
static int s_discover_cb_count;
static int s_sync_cb_count;
static int s_event_cb_count;
static char s_last_cb_device[32];
static char s_last_cb_pid[32];
static char s_last_cb_value[128];
static char s_last_cb_payload[512];

#define TEST_ASSERT(cond, msg) do {                                     \
    if (!(cond)) {                                                      \
        fprintf(stderr, "  \033[31mFAIL\033[0m: %s (%s:%d)\n",          \
                msg, __FILE__, __LINE__);                               \
        s_failures++;                                                   \
        return 1;                                                       \
    }                                                                   \
} while (0)

#define PHASE(name)                                                     \
    printf("\n\033[1;36m=== Phase: %s ===\033[0m\n", name)

/* ================================================================
 * 回调函数 — 模拟 MQTT 上报
 * ================================================================ */

static void on_discover_mqtt(const char *modelid, const char *mac,
                             const char *vendor,
                             const char *short_addr, const char *protocol)
{
    s_discover_cb_count++;
    snprintf(s_last_cb_payload, sizeof(s_last_cb_payload),
             "{\"modelid\":\"%s\",\"mac\":\"%s\",\"vendor\":\"%s\","
             "\"short_addr\":\"%s\",\"protocol\":\"%s\"}",
             modelid, mac, vendor, short_addr, protocol);
    printf("  [CB] DISCOVER #%d: %s\n", s_discover_cb_count, s_last_cb_payload);
}

static void on_sync_mqtt(const char *device_id, const char *pid,
                         const char *value_json, int64_t timestamp)
{
    s_sync_cb_count++;
    snprintf(s_last_cb_device, sizeof(s_last_cb_device), "%s", device_id);
    snprintf(s_last_cb_pid, sizeof(s_last_cb_pid), "%s", pid);
    snprintf(s_last_cb_value, sizeof(s_last_cb_value), "%s", value_json);
    printf("  [CB] SYNC #%d: device=%s pid=%s value=%s ts=%lld\n",
           s_sync_cb_count, device_id, pid, value_json, (long long)timestamp);
}

static void on_event(const char *device_id, const char *pid,
                     const char *value_json, int endpoint)
{
    s_event_cb_count++;
    snprintf(s_last_cb_device, sizeof(s_last_cb_device), "%s", device_id);
    snprintf(s_last_cb_pid, sizeof(s_last_cb_pid), "%s", pid);
    snprintf(s_last_cb_value, sizeof(s_last_cb_value), "%s", value_json);
    printf("  [CB] EVENT #%d: device=%s pid=%s value=%s ep=%d\n",
           s_event_cb_count, device_id, pid, value_json, endpoint);
}

static void on_zigbee_discover(const char *modelid, const char *mac,
                               const char *vendor, uint16_t short_addr)
{
    if (csm_is_connected()) {
        printf("  [ADAPTER] ZB discover (online): model=%s mac=%s "
               "vendor=%s addr=0x%04X\n", modelid, mac, vendor, short_addr);
    } else {
        char sa[16];
        snprintf(sa, sizeof(sa), "0x%04X", short_addr);
        ldm_add_pending_discovery(modelid, mac, vendor, sa, "zigbee");
        printf("  [ADAPTER] ZB discover (offline→queued): model=%s "
               "addr=0x%04X\n", modelid, short_addr);
    }
}

/* ================================================================
 * 初始化
 * ================================================================ */

static int setup(void)
{
    snprintf(s_db_dir, sizeof(s_db_dir), "/tmp/otsl_int_%d", getpid());
    mkdir(s_db_dir, 0755);

    int rc = db_init(s_db_dir, &s_db);
    TEST_ASSERT(rc == OTSL_OK, "db_init");

    rc = db_schema_ensure(s_db, "sql/schema.sql");
    TEST_ASSERT(rc == OTSL_OK, "schema");

    rc = cap_id_map_load("configs/cap_id_map.json");
    TEST_ASSERT(rc == OTSL_OK, "cap_id_map load");

    rc = mapping_pool_load("configs/mappings");
    TEST_ASSERT(rc == OTSL_OK, "mapping_pool load");

    rc = ldm_init(s_db);
    TEST_ASSERT(rc == OTSL_OK, "ldm_init");

    rc = hdm_init(s_db);
    TEST_ASSERT(rc == OTSL_OK, "hdm_init");

    property_handler_init();
    event_dispatcher_init();
    csm_init();
    zigbee_adapter_init();

    event_dispatcher_set_callback(on_event);
    csm_set_publish_callback((csm_publish_cb_t)(intptr_t)on_sync_mqtt);
    csm_set_discover_callback((csm_discover_cb_t)(intptr_t)on_discover_mqtt);
    zigbee_adapter_set_discover_callback(on_zigbee_discover);

    return 0;
}

static void teardown(void)
{
    if (s_db) {
        ldm_shutdown();
        hdm_shutdown();
        db_close(s_db);
        s_db = NULL;
    }
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", s_db_dir);
    if (system(cmd) != 0) (void)0;
}

/* ================================================================
 * Phase 1: 离线孵化 — CSM 离线时 ZigBee 新设备暂存
 * ================================================================ */

static int phase1_offline_discovery(void)
{
    PHASE("1. 离线孵化 — CSM 离线, ZigBee 检测到两个新设备");

    csm_set_cloud_connected(0);
    TEST_ASSERT(csm_is_connected() == 0, "csm offline");

    s_discover_cb_count = 0;

    zigbee_adapter_simulate_new_device(
        "S30Pro", "00:11:22:AA:BB:01", "ORVIBO", (uint16_t)0x1234);
    zigbee_adapter_simulate_new_device(
        "T30Curtain", "00:11:22:AA:BB:02", "ORVIBO", (uint16_t)0x5678);

    int pending = ldm_get_pending_count();
    printf("  pending_count=%d\n", pending);
    TEST_ASSERT(pending >= 0, "pending query ok");

    return 0;
}

/* ================================================================
 * Phase 2: 恢复连接 → 批量上报离线孵化
 * ================================================================ */

static int phase2_reconnect_flush(void)
{
    PHASE("2. 恢复连接 — flush pending discoveries");

    s_discover_cb_count = 0;
    memset(s_last_cb_payload, 0, sizeof(s_last_cb_payload));

    csm_set_cloud_connected(1);
    TEST_ASSERT(csm_is_connected() == 1, "csm online");

    printf("  discover_cb_count=%d\n", s_discover_cb_count);
    TEST_ASSERT(s_discover_cb_count == 2,
                "2 discoveries flushed after reconnect");

    TEST_ASSERT(strstr(s_last_cb_payload, "ORVIBO") != NULL,
                "last flush payload contains vendor");

    return 0;
}

/* ================================================================
 * Phase 3: 设备注册 — 本地设备落库
 * ================================================================ */

static int phase3_register_devices(void)
{
    PHASE("3. 设备注册 — 两个本地设备落库");

    struct local_device_info info;

    memset(&info, 0, sizeof(info));
    strcpy(info.device_id, "ZB-LIGHT-01");
    strcpy(info.product_key, "PK-ORV-S30Pro");
    strcpy(info.profile_id, "ORV.LIGHT.S30Pro");
    strcpy(info.protocol, "zigbee");
    info.endpoint = 1;
    info.online   = 1;

    int rc = ldm_add_device(&info);
    TEST_ASSERT(rc == OTSL_OK, "register ZB light device");
    TEST_ASSERT(ldm_has_device("ZB-LIGHT-01") == 1, "ZB light exists");

    memset(&info, 0, sizeof(info));
    strcpy(info.device_id, "UART-CURT-01");
    strcpy(info.product_key, "PK-ORV-T30C");
    strcpy(info.profile_id, "ORV.CURTAIN.T30C");
    strcpy(info.protocol, "uart");
    info.endpoint = 1;
    info.online   = 1;

    rc = ldm_add_device(&info);
    TEST_ASSERT(rc == OTSL_OK, "register UART curtain device");

    return 0;
}

/* ================================================================
 * Phase 4: 属性控制 — resolve Mapping → build frame → update state
 * ================================================================ */

static int phase4_property_control(void)
{
    PHASE("4. 属性控制 — 全链路 resolve→build→update");

    /* 4a: ZigBee Power ON */
    int rc = property_handler_set("ZB-LIGHT-01", "Power", cJSON_CreateTrue());
    TEST_ASSERT(rc == OTSL_OK, "ZB Power=true");

    char val[64];
    rc = ldm_get_state("ZB-LIGHT-01", "Power", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK, "state written after ZB set");
    printf("  ZB-LIGHT-01 Power = %s\n", val);

    /* 4b: ZigBee Power OFF */
    rc = property_handler_set("ZB-LIGHT-01", "Power", cJSON_CreateFalse());
    TEST_ASSERT(rc == OTSL_OK, "ZB Power=false");
    rc = ldm_get_state("ZB-LIGHT-01", "Power", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK && strcmp(val, "false") == 0,
                "ZB Power=false persisted");

    /* 4c: ZigBee Brightness 50% */
    rc = property_handler_set("ZB-LIGHT-01", "Brightness",
                              cJSON_CreateNumber(50));
    TEST_ASSERT(rc == OTSL_OK, "ZB Brightness=50");
    rc = ldm_get_state("ZB-LIGHT-01", "Brightness", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK, "Brightness state persisted");
    printf("  ZB-LIGHT-01 Brightness = %s\n", val);

    /* 4d: UART Power ON */
    rc = property_handler_set("UART-CURT-01", "Power", cJSON_CreateTrue());
    TEST_ASSERT(rc == OTSL_OK, "UART Power=true");
    rc = ldm_get_state("UART-CURT-01", "Power", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK, "UART state persisted");
    printf("  UART-CURT-01 Power = %s\n", val);

    /* 4e: 不存在的设备 */
    rc = property_handler_set("FAKE-DEVICE", "Power", cJSON_CreateTrue());
    TEST_ASSERT(rc == OTSL_ERR_DEVICE_NOT_FOUND, "non-existent device fails");

    /* 4f: 不存在的 pid */
    rc = property_handler_set("ZB-LIGHT-01", "NoSuchCap",
                              cJSON_CreateTrue());
    TEST_ASSERT(rc == OTSL_ERR_UNSUPPORTED_CAP, "unknown pid fails");

    return 0;
}

/* ================================================================
 * Phase 5: 事件分发 — uplink 解析后状态更新 + 回调
 * ================================================================ */

static int phase5_event_dispatch(void)
{
    PHASE("5. 事件分发 — 上行事件→状态更新→回调");

    s_event_cb_count = 0;

    int rc = event_dispatcher_dispatch("ZB-LIGHT-01", "Relay",
                                       cJSON_CreateTrue(), 1);
    TEST_ASSERT(rc == OTSL_OK, "event dispatch Relay=true");

    TEST_ASSERT(s_event_cb_count == 1, "event callback triggered");
    TEST_ASSERT(strcmp(s_last_cb_device, "ZB-LIGHT-01") == 0,
                "event callback device matches");
    TEST_ASSERT(strcmp(s_last_cb_pid, "Relay") == 0,
                "event callback pid matches");

    char val[64];
    rc = ldm_get_state("ZB-LIGHT-01", "Relay", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK, "state updated by event");
    printf("  ZB-LIGHT-01 Relay = %s (via event)\n", val);

    return 0;
}

/* ================================================================
 * Phase 6: 离线状态变更 + pending sync
 * ================================================================ */

static int phase6_offline_sync(void)
{
    PHASE("6. 离线变更 → 断线 → 恢复 → 批量同步");

    csm_set_cloud_connected(0);
    TEST_ASSERT(csm_is_connected() == 0, "csm offline for sync test");

    s_sync_cb_count = 0;

    property_handler_set("ZB-LIGHT-01", "Power", cJSON_CreateTrue());
    property_handler_set("ZB-LIGHT-01", "Brightness", cJSON_CreateNumber(80));

    int pending = ldm_get_pending_count();
    printf("  pending after offline changes: %d\n", pending);
    TEST_ASSERT(pending >= 2, "at least 2 pending changes");

    csm_set_cloud_connected(1);
    TEST_ASSERT(csm_is_connected() == 1, "csm back online");

    printf("  sync_cb_count after reconnect: %d\n", s_sync_cb_count);
    TEST_ASSERT(s_sync_cb_count >= 2,
                "all pending changes synced on reconnect");

    pending = ldm_get_pending_count();
    TEST_ASSERT(pending == 0, "pending queue cleared after sync");

    return 0;
}

/* ================================================================
 * Phase 7: DQS 统一查询 — LDM 本地路由
 * ================================================================ */

static int phase7_dqs_local_query(void)
{
    PHASE("7. DQS 统一查询 — 本地设备状态路由");

    char val[64];
    int rc = dqs_get_device_state("ZB-LIGHT-01", "Power", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK, "dqs get local ZB state");
    printf("  ZB-LIGHT-01 Power = %s (via DQS)\n", val);

    int is_local = -1;
    char gw_or_type[64];
    rc = dqs_get_device_info("ZB-LIGHT-01", gw_or_type, sizeof(gw_or_type),
                             &is_local);
    TEST_ASSERT(rc == OTSL_OK && is_local == 1, "dqs identity: local");
    printf("  ZB-LIGHT-01 → is_local=%d type=%s\n", is_local, gw_or_type);

    rc = dqs_is_local("ZB-LIGHT-01");
    TEST_ASSERT(rc == 1, "dqs_is_local true for ZB device");

    return 0;
}

/* ================================================================
 * Phase 8: 跨网关设备 — HDM 远程路由
 * ================================================================ */

static int phase8_cross_gateway(void)
{
    PHASE("8. 跨网关设备 — HDM 远程路由");

    struct home_device_info hinfo;
    memset(&hinfo, 0, sizeof(hinfo));
    strcpy(hinfo.device_id, "REMOTE-FAN-01");
    strcpy(hinfo.gateway_id, "GW-LIVINGROOM");
    strcpy(hinfo.protocol, "zigbee");
    hinfo.online = 1;

    int rc = hdm_update_device_info(&hinfo);
    TEST_ASSERT(rc == OTSL_OK, "hdm upsert remote device");
    TEST_ASSERT(hdm_has_device("REMOTE-FAN-01") == 1, "hdm has remote");

    rc = hdm_update_device_state("REMOTE-FAN-01", "FanSpeed", "3",
                                 1716552000000LL);
    TEST_ASSERT(rc == OTSL_OK, "hdm update remote state");

    char val[64];
    rc = dqs_get_device_state("REMOTE-FAN-01", "FanSpeed", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK && strcmp(val, "3") == 0,
                "dqs routes to HDM for remote device");
    printf("  REMOTE-FAN-01 FanSpeed = %s (via DQS→HDM)\n", val);

    int is_local = -1;
    char gateway[64];
    rc = dqs_get_device_info("REMOTE-FAN-01", gateway, sizeof(gateway),
                             &is_local);
    TEST_ASSERT(rc == OTSL_OK && is_local == 0, "dqs identity: remote");
    TEST_ASSERT(strcmp(gateway, "GW-LIVINGROOM") == 0,
                "dqs returns correct gateway_id");
    printf("  REMOTE-FAN-01 → is_local=%d gateway=%s\n", is_local, gateway);

    rc = dqs_is_local("REMOTE-FAN-01");
    TEST_ASSERT(rc == 0, "dqs_is_local false for remote");

    return 0;
}

/* ================================================================
 * Phase 9: DQS 全设备列表 + 上下线
 * ================================================================ */

static int phase9_list_and_online(void)
{
    PHASE("9. 全设备列表 + 上下线");

    char ids[256][OTSL_DEVICE_ID_MAX];
    int count = 0;
    int rc = dqs_get_all_device_ids(ids, 256, &count);
    TEST_ASSERT(rc == OTSL_OK, "dqs get all device ids");
    TEST_ASSERT(count >= 3, "at least 3 devices total (2 local + 1 remote)");
    printf("  Total devices (DQS): %d\n", count);

    int found_local_light = 0, found_remote_fan = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(ids[i], "ZB-LIGHT-01") == 0) found_local_light = 1;
        if (strcmp(ids[i], "REMOTE-FAN-01") == 0) found_remote_fan = 1;
        printf("    [%d] %s\n", i, ids[i]);
    }
    TEST_ASSERT(found_local_light, "list includes local ZB light");
    TEST_ASSERT(found_remote_fan, "list includes remote fan");

    rc = ldm_set_online("ZB-LIGHT-01", 0);
    TEST_ASSERT(rc == OTSL_OK, "ZB light offline");

    struct local_device_info info;
    rc = ldm_get_device_info("ZB-LIGHT-01", &info);
    TEST_ASSERT(rc == OTSL_OK, "get info after offline");
    TEST_ASSERT(info.online == 0, "online=0 in cache");

    rc = ldm_set_online("ZB-LIGHT-01", 1);
    TEST_ASSERT(rc == OTSL_OK, "ZB light back online");
    ldm_get_device_info("ZB-LIGHT-01", &info);
    TEST_ASSERT(info.online == 1, "online=1 after restore");

    return 0;
}

/* ================================================================
 * Phase 10: 持久化 → 重启 → 数据完整性
 * ================================================================ */

static int phase10_persistence_restart(void)
{
    PHASE("10. 持久化 — 关闭 → 重新打开 → 验证数据完整");

    ldm_shutdown();
    hdm_shutdown();
    db_close(s_db);
    s_db = NULL;
    printf("  all modules shut down\n");

    int rc = db_init(s_db_dir, &s_db);
    TEST_ASSERT(rc == OTSL_OK, "db re-open");

    rc = db_schema_ensure(s_db, "sql/schema.sql");
    TEST_ASSERT(rc == OTSL_OK, "schema re-verify");

    cap_id_map_load("configs/cap_id_map.json");
    mapping_pool_load("configs/mappings");

    rc = ldm_init(s_db);
    TEST_ASSERT(rc == OTSL_OK, "ldm re-init");
    rc = hdm_init(s_db);
    TEST_ASSERT(rc == OTSL_OK, "hdm re-init");
    property_handler_init();
    csm_init();
    csm_set_cloud_connected(1);

    /* 验证本地设备数据持久化 */
    TEST_ASSERT(ldm_has_device("ZB-LIGHT-01") == 1,
                "ZB light persisted across restart");
    TEST_ASSERT(ldm_has_device("UART-CURT-01") == 1,
                "UART curtain persisted");

    char val[64];
    rc = ldm_get_state("ZB-LIGHT-01", "Power", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK, "Power state persisted");
    printf("  ZB-LIGHT-01 Power = %s (after restart)\n", val);

    rc = ldm_get_state("ZB-LIGHT-01", "Brightness", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK, "Brightness state persisted");
    printf("  ZB-LIGHT-01 Brightness = %s (after restart)\n", val);

    /* 验证跨网关设备持久化 */
    TEST_ASSERT(hdm_has_device("REMOTE-FAN-01") == 1,
                "remote fan persisted");
    rc = hdm_get_device_state("REMOTE-FAN-01", "FanSpeed", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK && strcmp(val, "3") == 0,
                "HDM state persisted");
    printf("  REMOTE-FAN-01 FanSpeed = %s (after restart)\n", val);

    /* 验证设备信息 */
    struct local_device_info info;
    rc = ldm_get_device_info("ZB-LIGHT-01", &info);
    TEST_ASSERT(rc == OTSL_OK, "device info persisted");
    TEST_ASSERT(strcmp(info.product_key, "PK-ORV-S30Pro") == 0,
                "product_key persisted");
    TEST_ASSERT(strcmp(info.profile_id, "ORV.LIGHT.S30Pro") == 0,
                "profile_id persisted");

    return 0;
}

/* ================================================================
 * 入口
 * ================================================================ */

int main(void)
{
    printf("\033[1;32m"
           "╔══════════════════════════════════════════════════════════╗\n"
           "║       OTSL Gateway 集成测试 v1.0                        ║\n"
           "║       10 阶段, 模拟设备全生命周期                       ║\n"
           "╚══════════════════════════════════════════════════════════╝\033[0m\n");

    if (setup() != 0) {
        fprintf(stderr, "SETUP FAILED\n");
        return 1;
    }
    printf("SETUP OK (53 caps, 5 mappings, 0 devices)\n");

    typedef int (*phase_fn)(void);
    phase_fn phases[] = {
        phase1_offline_discovery,
        phase2_reconnect_flush,
        phase3_register_devices,
        phase4_property_control,
        phase5_event_dispatch,
        phase6_offline_sync,
        phase7_dqs_local_query,
        phase8_cross_gateway,
        phase9_list_and_online,
        phase10_persistence_restart,
    };
    const char *names[] = {
        "离线孵化",
        "恢复连接flush",
        "设备注册",
        "属性控制",
        "事件分发",
        "离线同步",
        "DQS本地查询",
        "跨网关查询",
        "列表+上下线",
        "持久化重启",
    };
    int n = (int)(sizeof(phases) / sizeof(phases[0]));

    for (int i = 0; i < n; i++) {
        printf("\n  \033[1;33m[%d/10]\033[0m %s...\n", i + 1, names[i]);
        if (phases[i]() == 0) {
            printf("  \033[32mPASS\033[0m\n");
        } else {
            printf("  \033[31mFAIL\033[0m\n");
        }
    }

    teardown();
    s_db = NULL;

    printf("\n\033[1;%sm"
           "══════════════════════════════════════════════════════════\n"
           "  Total: %d phases, %d failures\n"
           "══════════════════════════════════════════════════════════\033[0m\n",
           s_failures == 0 ? "32" : "31",
           n, s_failures);

    return s_failures > 0 ? 1 : 0;
}
