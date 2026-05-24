/**
 * zigbee_sim.c — ZigBee 设备仿真器
 *
 * 模拟真实 ZigBee 设备的完整生命周期：
 *   上电 → Beacon 广播 → 网关发现 → Association 入网 →
 *   心跳 Attribute Report → 命令接收/响应 → 退网
 *
 * 所有帧仅打印 hex 字节，不实际发送。
 */

#define MODULE_NAME "SIM"
#include "db_core.h"
#include "db_schema.h"
#include "otsl/cap_id_map.h"
#include "otsl/mapping_pool.h"
#include "local_device_manager/local_device_manager.h"
#include "orchestration/property_handler.h"
#include "orchestration/event_dispatcher.h"
#include "orchestration/cloud_sync_manager.h"
#include "cJSON.h"
#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <pthread.h>
#include <time.h>
#include <ctype.h>

/* ================================================================
 * 仿真设备运行时结构
 * ================================================================ */

#define SIM_MAX_ENDPOINTS 8
#define SIM_MAX_CLUSTERS  16

struct sim_endpoint {
    int    ep;
    char   profile_id[8];
    char   device_id[8];
    int    device_version;
    int    n_in_clusters;
    int    n_out_clusters;
    uint16_t in_clusters[SIM_MAX_CLUSTERS];
    uint16_t out_clusters[SIM_MAX_CLUSTERS];
};

struct sim_device {
    char     device_id[OTSL_DEVICE_ID_MAX];
    char     product_key[64];
    char     profile_id[64];
    char     vendor[32];
    char     vendor_id[8];
    char     model[32];
    char     modelid[32];
    char     manufacturer[64];
    char     date_code[16];
    char     power_source[16];
    char     protocol[16];
    char     fw_version[32];
    char     hw_version[32];
    char     ieee_addr[32];
    char     short_addr[16];
    uint16_t short_addr_val;
    char     pan_id[8];
    int      channel;
    int      zcl_version;
    int      app_version;
    int      stack_version;
    int      heartbeat_interval_sec;
    int      n_endpoints;
    struct sim_endpoint endpoints[SIM_MAX_ENDPOINTS];
};

static struct sim_device s_dev;
static volatile int      s_running;
static volatile int      s_online;
static volatile int      s_heartbeat_running;
static pthread_t         s_heartbeat_thread;
static sqlite3          *s_db;

/* ================================================================
 * 打印工具
 * ================================================================ */

static void dump_hex(const char *label, const uint8_t *data, int len)
{
    printf("\033[1;33m  [ZCL] %s [%d]: \033[0m", label, len);
    for (int i = 0; i < len && i < 64; i++) {
        printf("%02X ", data[i]);
    }
    printf("\n");
}

static int parse_hex_u16(const char *s)
{
    if (!s) return 0;
    return (int)strtol(s, NULL, 16);
}

/* ================================================================
 * 模拟 ZCL 帧构造
 * ================================================================ */

static void sim_build_beacon(uint8_t *frame, int *len,
                             const struct sim_device *dev)
{
    int pos = 0;

    frame[pos++] = 0x00;                    /* FC: Beacon */
    frame[pos++] = 0x80;                    /* FC upper: frame pending */
    frame[pos++] = 0x00;                    /* Beacon Sequence Number */
    frame[pos++] = 0x00;                    /* PAN ID LSB */
    frame[pos++] = 0x00;                    /* PAN ID MSB */
    frame[pos++] = 0xFF;                    /* Superframe Spec LSB */
    frame[pos++] = 0xCF;                    /* Superframe Spec MSB */
    frame[pos++] = 0x0F;                    /* LQI */

    frame[pos++] = (uint8_t)(dev->channel & 0xFF);
    frame[pos++] = (uint8_t)((dev->short_addr_val) & 0xFF);
    frame[pos++] = (uint8_t)((dev->short_addr_val >> 8) & 0xFF);

    char tsdl[12] = "ORVIBO";
    int tlen = (int)strlen(tsdl);
    frame[pos++] = (uint8_t)(tlen + 5);
    frame[pos++] = (uint8_t)(tlen);
    for (int i = 0; i < tlen; i++) frame[pos++] = (uint8_t)tsdl[i];
    frame[pos++] = 0x01;                    /* Protocol ID: ZigBee */
    frame[pos++] = 0x08;                    /* Stack Profile */
    frame[pos++] = (uint8_t)(dev->zcl_version);
    frame[pos++] = (uint8_t)(dev->n_endpoints);

    *len = pos;
}

