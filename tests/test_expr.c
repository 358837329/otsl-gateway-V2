#include "otsl/expr_parser.h"
#include "otsl/expression_executor.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

static int s_failures = 0;

#define TEST_ASSERT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        s_failures++; \
        return 1; \
    } \
} while (0)

static int parse_and_exec(const char *expr, cJSON *value, cJSON *raw,
                          const uint8_t *bytes_data, int bytes_len,
                          int ep, cJSON **out)
{
    struct otsl_expr_bytecode bc;
    int rc = expr_parse(expr, &bc);
    if (rc != 0) return rc;

    struct otsl_expr_context ctx;
    expr_execute_init_full(&ctx, value, raw, bytes_data, bytes_len, ep);

    rc = expr_execute(&bc, &ctx, out);

    if (ctx.var_bytes) cJSON_Delete(ctx.var_bytes);
    return rc;
}

static int test_ternary_simple(void)
{
    struct otsl_expr_bytecode bc;
    TEST_ASSERT(expr_parse("value ? 0x01 : 0x00", &bc) == 0, "parse ternary simple");
    TEST_ASSERT(bc.len > 0, "bytecode non-empty");

    struct otsl_expr_context ctx;
    cJSON *result;

    expr_execute_init(&ctx, cJSON_CreateTrue());
    expr_execute(&bc, &ctx, &result);
    TEST_ASSERT(cJSON_IsNumber(result) && (int)cJSON_GetNumberValue(result) == 1,
                "ternary true -> 0x01");
    cJSON_Delete(result);

    expr_execute_init(&ctx, cJSON_CreateFalse());
    expr_execute(&bc, &ctx, &result);
    TEST_ASSERT(cJSON_IsNumber(result) && (int)cJSON_GetNumberValue(result) == 0,
                "ternary false -> 0x00");
    cJSON_Delete(result);
    return 0;
}

static int test_ternary_inverse(void)
{
    struct otsl_expr_bytecode bc;
    expr_parse("value?0x00:0x01", &bc);

    struct otsl_expr_context ctx;
    cJSON *result;

    expr_execute_init(&ctx, cJSON_CreateTrue());
    expr_execute(&bc, &ctx, &result);
    TEST_ASSERT(cJSON_IsNumber(result) && (int)cJSON_GetNumberValue(result) == 0,
                "ternary inverse true -> 0");
    cJSON_Delete(result);

    expr_execute_init(&ctx, cJSON_CreateFalse());
    expr_execute(&bc, &ctx, &result);
    TEST_ASSERT(cJSON_IsNumber(result) && (int)cJSON_GetNumberValue(result) == 1,
                "ternary inverse false -> 1");
    cJSON_Delete(result);
    return 0;
}

static int test_ternary_hex(void)
{
    struct otsl_expr_bytecode bc;
    expr_parse("value?0xA5:0x5A", &bc);

    struct otsl_expr_context ctx;
    cJSON *result;

    expr_execute_init(&ctx, cJSON_CreateTrue());
    expr_execute(&bc, &ctx, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 0xA5, "ternary hex true");
    cJSON_Delete(result);

    expr_execute_init(&ctx, cJSON_CreateFalse());
    expr_execute(&bc, &ctx, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 0x5A, "ternary hex false");
    cJSON_Delete(result);
    return 0;
}

static int test_ternary_strings(void)
{
    struct otsl_expr_bytecode bc;
    expr_parse("bytes[6]==1?'open':'closed'", &bc);

    uint8_t data[10] = {0,0,0,0,0,0,1,0,0,0};
    cJSON *result;

    parse_and_exec("bytes[6]==1?'open':'closed'", cJSON_CreateNull(), NULL,
                   data, 10, 1, &result);
    TEST_ASSERT(strcmp(cJSON_GetStringValue(result), "open") == 0,
                "ternary string comparison");
    cJSON_Delete(result);
    return 0;
}

static int test_arithmetic_add(void)
{
    cJSON *result;
    parse_and_exec("value+90", cJSON_CreateNumber(-90), NULL, NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 0, "add: -90+90=0");
    cJSON_Delete(result);
    return 0;
}

static int test_arithmetic_mul_div(void)
{
    cJSON *result;
    parse_and_exec("value*10", cJSON_CreateNumber(5), NULL, NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 50, "mul: 5*10=50");
    cJSON_Delete(result);

    parse_and_exec("raw/10", cJSON_CreateNull(), cJSON_CreateNumber(100),
                   NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 10, "div: 100/10=10");
    cJSON_Delete(result);
    return 0;
}

