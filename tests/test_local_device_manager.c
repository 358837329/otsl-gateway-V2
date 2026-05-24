#include "local_device_manager/local_device_manager.h"
#include "local_device_manager/local_device_db.h"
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

#define TEST_ASSERT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        s_failures++; \
        return 1; \
    } \
} while (0)

static int setup(void)
{
    snprintf(s_test_dir, sizeof(s_test_dir), "/tmp/otsl_ldm_%d", getpid());
    mkdir(s_test_dir, 0755);

    int rc = db_init(s_test_dir, &s_db);
    TEST_ASSERT(rc == OTSL_OK, "db_init");
    rc = db_schema_ensure(s_db, "sql/schema.sql");
    TEST_ASSERT(rc == OTSL_OK, "schema");
    rc = ldm_init(s_db);
    TEST_ASSERT(rc == OTSL_OK, "ldm_init");
    return 0;
}

static void teardown(void)
{
    if (s_db) {
        ldm_shutdown();
        db_checkpoint(s_db);
        db_close(s_db);
        s_db = NULL;
    }
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", s_test_dir);
    if (system(cmd) != 0) (void)0;
}

static int test_add_device(void)
{
    struct local_device_info info;
    memset(&info, 0, sizeof(info));
    strcpy(info.device_id, "DEV-LDM-001");
    strcpy(info.product_key, "PK-001");
    strcpy(info.profile_id, "ORV.LIGHT.BASIC");
    strcpy(info.protocol, "zigbee");
    info.endpoint = 1;
    info.online = 1;

    int rc = ldm_add_device(&info);
    TEST_ASSERT(rc == OTSL_OK, "add device DEV-LDM-001");
    TEST_ASSERT(ldm_has_device("DEV-LDM-001") == 1, "has device");

    rc = ldm_add_device(&info);
    TEST_ASSERT(rc != OTSL_OK, "duplicate add fails");
    return 0;
}

static int test_add_multiple_devices(void)
{
    for (int i = 0; i < 5; i++) {
        struct local_device_info info;
        memset(&info, 0, sizeof(info));
        snprintf(info.device_id, sizeof(info.device_id), "DEV-MULTI-%d", i);
        snprintf(info.product_key, sizeof(info.product_key), "PK-%d", i);
        strcpy(info.protocol, "zigbee");
        info.endpoint = 1;
        int rc = ldm_add_device(&info);
        TEST_ASSERT(rc == OTSL_OK, "add multi device");
    }

    for (int i = 0; i < 5; i++) {
        char did[32];
        snprintf(did, sizeof(did), "DEV-MULTI-%d", i);
        TEST_ASSERT(ldm_has_device(did) == 1, "multi device exists");
    }
    return 0;
}

static int test_get_device_info(void)
{
    struct local_device_info out;
    int rc = ldm_get_device_info("DEV-LDM-001", &out);
    TEST_ASSERT(rc == OTSL_OK, "get device info");
    TEST_ASSERT(strcmp(out.device_id, "DEV-LDM-001") == 0, "device_id match");
    TEST_ASSERT(strcmp(out.product_key, "PK-001") == 0, "product_key match");
    TEST_ASSERT(strcmp(out.protocol, "zigbee") == 0, "protocol match");
    TEST_ASSERT(out.online == 1, "online=1");

    rc = ldm_get_device_info("DEV-NONEXISTENT", &out);
    TEST_ASSERT(rc != OTSL_OK, "non-existent device fails");
    return 0;
}

static int test_get_all_ids(void)
{
    char ids[128][OTSL_DEVICE_ID_MAX];
    int count = 0;
    int rc = ldm_get_all_device_ids(ids, 128, &count);
    TEST_ASSERT(rc == OTSL_OK, "get all ids");
    TEST_ASSERT(count >= 6, "at least 6 devices");
    return 0;
}

static int test_set_online(void)
{
    int rc = ldm_set_online("DEV-LDM-001", 0);
    TEST_ASSERT(rc == OTSL_OK, "set offline");

    struct local_device_info out;
    ldm_get_device_info("DEV-LDM-001", &out);
    TEST_ASSERT(out.online == 0, "offline in cache");

    rc = ldm_set_online("DEV-LDM-001", 1);
    TEST_ASSERT(rc == OTSL_OK, "set online");

    ldm_get_device_info("DEV-LDM-001", &out);
    TEST_ASSERT(out.online == 1, "online in cache");

    rc = ldm_set_online("DEV-NONEXISTENT", 1);
    TEST_ASSERT(rc == OTSL_ERR_DEVICE_NOT_FOUND, "set online non-existent");
    return 0;
}