static void sim_build_association_request(uint8_t *frame, int *len,
                                          const struct sim_device *dev)
{
    int pos = 0;

    frame[pos++] = 0x23;                    /* FC: Association Request */
    frame[pos++] = 0x88;
    frame[pos++] = 0x01;                    /* Sequence */
    frame[pos++] = (uint8_t)(dev->channel & 0xFF);
    frame[pos++] = (uint8_t)((dev->short_addr_val) & 0xFF);
    frame[pos++] = (uint8_t)((dev->short_addr_val >> 8) & 0xFF);
    frame[pos++] = (uint8_t)(dev->channel);
    frame[pos++] = 0x8E;                    /* Capability: RX on idle, Mains */
    frame[pos++] = 0x04;

    *len = pos;
}

static void sim_build_association_response(uint8_t *frame, int *len,
                                           const struct sim_device *dev,
                                           int accept)
{
    int pos = 0;

    frame[pos++] = 0x63;                    /* FC: Association Response */
    frame[pos++] = 0x88;
    frame[pos++] = 0x02;                    /* Sequence */
    frame[pos++] = (uint8_t)((dev->short_addr_val) & 0xFF);
    frame[pos++] = (uint8_t)((dev->short_addr_val >> 8) & 0xFF);
    frame[pos++] = accept ? 0x00 : 0x01;    /* Status: 0=success */
    frame[pos++] = (uint8_t)((dev->short_addr_val) & 0xFF);
    frame[pos++] = (uint8_t)((dev->short_addr_val >> 8) & 0xFF);

    *len = pos;
}

static void sim_build_attribute_report(uint8_t *frame, int *len,
                                       const struct sim_device *dev,
                                       const char *pid, cJSON *value,
                                       int endpoint)
{
    int pos = 0;

    frame[pos++] = 0x18;                    /* FC: Profile-wide */
    frame[pos++] = 0x01;
    frame[pos++] = 0x00;                    /* Sequence */
    frame[pos++] = 0x0A;                    /* Cmd: Report Attributes */

    uint16_t attr_id = 0;
    if (strcmp(pid, "Power") == 0)       attr_id = 0x0000;
    else if (strcmp(pid, "Brightness") == 0)   attr_id = 0x0000;
    else if (strcmp(pid, "ColorTemp") == 0)    attr_id = 0x0007;
    else if (strcmp(pid, "ColorMode") == 0)    attr_id = 0x0008;
    else if (strcmp(pid, "Relay") == 0)        attr_id = 0x0000;
    else                                       attr_id = 0x0000;

    frame[pos++] = (uint8_t)(attr_id & 0xFF);
    frame[pos++] = (uint8_t)((attr_id >> 8) & 0xFF);

    if (cJSON_IsTrue(value)) {
        frame[pos++] = 0x10; frame[pos++] = 0x01;
    } else if (cJSON_IsFalse(value)) {
        frame[pos++] = 0x10; frame[pos++] = 0x00;
    } else if (cJSON_IsNumber(value)) {
        int v = (int)cJSON_GetNumberValue(value);
        if (v <= 0xFF) {
            frame[pos++] = 0x20; frame[pos++] = (uint8_t)v;
        } else {
            frame[pos++] = 0x21;
            frame[pos++] = (uint8_t)(v & 0xFF);
            frame[pos++] = (uint8_t)((v >> 8) & 0xFF);
        }
    } else if (cJSON_IsString(value)) {
        const char *s = cJSON_GetStringValue(value);
        int slen = (int)strlen(s);
        frame[pos++] = 0x42; frame[pos++] = (uint8_t)slen;
        for (int i = 0; i < slen && pos < 128; i++)
            frame[pos++] = (uint8_t)s[i];
    } else {
        frame[pos++] = 0x10; frame[pos++] = 0x00;
    }

    *len = pos;
    (void)dev;
    (void)endpoint;
}

