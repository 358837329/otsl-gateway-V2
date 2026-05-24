#define MODULE_NAME "PROTO_ZB"
#include "otsl/zigbee_builder.h"
#include "otsl/expression_executor.h"
#include "log.h"
#include <string.h>
#include <stdlib.h>

static int parse_hex(const char *s)
{
    if (!s) return 0;
    return (int)strtol(s, NULL, 16);
}

static int eval_expr(const char *expr_str, cJSON *value, cJSON *raw,
                     const uint8_t *bytes_data, int bytes_len, int ep,
                     cJSON **out)
{
    if (!expr_str || !expr_str[0]) {
        *out = cJSON_CreateNull();
        return 0;
    }

    struct otsl_expr_bytecode bc;
    if (expr_parse(expr_str, &bc) != 0) {
        LOG_E("zigbee_builder parse expr failed expr='%s'", expr_str);
        return -1;
    }

    struct otsl_expr_context ctx;
    expr_execute_init_full(&ctx, value, raw, bytes_data, bytes_len, ep);
    int rc = expr_execute(&bc, &ctx, out);
    if (ctx.var_bytes) cJSON_Delete(ctx.var_bytes);
    return rc;
}

static int append_byte(uint8_t *buf, int *pos, int cap, uint8_t b)
{
    if (*pos < cap) buf[(*pos)++] = b;
    return 0;
}

static int append_le16(uint8_t *buf, int *pos, int cap, uint16_t v)
{
    append_byte(buf, pos, cap, (uint8_t)(v & 0xFF));
    append_byte(buf, pos, cap, (uint8_t)((v >> 8) & 0xFF));
    return 0;
}

static int append_array(uint8_t *buf, int *pos, int cap, cJSON *arr)
{
    if (!arr || !cJSON_IsArray(arr)) return 0;
    int n = cJSON_GetArraySize(arr);
    for (int i = 0; i < n; i++) {
        cJSON *item = cJSON_GetArrayItem(arr, i);
        if (cJSON_IsNumber(item)) {
            append_byte(buf, pos, cap, (uint8_t)cJSON_GetNumberValue(item));
        }
    }
    return 0;
}

static int build_generic_zcl(const char *cluster_str, uint8_t cmd_id,
                             const uint8_t *payload, int payload_len,
                             uint8_t *out_frame, int *out_len)
{
    int pos = 0;
    parse_hex(cluster_str);

    append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x01);
    append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x01);

    append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x00);

    append_byte(out_frame, &pos, OTSL_FRAME_MAX, cmd_id);

    for (int i = 0; i < payload_len && i < 32; i++) {
        append_byte(out_frame, &pos, OTSL_FRAME_MAX, payload[i]);
    }

    *out_len = pos;
    return 0;
}

static int parse_value_map(cJSON *downlink, cJSON *value, uint8_t *out_byte)
{
    cJSON *val_map = cJSON_GetObjectItem(downlink, "value_map");
    if (!val_map || !cJSON_IsObject(val_map)) return -1;

    const char *key = cJSON_GetStringValue(value);
    cJSON *mapped = key ? cJSON_GetObjectItem(val_map, key) : NULL;
    if (!mapped || !cJSON_IsNumber(mapped)) return -1;

    *out_byte = (uint8_t)cJSON_GetNumberValue(mapped);
    return 0;
}

static int parse_cmd_map(cJSON *downlink, cJSON *value, uint8_t *out_cmd,
                         uint8_t *out_payload, int *out_payload_len)
{
    (void)out_payload;
    (void)out_payload_len;
    cJSON *cmd_map = cJSON_GetObjectItem(downlink, "cmd_map");
    if (!cmd_map || !cJSON_IsObject(cmd_map)) return -1;

    const char *key = cJSON_GetStringValue(value);
    cJSON *mapped = key ? cJSON_GetObjectItem(cmd_map, key) : NULL;
    if (!mapped) return -1;

    const char *cmd_str = cJSON_GetStringValue(mapped);
    if (cmd_str) {
        *out_cmd = (uint8_t)parse_hex(cmd_str);
    } else if (cJSON_IsNumber(mapped)) {
        *out_cmd = (uint8_t)cJSON_GetNumberValue(mapped);
    } else {
        return -1;
    }
    *out_payload_len = 0;
    return 0;
}

