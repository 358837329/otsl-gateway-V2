#define MODULE_NAME "PROTO_UART"
#include "otsl/uart_builder.h"
#include "otsl/expression_executor.h"
#include "otsl/cap_id_map.h"
#include "log.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int resolve_cap_id(const char *expr_str, char *out_buf, int out_size,
                          int *out_changed)
{
    *out_changed = 0;
    if (!expr_str) return -1;

    const char *src = expr_str;
    char *dst = out_buf;
    const char *dst_end = out_buf + out_size - 1;

    while (*src && dst < dst_end) {
        if (strncmp(src, "cap_id('", 8) == 0) {
            const char *p = src + 8;
            const char *close_paren = strstr(p, "')");
            if (close_paren) {
                int len = (int)(close_paren - p);
                if (len > 0 && len < 64) {
                    char pid_buf[64];
                    memcpy(pid_buf, p, (size_t)len);
                    pid_buf[len] = '\0';

                    cap_id_t cid;
                    if (cap_id_map_pid_to_capid(pid_buf, &cid) == OTSL_OK) {
                        int n = snprintf(dst, dst_end - dst, "%d", cid);
                        if (n > 0) {
                            dst += n;
                            src = close_paren + 2;
                            *out_changed = 1;
                            continue;
                        }
                    }
                }
            }
        }
        *dst++ = *src++;
    }
    *dst = '\0';
    return 0;
}

int uart_builder_build(struct otsl_mapping *mapping,
                       struct otsl_ep_map_entry *ep,
                       cJSON *value,
                       uint8_t *out_frame, int *out_len)
{
    if (!mapping || !out_frame || !out_len) return -1;
    *out_len = 0;

    if (!mapping->downlink_json[0]) {
        LOG_W("uart_builder no downlink json mapping_id=%s", mapping->mapping_id);
        return -1;
    }

    cJSON *downlink = cJSON_Parse(mapping->downlink_json);
    if (!downlink) {
        LOG_E("uart_builder parse downlink failed mapping_id=%s",
              mapping->mapping_id);
        return -1;
    }

    cJSON *frame_expr = cJSON_GetObjectItem(downlink, "frame_expr");
    if (!cJSON_IsString(frame_expr)) {
        LOG_E("uart_builder missing frame_expr mapping_id=%s",
              mapping->mapping_id);
        cJSON_Delete(downlink);
        return -1;
    }

    char resolved[OTSL_FRAME_MAX * 2];
    int changed = 0;
    resolve_cap_id(frame_expr->valuestring, resolved, sizeof(resolved), &changed);
    const char *expr_str = changed ? resolved : frame_expr->valuestring;

    LOG_D("uart_builder frame_expr='%s'", expr_str);

    struct otsl_expr_bytecode bc;
    if (expr_parse(expr_str, &bc) != 0) {
        LOG_E("uart_builder parse frame_expr failed mapping_id=%s expr='%s'",
              mapping->mapping_id, expr_str);
        cJSON_Delete(downlink);
        return -1;
    }

    struct otsl_expr_context ctx;
    expr_execute_init_full(&ctx, value, NULL, NULL, 0, ep->endpoint);

    cJSON *result;
    int rc = expr_execute(&bc, &ctx, &result);
    if (ctx.var_bytes) cJSON_Delete(ctx.var_bytes);
    cJSON_Delete(downlink);

    if (rc != 0 || !result) {
        LOG_E("uart_builder expr execute failed mapping_id=%s",
              mapping->mapping_id);
        return -1;
    }

    if (!cJSON_IsArray(result)) {
        LOG_E("uart_builder frame_expr did not produce array mapping_id=%s",
              mapping->mapping_id);
        cJSON_Delete(result);
        return -1;
    }

    int n = cJSON_GetArraySize(result);
    if (n > OTSL_FRAME_MAX) n = OTSL_FRAME_MAX;

    for (int i = 0; i < n; i++) {
        cJSON *item = cJSON_GetArrayItem(result, i);
        if (cJSON_IsNumber(item)) {
            out_frame[i] = (uint8_t)cJSON_GetNumberValue(item);
        } else {
            out_frame[i] = 0;
        }
    }
    *out_len = n;

    cJSON_Delete(result);

    LOG_I("uart_builder build device_id=%s mapping_id=%s pid=%s len=%d",
          ep->device_id, mapping->mapping_id, mapping->pid, n);
    return 0;
}
