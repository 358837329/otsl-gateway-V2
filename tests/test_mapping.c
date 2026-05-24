#include "otsl/mapping_pool.h"
#include "otsl/cap_id_map.h"
#include <stdio.h>
#include <string.h>

static int s_failures = 0;

#define TEST_ASSERT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        s_failures++; \
        return 1; \
    } \
} while (0)

static int setup(void)
{
    int rc = cap_id_map_load("configs/cap_id_map.json");
    if (rc != OTSL_OK) {
        fprintf(stderr, "FAIL: setup cap_id_map_load\n");
        return -1;
    }
    rc = mapping_pool_load("configs/mappings");
    if (rc != OTSL_OK) {
        fprintf(stderr, "FAIL: setup mapping_pool_load rc=%d\n", rc);
        return -1;
    }
    return 0;
}

static int test_load_count(void)
{
    TEST_ASSERT(mapping_pool_get_count() == 6,
               "6 mappings loaded (4 ZB + 2 UART)");
    return 0;
}

static int test_get_std_power_zb(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.ZB.Std");
    TEST_ASSERT(m != NULL, "get MAP.Power.ZB.Std exists");
    TEST_ASSERT(strcmp(m->pid, "Power") == 0, "pid is Power");
    TEST_ASSERT(m->protocol == OTSL_PROTO_ZIGBEE, "protocol is zigbee");
    TEST_ASSERT(m->is_default == 1, "is_default is true");
    TEST_ASSERT(strlen(m->downlink_json) > 0, "downlink_json non-empty");
    TEST_ASSERT(strlen(m->uplink_json) > 0, "uplink_json non-empty");
    return 0;
}

static int test_get_inverse_power_zb(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.ZB.Inverse");
    TEST_ASSERT(m != NULL, "get MAP.Power.ZB.Inverse exists");
    TEST_ASSERT(m->is_default == 0, "is_default is false");
    TEST_ASSERT(strstr(m->downlink_json, "0x00") != NULL, "downlink contains 0x00");
    return 0;
}

static int test_get_uart_vendor_e(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.UART.VendorE");
    TEST_ASSERT(m != NULL, "get MAP.Power.UART.VendorE exists");
    TEST_ASSERT(m->protocol == OTSL_PROTO_UART, "protocol is uart");
    TEST_ASSERT(strstr(m->downlink_json, "0x55") != NULL, "downlink contains 0x55");
    return 0;
}

static int test_get_nonexistent(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Fake.DoesNotExist");
    TEST_ASSERT(m == NULL, "get non-existent returns NULL");
    return 0;
}

static int test_resolve_via_default_zigbee(void)
{
    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strcpy(ep.device_id, "DEV-ZB-001");
    ep.protocol  = OTSL_PROTO_ZIGBEE;
    ep.n_bindings = 0;

    int source;
    cap_id_t cid;
    cap_id_map_pid_to_capid("Power", &cid);

    const struct otsl_mapping *m = mapping_pool_resolve(&ep, cid, &source);
    TEST_ASSERT(m != NULL, "resolve Power on ZB via default");
    TEST_ASSERT(source == OTSL_RESOLVE_DEFAULT, "source is DEFAULT");
    TEST_ASSERT(strcmp(m->mapping_id, "MAP.Power.ZB.Std") == 0,
                "resolved to MAP.Power.ZB.Std");
    return 0;
}

static int test_resolve_via_default_uart(void)
{
    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strcpy(ep.device_id, "DEV-UART-001");
    ep.protocol  = OTSL_PROTO_UART;
    ep.n_bindings = 0;

    int source;
    cap_id_t cid;
    cap_id_map_pid_to_capid("Power", &cid);

    const struct otsl_mapping *m = mapping_pool_resolve(&ep, cid, &source);
    TEST_ASSERT(m != NULL, "resolve Power on UART via default");
    TEST_ASSERT(source == OTSL_RESOLVE_DEFAULT, "source is DEFAULT");
    TEST_ASSERT(strcmp(m->mapping_id, "MAP.Power.UART.Std") == 0,
                "resolved to MAP.Power.UART.Std");
    return 0;
}

static int test_resolve_via_profile_binding(void)
{
    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strcpy(ep.device_id, "DEV-ZB-002");
    ep.protocol  = OTSL_PROTO_ZIGBEE;

    const struct otsl_mapping *inverse = mapping_pool_get("MAP.Power.ZB.Inverse");
    TEST_ASSERT(inverse != NULL, "inverse mapping found for index");

    cap_id_t cid;
    cap_id_map_pid_to_capid("Power", &cid);

    ep.bindings[0].cap_id      = cid;
    ep.bindings[0].mapping_idx = mapping_pool_get_index("MAP.Power.ZB.Inverse");
    ep.n_bindings = 1;

    int source;
    const struct otsl_mapping *m = mapping_pool_resolve(&ep, cid, &source);
    TEST_ASSERT(m != NULL, "resolve Power on ZB via profile binding");
    TEST_ASSERT(source == OTSL_RESOLVE_PROFILE, "source is PROFILE");
    TEST_ASSERT(strcmp(m->mapping_id, "MAP.Power.ZB.Inverse") == 0,
                "resolved to Inverse (overriding default)");
    return 0;
}

static int test_resolve_fail_unknown_cap(void)
{
    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strcpy(ep.device_id, "DEV-ZB-003");
    ep.protocol  = OTSL_PROTO_ZIGBEE;
    ep.n_bindings = 0;

    int source;
    cap_id_t cid = 999;
    const struct otsl_mapping *m = mapping_pool_resolve(&ep, cid, &source);
    TEST_ASSERT(m == NULL, "resolve unknown cap_id returns NULL");
    TEST_ASSERT(source == OTSL_RESOLVE_NONE, "source is NONE");
    return 0;
}

static int test_resolve_brightness_default(void)
{
    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strcpy(ep.device_id, "DEV-ZB-004");
    ep.protocol  = OTSL_PROTO_ZIGBEE;
    ep.n_bindings = 0;

    int source;
    cap_id_t cid;
    cap_id_map_pid_to_capid("Brightness", &cid);

    const struct otsl_mapping *m = mapping_pool_resolve(&ep, cid, &source);
    TEST_ASSERT(m != NULL, "resolve Brightness on ZB via default");
    TEST_ASSERT(strcmp(m->mapping_id, "MAP.Brightness.ZB.Std") == 0,
                "resolved to MAP.Brightness.ZB.Std");
    TEST_ASSERT(strlen(m->downlink_json) > 0, "downlink exists");
    return 0;
}

typedef int (*test_func_t)(void);

int main(void)
{
    if (setup() != 0) {
        return 1;
    }

    test_func_t tests[] = {
        test_load_count,
        test_get_std_power_zb,
        test_get_inverse_power_zb,
        test_get_uart_vendor_e,
        test_get_nonexistent,
        test_resolve_via_default_zigbee,
        test_resolve_via_default_uart,
        test_resolve_via_profile_binding,
        test_resolve_fail_unknown_cap,
        test_resolve_brightness_default,
    };
    int n_tests = sizeof(tests) / sizeof(tests[0]);

    for (int i = 0; i < n_tests; i++) {
        printf("  Running test %d/%d...\n", i + 1, n_tests);
        if (tests[i]() == 0) {
            printf("  PASS\n");
        }
    }

    if (s_failures == 0) {
        printf("All %d tests passed.\n", n_tests);
        return 0;
    } else {
        printf("%d test(s) failed.\n", s_failures);
        return 1;
    }
}