static int test_update_state(void)
{
    int rc = ldm_update_state("DEV-LDM-001", "Power", "true", 0);
    TEST_ASSERT(rc == OTSL_OK, "update state Power=true");

    char value[64];
    rc = ldm_get_state("DEV-LDM-001", "Power", value, sizeof(value));
    TEST_ASSERT(rc == OTSL_OK, "get state");
    TEST_ASSERT(strcmp(value, "true") == 0, "state value match");

    rc = ldm_update_state("DEV-LDM-001", "Power", "false", 1);
    TEST_ASSERT(rc == OTSL_OK, "update state Power=false with pending");

    rc = ldm_get_state("DEV-LDM-001", "Power", value, sizeof(value));
    TEST_ASSERT(rc == OTSL_OK, "get updated state");
    TEST_ASSERT(strcmp(value, "false") == 0, "updated state value");

    rc = ldm_update_state("DEV-NONEXISTENT", "Power", "true", 0);
    TEST_ASSERT(rc == OTSL_ERR_DEVICE_NOT_FOUND, "update non-existent fails");
    return 0;
}

static int sync_received;
static void sync_callback(const char *device_id, const char *pid,
                          const char *value_json, int64_t timestamp)
{
    (void)timestamp;
    sync_received++;
    printf("  sync_cb: device_id=%s pid=%s value=%s\n", device_id, pid, value_json);
}

static int test_pending_sync(void)
{
    int pending = ldm_get_pending_count();
    printf("  pending before new device: %d\n", pending);

    struct local_device_info info;
    memset(&info, 0, sizeof(info));
    strcpy(info.device_id, "DEV-PENDING-01");
    strcpy(info.product_key, "PK-P");
    strcpy(info.protocol, "zigbee");
    ldm_add_device(&info);

    ldm_update_state("DEV-PENDING-01", "Brightness", "50", 1);
    ldm_update_state("DEV-PENDING-01", "ColorTemp", "4000", 1);

    pending = ldm_get_pending_count();
    TEST_ASSERT(pending >= 2, "pending after new device updates");

    sync_received = 0;
    int synced = ldm_sync_pending(sync_callback, 10);
    printf("  synced=%d received=%d\n", synced, sync_received);
    TEST_ASSERT(synced >= 2, "synced >= 2");

    pending = ldm_get_pending_count();
    TEST_ASSERT(pending == 0, "pending cleared after sync");
    return 0;
}

static int test_remove_device(void)
{
    int rc = ldm_remove_device("DEV-MULTI-0");
    TEST_ASSERT(rc == OTSL_OK, "remove device");
    TEST_ASSERT(ldm_has_device("DEV-MULTI-0") == 0, "device removed");

    rc = ldm_remove_device("DEV-NONEXISTENT");
    TEST_ASSERT(rc != OTSL_OK, "remove non-existent fails");
    return 0;
}

static int test_persistence(void)
{
    TEST_ASSERT(ldm_has_device("DEV-LDM-001") == 1, "DEV-LDM-001 exists before flush");

    ldm_shutdown();
    db_checkpoint(s_db);
    db_close(s_db);
    s_db = NULL;

    int rc = db_init(s_test_dir, &s_db);
    TEST_ASSERT(rc == OTSL_OK, "re-open db");
    rc = ldm_init(s_db);
    TEST_ASSERT(rc == OTSL_OK, "re-init ldm");

    TEST_ASSERT(ldm_has_device("DEV-LDM-001") == 1, "DEV-LDM-001 persisted");

    char value[64];
    rc = ldm_get_state("DEV-LDM-001", "Power", value, sizeof(value));
    TEST_ASSERT(rc == OTSL_OK, "state persisted");
    TEST_ASSERT(strcmp(value, "false") == 0, "state value persisted");
    return 0;
}

static int test_state_cache(void)
{
    ldm_update_state("DEV-LDM-001", "Relay", "1", 0);

    char value[64];
    int rc = ldm_get_state("DEV-LDM-001", "Relay", value, sizeof(value));
    TEST_ASSERT(rc == OTSL_OK, "cache hit after update");
    TEST_ASSERT(strcmp(value, "1") == 0, "cache value correct");

    rc = ldm_get_state("DEV-NONEXISTENT", "Power", value, sizeof(value));
    TEST_ASSERT(rc != OTSL_OK, "cache miss non-existent device");
    return 0;
}

typedef int (*test_func_t)(void);

int main(void)
{
    if (setup() != 0) return 1;

    test_func_t tests[] = {
        test_add_device,
        test_add_multiple_devices,
        test_get_device_info,
        test_get_all_ids,
        test_set_online,
        test_update_state,
        test_pending_sync,
        test_remove_device,
        test_persistence,
        test_state_cache,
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