static void sim_build_device_announce(uint8_t *frame, int *len,
                                      const struct sim_device *dev)
{
    int pos = 0;

    frame[pos++] = 0x00;
    frame[pos++] = 0x00;
    frame[pos++] = 0x00;                    /* Sequence */
    frame[pos++] = (uint8_t)((dev->short_addr_val) & 0xFF);
    frame[pos++] = (uint8_t)((dev->short_addr_val >> 8) & 0xFF);

    for (int i = 0; i < 8; i++)
        frame[pos++] = (uint8_t)(dev->ieee_addr[i] ? dev->ieee_addr[i] : 0x00);

    frame[pos++] = dev->channel ? (uint8_t)dev->channel : 0x0F;
    frame[pos++] = 0x01;

    *len = pos;
}

/* ================================================================
 * 心跳线程
 * ================================================================ */

static void *heartbeat_thread(void *arg)
{
    (void)arg;
    int interval = s_dev.heartbeat_interval_sec;
    if (interval <= 0) interval = 30;

    printf("\033[90m  [heartbeat] started, interval=%ds\033[0m\n", interval);

    while (s_heartbeat_running) {
        sleep((unsigned int)interval);
        if (!s_heartbeat_running || !s_online) break;

        uint8_t frame[128]; int flen = 0;
        cJSON *val = cJSON_CreateTrue();
        sim_build_attribute_report(frame, &flen, &s_dev, "Power", val, 1);
        cJSON_Delete(val);

        dump_hex("heartbeat attr_report", frame, flen);

        event_dispatcher_dispatch(s_dev.device_id, "Power",
                                  cJSON_CreateTrue(), 1);
        printf("\033[90m  [heartbeat] tick: reported Power=true\033[0m\n");
    }

    printf("\033[90m  [heartbeat] stopped\033[0m\n");
    return NULL;
}

static void start_heartbeat(void)
{
    s_heartbeat_running = 1;
    pthread_create(&s_heartbeat_thread, NULL, heartbeat_thread, NULL);
}

static void stop_heartbeat(void)
{
    s_heartbeat_running = 0;
    pthread_join(s_heartbeat_thread, NULL);
}

/* ================================================================
 * 配置加载
 * ================================================================ */

