#define MODULE_NAME "PROTO_ZB"
#include "otsl/uplink_parser.h"
#include "otsl/expression_executor.h"
#include "otsl/cap_id_map.h"
#include "log.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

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
        LOG_E("uplink_parser parse expr failed expr='%s'", expr_str);
        return -1;
    }

    struct otsl_expr_context ctx;
    expr_execute_init_full(&ctx, value, raw, bytes_data, bytes_len, ep);
    int rc = expr_execute(&bc, &ctx, out);
    if (ctx.var_bytes) cJSON_Delete(ctx.var_bytes);
    return rc;
}

static int parse_hex(const char *s)
{
    if (!s) return 0;
    return (int)strtol(s, NULL, 16);
}

static uint16_t read_le16(const uint8_t *data, int offset, int max_len)
{
    if (offset + 2 > max_len) return 0;
    return (uint16_t)(data[offset] | ((uint16_t)data[offset + 1] << 8));
}

static int extract_raw_value(const uint8_t *frame, int len, int offset,
                             const char *data_type, cJSON **out)
{
    if (offset >= len) {
        *out = cJSON_CreateNull();
        return -1;
    }

    if (data_type && strcmp(data_type, "bool") == 0) {
        *out = cJSON_CreateNumber(frame[offset] ? 1 : 0);
    } else if (data_type && (strcmp(data_type, "uint8") == 0 ||
                              strcmp(data_type, "int8") == 0)) {
        *out = cJSON_CreateNumber(frame[offset]);
    } else if (data_type && strcmp(data_type, "uint16") == 0) {
        *out = cJSON_CreateNumber(read_le16(frame, offset, len));
    } else {
        *out = cJSON_CreateNumber(frame[offset]);
    }
    return 0;
}

static int match_zcl(const uint8_t *frame, int len,
                     const char *cluster_str, const char *attr_str,
                     const char *cmd_str,
                     int *out_value_offset, const char **out_data_type)
{
    (void)cluster_str;
    if (len < 4) return 0;

    if (cmd_str) {
        int expected_cmd = parse_hex(cmd_str);
        uint8_t actual_cmd = frame[3];

        if (actual_cmd != expected_cmd) return 0;

        if (attr_str) {
            uint16_t expected_attr = (uint16_t)parse_hex(attr_str);
            uint16_t actual_attr  = read_le16(frame, 4, len);
            if (actual_attr != expected_attr) return 0;
            *out_value_offset = 7;
            if (len > 7) {
                *out_data_type = NULL;
            }
            return 1;
        }

        *out_value_offset = 4;
        return 1;
    }

    if (attr_str) {
        uint16_t expected_attr = (uint16_t)parse_hex(attr_str);
        uint16_t actual_attr = read_le16(frame, 4, len);
        if (actual_attr == expected_attr) {
            *out_value_offset = 7;
            return 1;
        }
    }

    return 0;
}

static int match_uart(const uint8_t *frame, int len,
                      const char *header_str, const char *cmd_str,
                      const char *cap_id_pid,
                      int *out_value_offset)
{
    if (len < 4) return 0;

    if (header_str) {
        int expected = parse_hex(header_str);
        if (frame[0] != expected) return 0;
    }

    if (cmd_str) {
        int expected = parse_hex(cmd_str);
        if (frame[2] != expected) return 0;
    }

    if (cap_id_pid) {
        cap_id_t expected_cid;
        if (cap_id_map_pid_to_capid(cap_id_pid, &expected_cid) != OTSL_OK)
            return 0;

        uint16_t actual_cid = read_le16(frame, 4, len);
        if (actual_cid != expected_cid) return 0;
    }

    *out_value_offset = 6;
    return 1;
}

static int apply_transform(const char *transform, const char *transform_expr,
                           const char *transform_map,
                           cJSON *raw_val, const uint8_t *frame, int len,
                           int ep,
                           cJSON **out_value)
{
    if (transform_expr && transform_expr[0]) {
        cJSON *result = NULL;
        if (eval_expr(transform_expr, raw_val, raw_val,
                      frame, len, ep, &result) == 0) {
            *out_value = result;
            return 0;
        }
        cJSON_Delete(result);
    }

    if (transform && transform[0]) {
        if (strcmp(transform, "raw") == 0) {
            *out_value = cJSON_Duplicate(raw_val, 1);
            return 0;
        }
        if (strcmp(transform, "bit_bool") == 0) {
            int v = (int)cJSON_GetNumberValue(raw_val);
            *out_value = (v != 0) ? cJSON_CreateTrue() : cJSON_CreateFalse();
            return 0;
        }
        if (strcmp(transform, "reverse_value_map") == 0) {
            *out_value = cJSON_Duplicate(raw_val, 1);
            return 0;
        }
        if (strcmp(transform, "hsv_to_rgb") == 0) {
            *out_value = cJSON_Duplicate(raw_val, 1);
            return 0;
        }
    }

    if (transform_map && transform_map[0]) {
        cJSON *tmap = cJSON_Parse(transform_map);
        if (tmap && cJSON_IsObject(tmap)) {
            int iv = (int)cJSON_GetNumberValue(raw_val);
            char key[32];
            snprintf(key, sizeof(key), "%d", iv);
            cJSON *mapped = cJSON_GetObjectItem(tmap, key);
            if (mapped) {
                *out_value = cJSON_Duplicate(mapped, 1);
            } else {
                *out_value = cJSON_Duplicate(raw_val, 1);
            }
            cJSON_Delete(tmap);
            return 0;
        }
        if (tmap) cJSON_Delete(tmap);
    }

    *out_value = cJSON_Duplicate(raw_val, 1);
    return 0;
}