static int test_arithmetic_complex(void)
{
    cJSON *result;
    parse_and_exec("round(value*254/100)", cJSON_CreateNumber(50), NULL,
                   NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 127, "round(50*254/100)=127");
    cJSON_Delete(result);
    return 0;
}

static int test_function_round(void)
{
    cJSON *result;
    parse_and_exec("round(value*2)", cJSON_CreateNumber(20.5), NULL,
                   NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 41, "round(41.0)");
    cJSON_Delete(result);
    return 0;
}

static int test_function_low_high(void)
{
    cJSON *result;
    parse_and_exec("low(value)", cJSON_CreateNumber(0xABCD), NULL,
                   NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 0xCD, "low(0xABCD)=0xCD");
    cJSON_Delete(result);

    parse_and_exec("high(value)", cJSON_CreateNumber(0xABCD), NULL,
                   NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 0xAB, "high(0xABCD)=0xAB");
    cJSON_Delete(result);
    return 0;
}

static int test_function_mireds(void)
{
    cJSON *result;
    parse_and_exec("mireds(value)", cJSON_CreateNumber(5000), NULL,
                   NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 200, "mireds(5000)=200");
    cJSON_Delete(result);
    return 0;
}

static int test_function_pow(void)
{
    cJSON *result;
    parse_and_exec("pow(10,(raw-1)/10000)", cJSON_CreateNull(),
                   cJSON_CreateNumber(10001), NULL, 0, 1, &result);
    double v = cJSON_GetNumberValue(result);
    TEST_ASSERT(fabs(v - 10.0) < 0.01, "pow illuminance approx 10");
    cJSON_Delete(result);
    return 0;
}

static int test_array_literal(void)
{
    cJSON *result;
    parse_and_exec("[round(value*254/100),0x00,0x0A]", cJSON_CreateNumber(50),
                   NULL, NULL, 0, 1, &result);
    TEST_ASSERT(cJSON_IsArray(result) && cJSON_GetArraySize(result) == 3,
                "array literal size 3");
    TEST_ASSERT((int)cJSON_GetNumberValue(cJSON_GetArrayItem(result, 0)) == 127,
                "array[0]=127");
    TEST_ASSERT((int)cJSON_GetNumberValue(cJSON_GetArrayItem(result, 1)) == 0,
                "array[1]=0");
    cJSON_Delete(result);
    return 0;
}

static int test_object_literal(void)
{
    cJSON *result;
    parse_and_exec("{ep:bytes[3], value:bytes[6]}", cJSON_CreateNull(),
                   NULL, (const uint8_t*)"\x00\x00\x00\x05\x00\x00\x07", 7, 1, &result);
    TEST_ASSERT(cJSON_IsObject(result), "object literal");
    TEST_ASSERT((int)cJSON_GetNumberValue(cJSON_GetObjectItem(result, "ep")) == 5,
                "obj.ep=5");
    TEST_ASSERT((int)cJSON_GetNumberValue(cJSON_GetObjectItem(result, "value")) == 7,
                "obj.value=7");
    cJSON_Delete(result);
    return 0;
}

static int test_map_lookup(void)
{
    cJSON *result;
    parse_and_exec("{open:0,close:1}[value]", cJSON_CreateString("close"),
                   NULL, NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 1, "map: close->1");
    cJSON_Delete(result);

    parse_and_exec("{open:0,close:1}[value]", cJSON_CreateString("open"),
                   NULL, NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 0, "map: open->0");
    cJSON_Delete(result);
    return 0;
}

static int test_map_lookup_hex(void)
{
    cJSON *result;
    parse_and_exec("{\"off\":0x10,\"vertical\":0x11}[value]",
                   cJSON_CreateString("vertical"), NULL, NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 0x11, "map hex: vertical->0x11");
    cJSON_Delete(result);
    return 0;
}

static int test_array_index(void)
{
    cJSON *result;
    uint8_t data[10] = {0, 0, 0, 0, 0, 0, 5, 0, 0, 0};
    parse_and_exec("['single','double','long','long_release'][bytes[0]]",
                   cJSON_CreateNull(), NULL, data, 10, 1, &result);
    TEST_ASSERT(strcmp(cJSON_GetStringValue(result), "single") == 0,
                "array index: bytes[0]=0 -> single");
    cJSON_Delete(result);
    return 0;
}

static int test_bit_shift_or(void)
{
    cJSON *result;
    uint8_t data[10] = {0,0,0,0,0,0,0x01,0x02,0,0};
    parse_and_exec("(bytes[6]<<8)|bytes[7]", cJSON_CreateNull(),
                   NULL, data, 10, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 0x0102,
                "bit shift or: 0x01<<8|0x02=0x0102");
    cJSON_Delete(result);
    return 0;
}