static int load_config(const char *config_path)
{
    FILE *fp = fopen(config_path, "rb");
    if (!fp) {
        fprintf(stderr, "\033[31mCannot open config: %s\033[0m\n", config_path);
        return -1;
    }
    fseek(fp, 0, SEEK_END);
    long len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    char *data = (char *)malloc((size_t)len + 1);
    if (!data) { fclose(fp); return -1; }
    size_t nread = fread(data, 1, (size_t)len, fp);
    fclose(fp);
    data[nread] = '\0';

    cJSON *root = cJSON_Parse(data);
    free(data);
    if (!root) return -1;

    memset(&s_dev, 0, sizeof(s_dev));

    const char *v;

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "device_id"));
    if (v) { size_t cp = strlen(v); if (cp >= OTSL_DEVICE_ID_MAX) cp = OTSL_DEVICE_ID_MAX-1;
             memcpy(s_dev.device_id, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "product_key"));
    if (v) { size_t cp = strlen(v); if (cp >= 64) cp = 63; memcpy(s_dev.product_key, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "profile_id"));
    if (v) { size_t cp = strlen(v); if (cp >= 64) cp = 63; memcpy(s_dev.profile_id, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "vendor"));
    if (v) { size_t cp = strlen(v); if (cp >= 32) cp = 31; memcpy(s_dev.vendor, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "vendor_id"));
    if (v) { size_t cp = strlen(v); if (cp >= 8) cp = 7; memcpy(s_dev.vendor_id, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "model"));
    if (v) { size_t cp = strlen(v); if (cp >= 32) cp = 31; memcpy(s_dev.model, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "modelid"));
    if (v) { size_t cp = strlen(v); if (cp >= 32) cp = 31; memcpy(s_dev.modelid, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "manufacturer"));
    if (v) { size_t cp = strlen(v); if (cp >= 64) cp = 63; memcpy(s_dev.manufacturer, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "date_code"));
    if (v) { size_t cp = strlen(v); if (cp >= 16) cp = 15; memcpy(s_dev.date_code, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "power_source"));
    if (v) { size_t cp = strlen(v); if (cp >= 16) cp = 15; memcpy(s_dev.power_source, v, cp); }

    strcpy(s_dev.protocol, "zigbee");

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "fw_version"));
    if (v) { size_t cp = strlen(v); if (cp >= 32) cp = 31; memcpy(s_dev.fw_version, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "hw_version"));
    if (v) { size_t cp = strlen(v); if (cp >= 32) cp = 31; memcpy(s_dev.hw_version, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "ieee_addr"));
    if (v) { size_t cp = strlen(v); if (cp >= 32) cp = 31; memcpy(s_dev.ieee_addr, v, cp); }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "short_addr"));
    if (v) {
        size_t cp = strlen(v); if (cp >= 16) cp = 15;
        memcpy(s_dev.short_addr, v, cp);
        s_dev.short_addr_val = (uint16_t)parse_hex_u16(v);
    }

    v = cJSON_GetStringValue(cJSON_GetObjectItem(root, "pan_id"));
    if (v) { size_t cp = strlen(v); if (cp >= 8) cp = 7; memcpy(s_dev.pan_id, v, cp); }

    s_dev.channel = cJSON_IsNumber(cJSON_GetObjectItem(root, "channel"))
        ? (int)cJSON_GetNumberValue(cJSON_GetObjectItem(root, "channel")) : 15;
    s_dev.zcl_version = cJSON_IsNumber(cJSON_GetObjectItem(root, "zcl_version"))
        ? (int)cJSON_GetNumberValue(cJSON_GetObjectItem(root, "zcl_version")) : 3;
    s_dev.app_version = cJSON_IsNumber(cJSON_GetObjectItem(root, "app_version"))
        ? (int)cJSON_GetNumberValue(cJSON_GetObjectItem(root, "app_version")) : 1;
    s_dev.stack_version = cJSON_IsNumber(cJSON_GetObjectItem(root, "stack_version"))
        ? (int)cJSON_GetNumberValue(cJSON_GetObjectItem(root, "stack_version")) : 4;
    s_dev.heartbeat_interval_sec = cJSON_IsNumber(cJSON_GetObjectItem(root, "heartbeat_interval_sec"))
        ? (int)cJSON_GetNumberValue(cJSON_GetObjectItem(root, "heartbeat_interval_sec")) : 30;

    cJSON *eps = cJSON_GetObjectItem(root, "endpoints");
    if (eps && cJSON_IsArray(eps)) {
        s_dev.n_endpoints = 0;
        cJSON *ep_item;
        cJSON_ArrayForEach(ep_item, eps) {
            if (s_dev.n_endpoints >= SIM_MAX_ENDPOINTS) break;
            struct sim_endpoint *ep = &s_dev.endpoints[s_dev.n_endpoints++];
            memset(ep, 0, sizeof(*ep));

            cJSON *ep_num = cJSON_GetObjectItem(ep_item, "ep");
            ep->ep = cJSON_IsNumber(ep_num) ? (int)cJSON_GetNumberValue(ep_num) : 1;

            v = cJSON_GetStringValue(cJSON_GetObjectItem(ep_item, "profile_id"));
            if (v) { size_t cp = strlen(v); if (cp >= 8) cp = 7; memcpy(ep->profile_id, v, cp); }

            v = cJSON_GetStringValue(cJSON_GetObjectItem(ep_item, "device_id"));
            if (v) { size_t cp = strlen(v); if (cp >= 8) cp = 7; memcpy(ep->device_id, v, cp); }

            cJSON *d_ver = cJSON_GetObjectItem(ep_item, "device_version");
            ep->device_version = cJSON_IsNumber(d_ver) ? (int)cJSON_GetNumberValue(d_ver) : 1;

            cJSON *in_cl = cJSON_GetObjectItem(ep_item, "in_clusters");
            if (in_cl && cJSON_IsArray(in_cl)) {
                cJSON *cl;
                cJSON_ArrayForEach(cl, in_cl) {
                    if (ep->n_in_clusters >= SIM_MAX_CLUSTERS) break;
                    if (cJSON_IsString(cl))
                        ep->in_clusters[ep->n_in_clusters++] = (uint16_t)parse_hex_u16(cl->valuestring);
                }
            }

            cJSON *out_cl = cJSON_GetObjectItem(ep_item, "out_clusters");
            if (out_cl && cJSON_IsArray(out_cl)) {
                cJSON *cl;
                cJSON_ArrayForEach(cl, out_cl) {
                    if (ep->n_out_clusters >= SIM_MAX_CLUSTERS) break;
                    if (cJSON_IsString(cl))
                        ep->out_clusters[ep->n_out_clusters++] = (uint16_t)parse_hex_u16(cl->valuestring);
                }
            }
        }
    }

    cJSON *states = cJSON_GetObjectItem(root, "initial_states");
    (void)states;

    cJSON_Delete(root);
    return 0;
}

