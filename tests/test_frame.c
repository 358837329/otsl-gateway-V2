#include "otsl/zigbee_builder.h"
#include "otsl/uart_builder.h"
#include "otsl/uplink_parser.h"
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
    rc |= mapping_pool_load("configs/mappings");
    return rc == OTSL_OK ? 0 : -1;
}

static void dump_frame(const char *label, const uint8_t *f, int len)
{
    printf("  %s [%d]: ", label, len);
    for (int i = 0; i < len && i < 32; i++) printf("%02X ", f[i]);
    printf("\n");
}

static int test_zb_onoff_set_true(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.ZB.Std");
    TEST_ASSERT(m != NULL, "get MAP.Power.ZB.Std");

    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strcpy(ep.device_id, "DEV-TEST-01");
    ep.protocol = OTSL_PROTO_ZIGBEE;
    ep.endpoint = 1;

    uint8_t frame[OTSL_FRAME_MAX];
    int flen = 0;

    int rc = zigbee_builder_build((struct otsl_mapping *)m, &ep,
                                  cJSON_CreateTrue(), frame, &flen);
    TEST_ASSERT(rc == 0, "ZB onoff set true: build ok");
    TEST_ASSERT(flen > 0, "ZB onoff set true: frame non-empty");
    TEST_ASSERT(frame[0] == 0x01 && frame[1] == 0x01, "ZB onoff FC bytes");
    TEST_ASSERT(frame[3] == 0x01, "ZB onoff cmd=0x01 (ON)");
    dump_frame("ZB_Power_ON", frame, flen);
    return 0;
}

static int test_zb_onoff_set_false(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.ZB.Std");
    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strcpy(ep.device_id, "DEV-TEST-01");
    ep.protocol = OTSL_PROTO_ZIGBEE;
    ep.endpoint = 1;

    uint8_t frame[OTSL_FRAME_MAX];
    int flen = 0;
    int rc = zigbee_builder_build((struct otsl_mapping *)m, &ep,
                                  cJSON_CreateFalse(), frame, &flen);
    TEST_ASSERT(rc == 0, "ZB onoff set false: build ok");
    TEST_ASSERT(frame[3] == 0x00, "ZB onoff cmd=0x00 (OFF)");
    dump_frame("ZB_Power_OFF", frame, flen);
    return 0;
}

static int test_zb_onoff_inverse(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.ZB.Inverse");
    TEST_ASSERT(m != NULL, "get MAP.Power.ZB.Inverse");

    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strcpy(ep.device_id, "DEV-TEST-02");
    ep.protocol = OTSL_PROTO_ZIGBEE;
    ep.endpoint = 1;

    uint8_t frame[OTSL_FRAME_MAX];
    int flen = 0;

    int rc = zigbee_builder_build((struct otsl_mapping *)m, &ep,
                                  cJSON_CreateTrue(), frame, &flen);
    TEST_ASSERT(rc == 0, "ZB inverse true: build ok");
    TEST_ASSERT(frame[3] == 0x00, "ZB inverse: true -> 0x00");
    dump_frame("ZB_Power_INV_TRUE", frame, flen);

    rc = zigbee_builder_build((struct otsl_mapping *)m, &ep,
                              cJSON_CreateFalse(), frame, &flen);
    TEST_ASSERT(rc == 0, "ZB inverse false: build ok");
    TEST_ASSERT(frame[3] == 0x01, "ZB inverse: false -> 0x01");
    dump_frame("ZB_Power_INV_FALSE", frame, flen);
    return 0;
}

static int test_zb_brightness_payload(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Brightness.ZB.Std");
    TEST_ASSERT(m != NULL, "get MAP.Brightness.ZB.Std");

    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strcpy(ep.device_id, "DEV-TEST-03");
    ep.protocol = OTSL_PROTO_ZIGBEE;
    ep.endpoint = 1;

    uint8_t frame[OTSL_FRAME_MAX];
    int flen = 0;

    int rc = zigbee_builder_build((struct otsl_mapping *)m, &ep,
                                  cJSON_CreateNumber(50), frame, &flen);
    TEST_ASSERT(rc == 0, "ZB brightness 50: build ok");
    TEST_ASSERT(flen > 4, "ZB brightness: frame has payload");
    TEST_ASSERT(frame[4] == 127, "ZB brightness 50% -> ZCL 127");
    TEST_ASSERT(frame[5] == 0x00, "ZB brightness transition=0");
    TEST_ASSERT(frame[6] == 0x0A, "ZB brightness transition=10");
    dump_frame("ZB_Brightness_50", frame, flen);
    return 0;
}