int zigbee_builder_build(struct otsl_mapping *mapping,
                         struct otsl_ep_map_entry *ep,
                         cJSON *value,
                         uint8_t *out_frame, int *out_len)
{
    if (!mapping || !out_frame || !out_len) return -1;
    *out_len = 0;

    if (!mapping->downlink_json[0]) {
        LOG_W("zigbee_builder no downlink json mapping_id=%s", mapping->mapping_id);
        return -1;
    }

    cJSON *downlink = cJSON_Parse(mapping->downlink_json);
    if (!downlink) {
        LOG_E("zigbee_builder parse downlink json failed mapping_id=%s",
              mapping->mapping_id);
        return -1;
    }

    cJSON *cluster_json = cJSON_GetObjectItem(downlink, "cluster");
    if (!cJSON_IsString(cluster_json)) {
        LOG_E("zigbee_builder missing cluster field mapping_id=%s",
              mapping->mapping_id);
        cJSON_Delete(downlink);
        return -1;
    }
    const char *cluster_str = cluster_json->valuestring;

    cJSON *attr_json  = cJSON_GetObjectItem(downlink, "attr");
    cJSON *cmd_json   = cJSON_GetObjectItem(downlink, "cmd");
    cJSON *set_json   = cJSON_GetObjectItem(downlink, "set");
    cJSON *cmd_map    = cJSON_GetObjectItem(downlink, "cmd_map");
    cJSON *val_map    = cJSON_GetObjectItem(downlink, "value_map");

    int pos = 0;

    if (set_json && cJSON_IsObject(set_json)) {
        cJSON *cmd_expr  = cJSON_GetObjectItem(set_json, "cmd_expr");
        cJSON *payload_a = cJSON_GetObjectItem(set_json, "payload");
        const char *cmd_expr_str = cJSON_GetStringValue(cmd_expr);

        uint8_t cmd_byte = 0x01;
        if (cmd_expr_str) {
            cJSON *cmd_val;
            if (eval_expr(cmd_expr_str, value, NULL, NULL, 0, ep->endpoint, &cmd_val) == 0) {
                if (cJSON_IsNumber(cmd_val))
                    cmd_byte = (uint8_t)cJSON_GetNumberValue(cmd_val);
                else if (cJSON_IsString(cmd_val))
                    cmd_byte = (uint8_t)parse_hex(cmd_val->valuestring);
                cJSON_Delete(cmd_val);
            }
        }

        append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x01);
        append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x01);
        append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x00);
        append_byte(out_frame, &pos, OTSL_FRAME_MAX, cmd_byte);

        if (payload_a && cJSON_IsArray(payload_a)) {
            append_array(out_frame, &pos, OTSL_FRAME_MAX, payload_a);
        }

        LOG_D("zigbee_builder onoff cluster=%s cmd=0x%02X frame_len=%d",
              cluster_str, cmd_byte, pos);
    }
    else if (cmd_map && cJSON_IsObject(cmd_map)) {
        uint8_t cmd_byte = 0;
        uint8_t pl[16] = {0}; int pl_len = 0;
        if (parse_cmd_map(downlink, value, &cmd_byte, pl, &pl_len) == 0) {
            build_generic_zcl(cluster_str, cmd_byte, pl, pl_len,
                              out_frame, out_len);
            pos = *out_len;
        } else {
            LOG_E("zigbee_builder cmd_map lookup failed mapping_id=%s val=%s",
                  mapping->mapping_id, cJSON_GetStringValue(value));
            cJSON_Delete(downlink);
            return -1;
        }
    }
    else if (cmd_json) {
        uint8_t cmd_byte;
        if (cJSON_IsString(cmd_json))
            cmd_byte = (uint8_t)parse_hex(cmd_json->valuestring);
        else if (cJSON_IsNumber(cmd_json))
            cmd_byte = (uint8_t)cJSON_GetNumberValue(cmd_json);
        else {
            cJSON_Delete(downlink);
            return -1;
        }

        cJSON *payload_expr = cJSON_GetObjectItem(downlink, "payload_expr");
        cJSON *value_expr   = cJSON_GetObjectItem(downlink, "value_expr");
        cJSON *write_attr   = cJSON_GetObjectItem(downlink, "write");

        if (attr_json && write_attr) {
            uint16_t attr_id = 0;
            if (cJSON_IsString(attr_json))
                attr_id = (uint16_t)parse_hex(attr_json->valuestring);
            else if (cJSON_IsNumber(attr_json))
                attr_id = (uint16_t)cJSON_GetNumberValue(attr_json);

            uint8_t data_val = 0;
            int use_map = 0;

            if (val_map && cJSON_IsObject(val_map)) {
                uint8_t mb;
                if (parse_value_map(downlink, value, &mb) == 0) {
                    data_val = mb;
                    use_map = 1;
                }
            }

            if (!use_map && value_expr && cJSON_IsString(value_expr)) {
                cJSON *ev;
                if (eval_expr(value_expr->valuestring, value, NULL,
                              NULL, 0, ep->endpoint, &ev) == 0) {
                    if (cJSON_IsNumber(ev)) data_val = (uint8_t)cJSON_GetNumberValue(ev);
                    cJSON_Delete(ev);
                }
            } else if (!use_map && cJSON_IsNumber(value)) {
                data_val = (uint8_t)cJSON_GetNumberValue(value);
            }

            append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x00);
            append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x00);
            append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x00);
            append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x02);
            append_le16(out_frame, &pos, OTSL_FRAME_MAX, attr_id);
            append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x20);
            append_byte(out_frame, &pos, OTSL_FRAME_MAX, data_val);

            LOG_D("zigbee_builder write_attr cluster=%s attr=0x%04X val=%d",
                  cluster_str, attr_id, data_val);
        } else if (payload_expr && cJSON_IsString(payload_expr)) {
            cJSON *parr;
            if (eval_expr(payload_expr->valuestring, value, NULL,
                          NULL, 0, ep->endpoint, &parr) == 0) {
                append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x01);
                append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x01);
                append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x00);
                append_byte(out_frame, &pos, OTSL_FRAME_MAX, cmd_byte);
                append_array(out_frame, &pos, OTSL_FRAME_MAX, parr);
                cJSON_Delete(parr);
            } else {
                build_generic_zcl(cluster_str, cmd_byte, NULL, 0,
                                  out_frame, out_len);
                pos = *out_len;
            }
        } else {
            build_generic_zcl(cluster_str, cmd_byte, NULL, 0,
                              out_frame, out_len);
            pos = *out_len;
        }
    }
    else if (attr_json && cJSON_IsObject(cJSON_GetObjectItem(downlink, "write"))) {
        uint16_t attr_id = (uint16_t)parse_hex(attr_json->valuestring);
        cJSON *val_expr = cJSON_GetObjectItem(downlink, "value_expr");
        uint8_t data_val = 0;

        if (val_map) {
            uint8_t mb;
            if (parse_value_map(downlink, value, &mb) == 0) data_val = mb;
        } else if (val_expr && cJSON_IsString(val_expr)) {
            cJSON *ev;
            if (eval_expr(val_expr->valuestring, value, NULL, NULL, 0,
                          ep->endpoint, &ev) == 0) {
                if (cJSON_IsNumber(ev)) data_val = (uint8_t)cJSON_GetNumberValue(ev);
                cJSON_Delete(ev);
            }
        }

        append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x00);
        append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x00);
        append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x00);
        append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x02);
        append_le16(out_frame, &pos, OTSL_FRAME_MAX, attr_id);
        append_byte(out_frame, &pos, OTSL_FRAME_MAX, 0x20);
        append_byte(out_frame, &pos, OTSL_FRAME_MAX, data_val);
    }
    else {
        LOG_E("zigbee_builder unsupported downlink format mapping_id=%s",
              mapping->mapping_id);
        cJSON_Delete(downlink);
        return -1;
    }

    cJSON_Delete(downlink);

    if (pos == 0) return -1;

    *out_len = pos;

    LOG_I("zigbee_builder build device_id=%s mapping_id=%s pid=%s len=%d",
          ep->device_id, mapping->mapping_id, mapping->pid, pos);
    return 0;
}