/* ================================================================
 * 入网 / 退网 流程
 * ================================================================ */

static void sim_join_network(void)
{
    uint8_t frame[128];
    int flen;

    printf("\n\033[1;36m═══ 入网流程: Beacon → Association → Device Announce ═══\033[0m\n");

    sim_build_beacon(frame, &flen, &s_dev);
    dump_hex("→ Beacon", frame, flen);
    printf("  %-20s channel=%d  pan_id=%s  short_addr=%s\n",
           "[beacon]", s_dev.channel, s_dev.pan_id, s_dev.short_addr);
    printf("  %-20s Stack v%d  ZCL v%d  endpoints=%d\n",
           "[beacon]", s_dev.stack_version, s_dev.zcl_version, s_dev.n_endpoints);

    sim_build_association_request(frame, &flen, &s_dev);
    dump_hex("→ Assoc Request", frame, flen);
    printf("  %-20s channel=%d  short_addr=%s  capability=0x8E\n",
           "[assoc_req]", s_dev.channel, s_dev.short_addr);

    sim_build_association_response(frame, &flen, &s_dev, 1);
    dump_hex("← Assoc Response (SUCCESS)", frame, flen);
    printf("  %-20s status=SUCCESS  assigned_addr=%s\n",
           "[assoc_rsp]", s_dev.short_addr);

    s_online = 1;

    struct local_device_info info;
    memset(&info, 0, sizeof(info));
    size_t cp = strlen(s_dev.device_id);
    if (cp >= OTSL_DEVICE_ID_MAX) cp = OTSL_DEVICE_ID_MAX - 1;
    memcpy(info.device_id, s_dev.device_id, cp);
    cp = strlen(s_dev.product_key);
    if (cp >= 64) cp = 63;
    memcpy(info.product_key, s_dev.product_key, cp);
    cp = strlen(s_dev.profile_id);
    if (cp >= 64) cp = 63;
    memcpy(info.profile_id, s_dev.profile_id, cp);
    strcpy(info.protocol, "zigbee");
    info.endpoint = (s_dev.n_endpoints > 0) ? s_dev.endpoints[0].ep : 1;
    info.online = 1;

    ldm_add_device(&info);

    ldm_update_state(s_dev.device_id, "Power", "true", 0);
    ldm_update_state(s_dev.device_id, "Brightness", "100", 0);

    ldm_set_online(s_dev.device_id, 1);

    sim_build_device_announce(frame, &flen, &s_dev);
    dump_hex("→ Device Announce", frame, flen);
    printf("  %-20s ieee_addr=%s  short_addr=%s\n",
           "[dev_annce]", s_dev.ieee_addr, s_dev.short_addr);

    start_heartbeat();

    printf("\n\033[1;32m  ✅ JOINED: %s (%s) [%s]\033[0m\n\n",
           s_dev.device_id, s_dev.model, s_dev.short_addr);
}

