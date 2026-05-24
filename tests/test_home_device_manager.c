#include "home_device_manager/home_device_manager.h"
#include "device_query_service/device_query_service.h"
#include "local_device_manager/local_device_manager.h"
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
    snprintf(s_test_dir, sizeof(s_test_dir), "/tmp/otsl_hdm_%d", getpid());
    mkdir(s_test_dir, 0755);
    int rc = db_init(s_test_dir, &s_db);
    TEST_ASSERT(rc == OTSL_OK, "db_init");
    rc = db_schema_ensure(s_db, "sql/schema.sql");
    TEST_ASSERT(rc == OTSL_OK, "schema");
    rc = ldm_init(s_db);
    TEST_ASSERT(rc == OTSL_OK, "ldm_init");
    rc = hdm_init(s_db);
    TEST_ASSERT(rc == OTSL_OK, "hdm_init");
    return 0;
}

static void teardown(void)
{
    if (s_db) { ldm_shutdown(); hdm_shutdown(); db_close(s_db); s_db = NULL; }
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", s_test_dir);
    if (system(cmd) != 0) (void)0;
}

static int test_hdm_upsert(void)
{
    struct home_device_info info;
    memset(&info, 0, sizeof(info));
    strcpy(info.device_id, "HOME-DEV-001");
    strcpy(info.gateway_id, "GW-BEDROOM");
    strcpy(info.protocol, "zigbee");
    info.online = 1;

    int rc = hdm_update_device_info(&info);
    TEST_ASSERT(rc == OTSL_OK, "hdm upsert");
    TEST_ASSERT(hdm_has_device("HOME-DEV-001") == 1, "hdm has device");
    return 0;
}

static int test_hdm_get_info(void)
{
    struct home_device_info out;
    int rc = hdm_get_device_info("HOME-DEV-001", &out);
    TEST_ASSERT(rc == OTSL_OK, "hdm get info");
    TEST_ASSERT(strcmp(out.device_id, "HOME-DEV-001") == 0, "device_id match");
    TEST_ASSERT(strcmp(out.gateway_id, "GW-BEDROOM") == 0, "gateway match");
    TEST_ASSERT(out.online == 1, "online match");
    return 0;
}

static int test_hdm_update_state(void)
{
    int rc = hdm_update_device_state("HOME-DEV-001", "Power", "true", 1716552000000LL);
    TEST_ASSERT(rc == OTSL_OK, "hdm update state");

    char val[64];
    rc = hdm_get_device_state("HOME-DEV-001", "Power", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK, "hdm get state");
    TEST_ASSERT(strcmp(val, "true") == 0, "state value match");
    return 0;
}

static int test_hdm_multiple(void)
{
    for (int i = 0; i < 5; i++) {
        struct home_device_info info;
        memset(&info, 0, sizeof(info));
        snprintf(info.device_id, sizeof(info.device_id), "HOME-M-%d", i);
        snprintf(info.gateway_id, sizeof(info.gateway_id), "GW-%d", i);
        hdm_update_device_info(&info);
    }

    char ids[128][OTSL_DEVICE_ID_MAX];
    int count = 0;
    hdm_get_all_device_ids(ids, 128, &count);
    TEST_ASSERT(count >= 6, "at least 6 hdm devices");

    hdm_remove_device("HOME-M-0");
    TEST_ASSERT(hdm_has_device("HOME-M-0") == 0, "hdm removed");
    return 0;
}

static int test_dqs_local_route(void)
{
    struct local_device_info linfo;
    memset(&linfo, 0, sizeof(linfo));
    strcpy(linfo.device_id, "DQS-LOCAL-001");
    strcpy(linfo.product_key, "PK-001");
    strcpy(linfo.protocol, "zigbee");
    ldm_add_device(&linfo);
    ldm_update_state("DQS-LOCAL-001", "Power", "true", 0);

    TEST_ASSERT(dqs_is_local("DQS-LOCAL-001") == 1, "dqs local");

    char val[64];
    int rc = dqs_get_device_state("DQS-LOCAL-001", "Power", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK, "dqs get local state");
    TEST_ASSERT(strcmp(val, "true") == 0, "local state correct");

    int is_local = -1;
    char gw[64];
    dqs_get_device_info("DQS-LOCAL-001", gw, sizeof(gw), &is_local);
    TEST_ASSERT(is_local == 1, "dqs info is_local=1");

    return 0;
}

static int test_dqs_home_route(void)
{
    TEST_ASSERT(dqs_is_local("HOME-DEV-001") == 0, "dqs not local");

    char val[64];
    int rc = dqs_get_device_state("HOME-DEV-001", "Power", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_OK, "dqs get home state");

    int is_local = -1;
    char gw[64];
    dqs_get_device_info("HOME-DEV-001", gw, sizeof(gw), &is_local);
    TEST_ASSERT(is_local == 0, "dqs info is_local=0");
    TEST_ASSERT(strcmp(gw, "GW-BEDROOM") == 0, "dqs info gateway match");

    return 0;
}

static int test_dqs_all_ids(void)
{
    char ids[256][OTSL_DEVICE_ID_MAX];
    int count = 0;
    int rc = dqs_get_all_device_ids(ids, 256, &count);
    TEST_ASSERT(rc == OTSL_OK, "dqs get all ids");
    TEST_ASSERT(count >= 6, "dqs all count >= 6");

    int found_local = 0, found_home = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(ids[i], "DQS-LOCAL-001") == 0) found_local = 1;
        if (strcmp(ids[i], "HOME-DEV-001") == 0) found_home = 1;
    }
    TEST_ASSERT(found_local, "all ids contains local");
    TEST_ASSERT(found_home, "all ids contains home");
    return 0;
}

static int test_dqs_nonexistent(void)
{
    char val[64];
    int rc = dqs_get_device_state("NONEXISTENT", "Power", val, sizeof(val));
    TEST_ASSERT(rc == OTSL_ERR_DEVICE_NOT_FOUND, "dqs non-existent");
    return 0;
}

static int test_hdm_persistence(void)
{
    hdm_shutdown();
    ldm_shutdown();
    db_close(s_db);
    s_db = NULL;

    int rc = db_init(s_test_dir, &s_db);
    TEST_ASSERT(rc == OTSL_OK, "reopen");
    ldm_init(s_db);
    hdm_init(s_db);

    TEST_ASSERT(hdm_has_device("HOME-DEV-001") == 1, "hdm persisted");
    return 0;
}

typedef int (*test_func_t)(void);

int main(void)
{
    if (setup() != 0) return 1;

    test_func_t tests[] = {
        test_hdm_upsert,
        test_hdm_get_info,
        test_hdm_update_state,
        test_hdm_multiple,
        test_dqs_local_route,
        test_dqs_home_route,
        test_dqs_all_ids,
        test_dqs_nonexistent,
        test_hdm_persistence,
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
