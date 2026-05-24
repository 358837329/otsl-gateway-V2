#include "orchestration/property_handler.h"
#include "orchestration/event_dispatcher.h"
#include "orchestration/cloud_sync_manager.h"
#include "local_device_manager/local_device_manager.h"
#include "otsl/mapping_pool.h"
#include "otsl/cap_id_map.h"
#include "db_core.h"
#include "db_schema.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

static int s_failures = 0;
static sqlite3 *s_db = NULL;
static char s_test_dir[256];

static int event_received;
static char event_device[32], event_pid[32], event_value[64];

static void on_event(const char *device_id, const char *pid,
                     const char *value_json, int endpoint)
{
    event_received++;
    snprintf(event_device, sizeof(event_device), "%s", device_id);
    snprintf(event_pid, sizeof(event_pid), "%s", pid);
    snprintf(event_value, sizeof(event_value), "%s", value_json);
    (void)endpoint;
}

#define TEST_ASSERT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        s_failures++; \
        return 1; \
    } \
} while (0)

static int setup(void)
{
    snprintf(s_test_dir, sizeof(s_test_dir), "/tmp/otsl_orch_%d", getpid());
    mkdir(s_test_dir, 0755);
    int rc = db_init(s_test_dir, &s_db);
    TEST_ASSERT(rc == OTSL_OK, "db_init");
    rc = db_schema_ensure(s_db, "sql/schema.sql");
    TEST_ASSERT(rc == OTSL_OK, "schema");
    rc = cap_id_map_load("configs/cap_id_map.json");
    TEST_ASSERT(rc == OTSL_OK, "cap_id_map");
    rc = mapping_pool_load("configs/mappings");
    TEST_ASSERT(rc == OTSL_OK, "mapping_pool");
    rc = ldm_init(s_db);
    TEST_ASSERT(rc == OTSL_OK, "ldm_init");
    property_handler_init();
    event_dispatcher_init();
    csm_init();
    return 0;
}

static void teardown(void)
{
    if (s_db) { ldm_shutdown(); db_close(s_db); s_db = NULL; }
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", s_test_dir);
    if (system(cmd) != 0) (void)0;
}

static int test_property_set_zigbee(void)
{
    struct local_device_info info;
    memset(&info, 0, sizeof(info));
    strcpy(info.device_id, "DEV-ZB-TEST");
    strcpy(info.product_key, "PK-001");
    strcpy(info.protocol, "zigbee");
    info.endpoint = 1;
    ldm_add_device(&info);

    int rc = property_handler_set("DEV-ZB-TEST", "Power", cJSON_CreateTrue());
    TEST_ASSERT(rc == OTSL_OK, "property set ZB Power=true");

    char val[64];
    rc = ldm_get_state("DEV-ZB-TEST", "Power", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK, "state updated after set");
    TEST_ASSERT(strcmp(val, "true") == 0, "state value=true");
    return 0;
}

static int test_property_set_uart(void)
{
    struct local_device_info info;
    memset(&info, 0, sizeof(info));
    strcpy(info.device_id, "DEV-UART-TEST");
    strcpy(info.product_key, "PK-002");
    strcpy(info.protocol, "uart");
    info.endpoint = 1;
    ldm_add_device(&info);

    int rc = property_handler_set("DEV-UART-TEST", "Power", cJSON_CreateTrue());
    TEST_ASSERT(rc == OTSL_OK, "property set UART Power=true");
    return 0;
}

static int test_property_set_fail_nonlocal(void)
{
    int rc = property_handler_set("NONEXISTENT", "Power", cJSON_CreateTrue());
    TEST_ASSERT(rc == OTSL_ERR_DEVICE_NOT_FOUND, "fail non-local");
    return 0;
}

static int test_event_dispatch(void)
{
    event_received = 0;
    event_dispatcher_set_callback(on_event);

    int rc = event_dispatcher_dispatch("DEV-ZB-TEST", "Power",
                                       cJSON_CreateTrue(), 1);
    TEST_ASSERT(rc == OTSL_OK, "event dispatch ok");
    TEST_ASSERT(event_received == 1, "event callback called");
    TEST_ASSERT(strcmp(event_device, "DEV-ZB-TEST") == 0, "event device match");

    char val[64];
    ldm_get_state("DEV-ZB-TEST", "Power", val, sizeof(val));
    TEST_ASSERT(strcmp(val, "true") == 0, "state updated by event");
    return 0;
}

static int test_csm_offline_pending(void)
{
    csm_set_cloud_connected(0);
    int pending = ldm_get_pending_count();
    TEST_ASSERT(pending >= 0, "pending query ok");
    return 0;
}

static int test_property_set_unknown_pid(void)
{
    int rc = property_handler_set("DEV-ZB-TEST", "UnknownCap",
                                  cJSON_CreateTrue());
    TEST_ASSERT(rc == OTSL_ERR_UNSUPPORTED_CAP, "fail unknown pid");
    return 0;
}

typedef int (*test_func_t)(void);

int main(void)
{
    if (setup() != 0) return 1;

    test_func_t tests[] = {
        test_property_set_zigbee,
        test_property_set_uart,
        test_property_set_fail_nonlocal,
        test_event_dispatch,
        test_csm_offline_pending,
        test_property_set_unknown_pid,
    };
    int n_tests = sizeof(tests) / sizeof(tests[0]);

    for (int i = 0; i < n_tests; i++) {
        printf("  Running test %d/%d...\n", i + 1, n_tests);
        if (tests[i]() == 0) printf("  PASS\n");
    }

    teardown();
    s_db = NULL;

    if (s_failures == 0) {
        printf("All %d tests passed.\n", n_tests);
        return 0;
    } else {
        printf("%d test(s) failed.\n", s_failures);
        return 1;
    }
}