static int test_uart_standard_power(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.UART.Std");
    TEST_ASSERT(m != NULL, "get MAP.Power.UART.Std");

    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strcpy(ep.device_id, "DEV-UART-01");
    ep.protocol = OTSL_PROTO_UART;
    ep.endpoint = 1;

    uint8_t frame[OTSL_FRAME_MAX];
    int flen = 0;

    int rc = uart_builder_build((struct otsl_mapping *)m, &ep,
                                cJSON_CreateTrue(), frame, &flen);
    TEST_ASSERT(rc == 0, "UART power ON: build ok");
    TEST_ASSERT(frame[0] == 0xAA, "UART header=0xAA");
    TEST_ASSERT(frame[1] == 0x07, "UART len=7");
    TEST_ASSERT(frame[2] == 0x10, "UART cmd=0x10");
    TEST_ASSERT(frame[3] == 0x01, "UART ep=1");
    TEST_ASSERT(frame[6] == 0x01, "UART payload ON=0x01");
    dump_frame("UART_Power_ON", frame, flen);
    return 0;
}

static int test_uart_vendor_e_power(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.UART.VendorE");
    TEST_ASSERT(m != NULL, "get MAP.Power.UART.VendorE");

    struct otsl_ep_map_entry ep;
    memset(&ep, 0, sizeof(ep));
    strcpy(ep.device_id, "DEV-UART-02");
    ep.protocol = OTSL_PROTO_UART;
    ep.endpoint = 1;

    uint8_t frame[OTSL_FRAME_MAX];
    int flen = 0;

    int rc = uart_builder_build((struct otsl_mapping *)m, &ep,
                                cJSON_CreateTrue(), frame, &flen);
    TEST_ASSERT(rc == 0, "UART vendorE ON: build ok");
    TEST_ASSERT(frame[0] == 0x55, "UART vendorE header=0x55");
    TEST_ASSERT(frame[6] == 0xFF, "UART vendorE payload ON=0xFF");
    dump_frame("UART_VendorE_ON", frame, flen);

    rc = uart_builder_build((struct otsl_mapping *)m, &ep,
                            cJSON_CreateFalse(), frame, &flen);
    TEST_ASSERT(rc == 0, "UART vendorE OFF: build ok");
    TEST_ASSERT(frame[6] == 0x00, "UART vendorE payload OFF=0x00");
    dump_frame("UART_VendorE_OFF", frame, flen);
    return 0;
}

static int test_uplink_parse_uart_standard(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.UART.Std");
    TEST_ASSERT(m != NULL, "get MAP.Power.UART.Std for parse");

    uint8_t raw[] = { 0xAA, 0x07, 0x11, 0x01, 0x01, 0x00, 0x01, 0x00 };

    cJSON *value = NULL;
    int ep = 0;
    int matched = uplink_parser_match_mapping(raw, sizeof(raw), m, &value, &ep);
    TEST_ASSERT(matched == 1, "UART uplink: matched");
    TEST_ASSERT(ep == 1, "UART uplink: ep=1");
    TEST_ASSERT(cJSON_IsTrue(value), "UART uplink: value=true");
    cJSON_Delete(value);
    return 0;
}

static int test_uplink_parse_uart_vendor_e(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.UART.VendorE");
    TEST_ASSERT(m != NULL, "get MAP.Power.UART.VendorE for parse");

    uint8_t raw[] = { 0x55, 0x06, 0x21, 0x01, 0x01, 0x00, 0xFF, 0x00 };

    cJSON *value = NULL;
    int ep = 0;
    int matched = uplink_parser_match_mapping(raw, sizeof(raw), m, &value, &ep);
    TEST_ASSERT(matched == 1, "UART vendorE uplink: matched");
    TEST_ASSERT(cJSON_IsTrue(value), "UART vendorE uplink: 0xFF=true");
    cJSON_Delete(value);
    return 0;
}

static int test_uplink_parse_uart_off(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.UART.VendorE");

    uint8_t raw[] = { 0x55, 0x06, 0x21, 0x01, 0x01, 0x00, 0x00, 0x00 };

    cJSON *value = NULL;
    int ep = 0;
    uplink_parser_match_mapping(raw, sizeof(raw), m, &value, &ep);
    TEST_ASSERT(cJSON_IsFalse(value), "UART vendorE uplink: 0x00=false");
    cJSON_Delete(value);
    return 0;
}

static int test_uplink_no_match(void)
{
    const struct otsl_mapping *m = mapping_pool_get("MAP.Power.UART.Std");

    uint8_t raw[] = { 0xBB, 0x07, 0x11, 0x01, 0x01, 0x00, 0x01, 0x00 };

    cJSON *value = NULL;
    int matched = uplink_parser_match_mapping(raw, sizeof(raw), m, &value, NULL);
    TEST_ASSERT(matched == 0, "UART uplink: wrong header -> no match");
    return 0;
}

typedef int (*test_func_t)(void);

int main(void)
{
    if (setup() != 0) {
        fprintf(stderr, "FAIL: setup failed\n");
        return 1;
    }

    test_func_t tests[] = {
        test_zb_onoff_set_true,
        test_zb_onoff_set_false,
        test_zb_onoff_inverse,
        test_zb_brightness_payload,
        test_uart_standard_power,
        test_uart_vendor_e_power,
        test_uplink_parse_uart_standard,
        test_uplink_parse_uart_vendor_e,
        test_uplink_parse_uart_off,
        test_uplink_no_match,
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