static int test_comparison_eq(void)
{
    cJSON *result;
    uint8_t data[10] = {0,0,0,0,0,0,1,0,0,0};
    parse_and_exec("bytes[6]==1", cJSON_CreateNull(), NULL, data, 10, 1, &result);
    TEST_ASSERT(cJSON_IsTrue(result), "bytes[6]==1 true");
    cJSON_Delete(result);
    return 0;
}

static int test_logical_not(void)
{
    cJSON *result;
    parse_and_exec("!raw", cJSON_CreateNull(), cJSON_CreateTrue(),
                   NULL, 0, 1, &result);
    TEST_ASSERT(cJSON_IsFalse(result) || cJSON_GetNumberValue(result) == 0,
                "!true is falsy");
    cJSON_Delete(result);
    return 0;
}

static int test_prefix_neg(void)
{
    cJSON *result;
    parse_and_exec("100-value", cJSON_CreateNumber(30), NULL, NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 70, "100-30=70");
    cJSON_Delete(result);
    return 0;
}

static int test_member_access(void)
{
    cJSON *val = cJSON_CreateObject();
    cJSON_AddNumberToObject(val, "r", 255);
    cJSON_AddNumberToObject(val, "g", 128);
    cJSON_AddNumberToObject(val, "b", 64);

    struct otsl_expr_bytecode bc;
    expr_parse("value.r", &bc);

    struct otsl_expr_context ctx;
    expr_execute_init(&ctx, val);
    cJSON *result;
    expr_execute(&bc, &ctx, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 255, "member access value.r=255");
    cJSON_Delete(result);
    cJSON_Delete(val);
    return 0;
}

static int test_nested_object(void)
{
    cJSON *result;
    uint8_t data[10] = {0,0,0,0,0,0,0x10,0x20,0x30,0};
    parse_and_exec("{ep:bytes[3], value:{r:bytes[6],g:bytes[7],b:bytes[8]}}",
                   cJSON_CreateNull(), NULL, data, 10, 1, &result);
    TEST_ASSERT(cJSON_IsObject(result), "nested object");
    cJSON *inner = cJSON_GetObjectItem(result, "value");
    TEST_ASSERT(inner && cJSON_IsObject(inner), "inner object");
    TEST_ASSERT((int)cJSON_GetNumberValue(cJSON_GetObjectItem(inner, "r")) == 0x10,
                "inner.r=0x10");
    cJSON_Delete(result);
    return 0;
}

static int test_ep_variable(void)
{
    cJSON *result;
    parse_and_exec("ep", cJSON_CreateNull(), NULL, NULL, 0, 5, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 5, "ep variable");
    cJSON_Delete(result);
    return 0;
}

static int test_null_keyword(void)
{
    cJSON *result;
    parse_and_exec("[null,'cool','heat'][value]", cJSON_CreateNumber(0),
                   NULL, NULL, 0, 1, &result);
    TEST_ASSERT(cJSON_IsNull(result), "null in array index 0");
    cJSON_Delete(result);
    return 0;
}

static int test_parse_error(void)
{
    struct otsl_expr_bytecode bc;
    int rc = expr_parse("unknown_func(1)", &bc);
    TEST_ASSERT(rc != 0, "parse error on unknown function");
    return 0;
}

static int test_empty_expression(void)
{
    struct otsl_expr_bytecode bc;
    int rc = expr_parse("", &bc);
    TEST_ASSERT(rc == 0 && bc.len == 0, "empty expression ok");
    return 0;
}

static int test_pass_through_raw(void)
{
    cJSON *result;
    parse_and_exec("raw", cJSON_CreateNull(), cJSON_CreateNumber(42),
                   NULL, 0, 1, &result);
    TEST_ASSERT((int)cJSON_GetNumberValue(result) == 42, "raw pass-through");
    cJSON_Delete(result);
    return 0;
}

typedef int (*test_func_t)(void);

int main(void)
{
    test_func_t tests[] = {
        test_ternary_simple,
        test_ternary_inverse,
        test_ternary_hex,
        test_ternary_strings,
        test_arithmetic_add,
        test_arithmetic_mul_div,
        test_arithmetic_complex,
        test_function_round,
        test_function_low_high,
        test_function_mireds,
        test_function_pow,
        test_array_literal,
        test_object_literal,
        test_map_lookup,
        test_map_lookup_hex,
        test_array_index,
        test_bit_shift_or,
        test_comparison_eq,
        test_logical_not,
        test_prefix_neg,
        test_member_access,
        test_nested_object,
        test_ep_variable,
        test_null_keyword,
        test_parse_error,
        test_empty_expression,
        test_pass_through_raw,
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