int uplink_parser_match_mapping(const uint8_t *raw_frame, int raw_len,
                                const struct otsl_mapping *m,
                                cJSON **out_value, int *out_ep)
{
    if (!m || !raw_frame || raw_len < 4) return 0;
    if (!m->uplink_json[0]) return 0;

    cJSON *uplink = cJSON_Parse(m->uplink_json);
    if (!uplink) return 0;

    int matched = 0;
    int val_offset = 0;
    const char *data_type_str = NULL;

    if (m->protocol == OTSL_PROTO_ZIGBEE) {
        const char *cl_str  = cJSON_GetStringValue(cJSON_GetObjectItem(uplink, "cluster"));
        const char *at_str  = cJSON_GetStringValue(cJSON_GetObjectItem(uplink, "attr"));
        cJSON *attrs_json   = cJSON_GetObjectItem(uplink, "attrs");
        (void)attrs_json;
        const char *cmd_str = cJSON_GetStringValue(cJSON_GetObjectItem(uplink, "cmd"));
        cJSON *cmd_in_json  = cJSON_GetObjectItem(uplink, "cmd_in");

        if (cmd_in_json && cJSON_IsArray(cmd_in_json)) {
            uint8_t actual_cmd = raw_frame[3];
            int n = cJSON_GetArraySize(cmd_in_json);
            for (int i = 0; i < n; i++) {
                cJSON *item = cJSON_GetArrayItem(cmd_in_json, i);
                if (cJSON_IsString(item) &&
                    parse_hex(item->valuestring) == actual_cmd) {
                    matched = 1;
                    val_offset = 4;
                    break;
                }
            }
        } else if (match_zcl(raw_frame, raw_len, cl_str, at_str, cmd_str,
                             &val_offset, &data_type_str)) {
            matched = 1;
        }
    }
    else if (m->protocol == OTSL_PROTO_UART) {
        cJSON *match = cJSON_GetObjectItem(uplink, "match");
        if (match && cJSON_IsObject(match)) {
            const char *hdr  = cJSON_GetStringValue(cJSON_GetObjectItem(match, "header"));
            const char *cmd  = cJSON_GetStringValue(cJSON_GetObjectItem(match, "cmd"));
            const char *cid_pid = cJSON_GetStringValue(cJSON_GetObjectItem(match, "cap_id"));

            if (match_uart(raw_frame, raw_len, hdr, cmd, cid_pid, &val_offset)) {
                matched = 1;
            }
        }
    }

    if (!matched) {
        cJSON_Delete(uplink);
        return 0;
    }

    cJSON *raw_val = NULL;
    cJSON *bit_json = cJSON_GetObjectItem(uplink, "bit");
    cJSON *parse_expr_str = cJSON_GetObjectItem(uplink, "parse_expr");

    if (parse_expr_str && cJSON_IsString(parse_expr_str)) {
        cJSON *parsed_obj = NULL;
        if (eval_expr(parse_expr_str->valuestring, cJSON_CreateNull(), NULL,
                      raw_frame, raw_len, 1, &parsed_obj) == 0 && parsed_obj) {
            if (cJSON_IsObject(parsed_obj)) {
                cJSON *ep_json  = cJSON_GetObjectItem(parsed_obj, "ep");
                cJSON *val_json = cJSON_GetObjectItem(parsed_obj, "value");
                if (ep_json) *out_ep = (int)cJSON_GetNumberValue(ep_json);
                *out_value = val_json ? cJSON_Duplicate(val_json, 1) : cJSON_CreateNull();
            } else {
                *out_value = cJSON_Duplicate(parsed_obj, 1);
            }
            cJSON_Delete(parsed_obj);
            cJSON_Delete(uplink);
            return 1;
        }
        if (parsed_obj) cJSON_Delete(parsed_obj);
    }

    if (bit_json && cJSON_IsNumber(bit_json)) {
        int bit = (int)cJSON_GetNumberValue(bit_json);
        uint8_t b = raw_frame[val_offset];
        int val = (b >> bit) & 1;
        raw_val = cJSON_CreateNumber(val);
    } else {
        extract_raw_value(raw_frame, raw_len, val_offset,
                          data_type_str, &raw_val);
        if (!raw_val) raw_val = cJSON_CreateNull();
    }

    const char *transform = cJSON_GetStringValue(cJSON_GetObjectItem(uplink, "transform"));
    const char *texpr     = cJSON_GetStringValue(cJSON_GetObjectItem(uplink, "transform_expr"));
    cJSON *tmap_raw       = cJSON_GetObjectItem(uplink, "transform_map");
    char tmap_str[256] = "";
    if (tmap_raw) {
        char *ts = cJSON_PrintUnformatted(tmap_raw);
        if (ts) {
            strncpy(tmap_str, ts, sizeof(tmap_str) - 1);
            cJSON_free(ts);
        }
    }

    apply_transform(transform, texpr, tmap_str,
                    raw_val, raw_frame, raw_len,
                    *out_ep, out_value);

    cJSON_Delete(raw_val);
    cJSON_Delete(uplink);
    return 1;
}

int uplink_parser_parse_raw(const uint8_t *raw_frame, int raw_len,
                            uint8_t protocol,
                            char *out_device_id, int device_id_size,
                            char *out_pid, int pid_size,
                            cJSON **out_value,
                            int *out_ep)
{
    (void)device_id_size;
    (void)pid_size;
    if (!raw_frame || raw_len < 4) return -1;
    if (out_device_id) out_device_id[0] = '\0';
    if (out_pid) out_pid[0] = '\0';
    if (out_value) *out_value = NULL;
    if (out_ep) *out_ep = 1;

    LOG_D("uplink_parser parse_raw len=%d proto=%s",
          raw_len, protocol == OTSL_PROTO_ZIGBEE ? "zigbee" : "uart");

    return 0;
}