static void sim_leave_network(void)
{
    uint8_t frame[128];
    int flen;

    printf("\n\033[1;36m═══ 退网流程: Leave Request → Leave Response ═══\033[0m\n");

    stop_heartbeat();

    frame[0] = 0x63; frame[1] = 0x88; frame[2] = 0x03;
    frame[3] = 0x00;                    /* Leave, no rejoin */
    flen = 4;
    dump_hex("→ Leave Request", frame, flen);

    ldm_set_online(s_dev.device_id, 0);
    s_online = 0;

    frame[3] = 0x00;                    /* Success */
    dump_hex("← Leave Response (SUCCESS)", frame, flen);

    printf("\n\033[1;33m  ✅ LEFT: %s\033[0m\n\n", s_dev.device_id);
}

/* ================================================================
 * 命令处理 + 上行上报
 * ================================================================ */

static void sim_report_state(const char *pid, cJSON *value)
{
    uint8_t frame[128];
    int flen;
    sim_build_attribute_report(frame, &flen, &s_dev, pid, value, 1);
    dump_hex("← Attribute Report (uplink)", frame, flen);

    event_dispatcher_dispatch(s_dev.device_id, pid, value, 1);

    char *vs = cJSON_PrintUnformatted(value);
    printf("  %-20s %s=%s\n", "[report]", pid, vs ? vs : "null");
    if (vs) cJSON_free(vs);
}

static int sim_handle_set(const char *pid, cJSON *value)
{
    printf("\n\033[1;35m  >>> SET: %s = \033[0m", pid);
    char *vs = cJSON_PrintUnformatted(value);
    printf("%s\n", vs ? vs : "null");
    if (vs) cJSON_free(vs);

    int rc = property_handler_set(s_dev.device_id, pid, value);
    if (rc != OTSL_OK) {
        printf("  \033[31m✗ property_handler_set failed rc=%d\033[0m\n", rc);
        return rc;
    }

    printf("  %-20s resolved via mapping_pool → zigbee_builder\n", "[resolve]");

    char db_val[64];
    if (ldm_get_state(s_dev.device_id, pid, db_val, sizeof(db_val)) == OTSL_OK) {
        printf("  %-20s ldm state updated: %s=%s\n", "[state]", pid, db_val);
    }

    cJSON *ack = NULL;
    if (cJSON_IsTrue(value)) ack = cJSON_CreateTrue();
    else if (cJSON_IsFalse(value)) ack = cJSON_CreateFalse();
    else if (cJSON_IsNumber(value)) ack = cJSON_CreateNumber(cJSON_GetNumberValue(value));
    else if (cJSON_IsString(value)) ack = cJSON_CreateString(cJSON_GetStringValue(value));
    else ack = cJSON_CreateNull();

    sim_report_state(pid, ack);
    cJSON_Delete(ack);

    printf("\033[1;32m  ✅ OK\033[0m\n");
    return OTSL_OK;
}

/* ================================================================
 * REPL 命令
 * ================================================================ */

static void print_device_info(void)
{
    printf("\n\033[1;36m═══ Device Info ═══\033[0m\n");
    printf("  device_id:       %s\n", s_dev.device_id);
    printf("  model_id (ZCL):  %s\n", s_dev.modelid);
    printf("  model:           %s\n", s_dev.model);
    printf("  manufacturer:    %s\n", s_dev.manufacturer);
    printf("  vendor:          %s (id=%s)\n", s_dev.vendor, s_dev.vendor_id);
    printf("  product_key:     %s\n", s_dev.product_key);
    printf("  profile_id:      %s\n", s_dev.profile_id);
    printf("  fw_version:      %s\n", s_dev.fw_version);
    printf("  hw_version:      %s\n", s_dev.hw_version);
    printf("  zcl_version:     %d\n", s_dev.zcl_version);
    printf("  app_version:     %d\n", s_dev.app_version);
    printf("  stack_version:   %d\n", s_dev.stack_version);
    printf("  date_code:       %s\n", s_dev.date_code);
    printf("  power_source:    %s\n", s_dev.power_source);
    printf("  ieee_addr:       %s\n", s_dev.ieee_addr);
    printf("  short_addr:      %s\n", s_dev.short_addr);
    printf("  pan_id:          %s\n", s_dev.pan_id);
    printf("  channel:         %d\n", s_dev.channel);
    printf("  online:          %s\n", s_online ? "yes" : "no");
    printf("  heartbeat:       %ds\n", s_dev.heartbeat_interval_sec);
    printf("  endpoints:       %d\n", s_dev.n_endpoints);
    for (int i = 0; i < s_dev.n_endpoints; i++) {
        struct sim_endpoint *ep = &s_dev.endpoints[i];
        printf("    [ep %d] profile=%s device=%s ver=%d\n",
               ep->ep, ep->profile_id, ep->device_id, ep->device_version);
        printf("           in_clusters:  ");
        for (int j = 0; j < ep->n_in_clusters; j++)
            printf("0x%04X ", ep->in_clusters[j]);
        printf("\n           out_clusters: ");
        for (int j = 0; j < ep->n_out_clusters; j++)
            printf("0x%04X ", ep->out_clusters[j]);
        printf("\n");
    }
    printf("\n");
}

static void print_status(void)
{
    printf("\n\033[1;36m═══ Status ═══\033[0m\n");
    static const char *pids[] = {"Power","Brightness","ColorTemp","ColorMode","Relay","FanSpeed",
                                  "CurtainPosition","CurtainAction","AirConMode","TargetTemp",
                                  "WaterTemp","Humidity","Temperature","ContactState","Motion",
                                  "BatteryLevel","Online",NULL};
    for (int i = 0; pids[i]; i++) {
        char val[64];
        if (ldm_get_state(s_dev.device_id, pids[i], val, sizeof(val)) == OTSL_OK) {
            printf("  %-20s = %s\n", pids[i], val);
        }
    }
    printf("\n");
}

static void usage(void)
{
    printf("\n\033[36mCommands:\033[0m\n");
    printf("  join          — Beacon → Assoc → Device Announce 入网\n");
    printf("  leave         — Leave Request → Response 退网\n");
    printf("  set <pid> <v> — 发送控制命令 (贯穿 resolve→build→update→report)\n");
    printf("  get <pid>     — 查询当前状态\n");
    printf("  status        — 打印全部状态\n");
    printf("  info          — 打印设备详情\n");
    printf("  heartbeat     — 手动触发一次心跳上报\n");
    printf("  \033[90mexit\033[0m          — 退出\n\n");
}

/* ================================================================
 * 初始化
 * ================================================================ */

static int sim_init(const char *config_path, const char *db_dir)
{
    if (load_config(config_path) != 0) {
        fprintf(stderr, "\033[31mConfig load failed: %s\033[0m\n", config_path);
        return -1;
    }

    int rc = db_init(db_dir, &s_db);
    if (rc != OTSL_OK) { fprintf(stderr, "db_init failed\n"); return -1; }

    rc = db_schema_ensure(s_db, "sql/schema.sql");
    if (rc != OTSL_OK) { fprintf(stderr, "schema failed\n"); return -1; }

    char path_buf[256];
    snprintf(path_buf, sizeof(path_buf), "configs/cap_id_map.json");
    if (access(path_buf, F_OK) != 0) snprintf(path_buf, sizeof(path_buf), "../configs/cap_id_map.json");
    cap_id_map_load(path_buf);

    snprintf(path_buf, sizeof(path_buf), "configs/mappings");
    if (access(path_buf, F_OK) != 0) snprintf(path_buf, sizeof(path_buf), "../configs/mappings");
    mapping_pool_load(path_buf);

    ldm_init(s_db);
    property_handler_init();
    event_dispatcher_init();
    csm_init();
    csm_set_cloud_connected(1);

    return 0;
}

static void sim_shutdown(void)
{
    if (s_online) {
        sim_leave_network();
    }
    ldm_shutdown();
    if (s_db) { db_close(s_db); s_db = NULL; }
    printf("\033[90m  [sim] shutdown complete\033[0m\n");
}

/* ================================================================
 * 入口
 * ================================================================ */

int main(int argc, char **argv)
{
    const char *config = "configs/sim_devices/color_light.json";
    const char *db_dir = "/tmp/otsl_sim_db";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--config") == 0 && i + 1 < argc)
            config = argv[++i];
        else if (strcmp(argv[i], "--db") == 0 && i + 1 < argc)
            db_dir = argv[++i];
    }

    printf("\033[1;32m"
           "╔════════════════════════════════════════╗\n"
           "║   OTSL ZigBee 设备仿真器 v1.0         ║\n"
           "║   模拟完整 Beacon/Assoc/Lifecycle      ║\n"
           "╚════════════════════════════════════════╝\033[0m\n");

    if (sim_init(config, db_dir) != 0) {
        return 1;
    }

    printf("\033[1;34m  Device Config Loaded:\033[0m %s (%s)\n",
           s_dev.device_id, s_dev.modelid);
    printf("  \033[90mType 'help' for commands, 'join' to start\033[0m\n");

    s_running = 1;

    char line[512];
    while (s_running) {
        if (!s_online)
            printf("\033[90m[offline]\033[0m > ");
        else
            printf("\033[32m[online %s]\033[0m > ", s_dev.device_id);
        fflush(stdout);

        if (!fgets(line, sizeof(line), stdin)) break;
        size_t llen = strlen(line);
        while (llen > 0 && (line[llen-1] == '\n' || line[llen-1] == '\r'))
            line[--llen] = '\0';

        char *args[4] = {NULL, NULL, NULL, NULL};
        char *p = line;
        int argc2 = 0;
        while (*p && argc2 < 4) {
            while (*p == ' ') p++;
            if (!*p) break;
            args[argc2++] = p;
            while (*p && *p != ' ') p++;
            if (*p) *p++ = '\0';
        }

        if (!args[0] || !args[0][0]) continue;

        const char *cmd = args[0];

        if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
            usage();
        } else if (strcmp(cmd, "join") == 0) {
            if (s_online) {
                printf("  Already online. Use 'leave' first.\n");
            } else {
                sim_join_network();
            }
        } else if (strcmp(cmd, "leave") == 0) {
            if (!s_online) {
                printf("  Already offline.\n");
            } else {
                sim_leave_network();
            }
        } else if (strcmp(cmd, "set") == 0 && argc2 >= 3) {
            if (!s_online) {
                printf("  Offline — use 'join' first.\n");
                continue;
            }

            const char *pid = args[1];
            const char *vstr = args[2];

            cJSON *val = NULL;
            if (strcmp(vstr, "true") == 0)       val = cJSON_CreateTrue();
            else if (strcmp(vstr, "false") == 0)  val = cJSON_CreateFalse();
            else if (strchr(vstr, '.') || strchr(vstr, '-'))
                val = cJSON_CreateNumber(atof(vstr));
            else
                val = cJSON_CreateNumber(atoi(vstr));

            if (val) {
                sim_handle_set(pid, val);
                cJSON_Delete(val);
            }
        } else if (strcmp(cmd, "get") == 0 && argc2 >= 2) {
            char val[256];
            if (ldm_get_state(s_dev.device_id, args[1], val, sizeof(val)) == OTSL_OK) {
                printf("  %s = %s\n", args[1], val);
            } else {
                printf("  \033[90m%s = (unknown)\033[0m\n", args[1]);
            }
        } else if (strcmp(cmd, "status") == 0) {
            print_status();
        } else if (strcmp(cmd, "info") == 0) {
            print_device_info();
        } else if (strcmp(cmd, "heartbeat") == 0) {
            if (!s_online) {
                printf("  Offline.\n");
                continue;
            }
            uint8_t frame[128]; int flen;
            cJSON *val = cJSON_CreateTrue();
            sim_build_attribute_report(frame, &flen, &s_dev, "Power", val, 1);
            dump_hex("heartbeat (manual)", frame, flen);
            event_dispatcher_dispatch(s_dev.device_id, "Power", val, 1);
            cJSON_Delete(val);
            printf("  done\n");
        } else if (strcmp(cmd, "exit") == 0 || strcmp(cmd, "quit") == 0) {
            s_running = 0;
        } else {
            printf("  Unknown command: %s (type 'help')\n", cmd);
        }
    }

    sim_shutdown();
    return 0;
}
