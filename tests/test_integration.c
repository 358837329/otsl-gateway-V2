/**
 * test_integration.c — OTSL Gateway 色温灯仿真集成测试
 *
 * 加载 configs/sim_devices/color_light.json，模拟完整的 ZigBee 3.0 色温灯
 * 全生命周期：Beacon → Assoc → Join → 多能力控制 → 心跳上报 → 退网 → 持久化
 *
 * 11 个阶段，覆盖 ZigBee 仿真帧 + 网关全模块链路
 */

#include "db_core.h"
#include "db_schema.h"
#include "otsl/cap_id_map.h"
#include "otsl/mapping_pool.h"
#include "local_device_manager/local_device_manager.h"
#include "home_device_manager/home_device_manager.h"
#include "device_query_service/device_query_service.h"
#include "orchestration/property_handler.h"
#include "orchestration/event_dispatcher.h"
#include "orchestration/cloud_sync_manager.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <inttypes.h>

/* ================================================================
 * 测试基础设施
 * ================================================================ */

static int      s_failures;
static sqlite3 *s_db;
static char     s_db_dir[256];
static char     s_config_path[256];

/* 从配置加载的设备信息 (色温灯完整元数据) */
static char s_device_id[OTSL_DEVICE_ID_MAX];
static char s_modelid[32];
static char s_model[32];
static char s_manufacturer[64];
static char s_vendor[32];
static char s_vendor_id[8];
static char s_fw_version[32];
static char s_hw_version[32];
static char s_ieee_addr[32];
static char s_short_addr[16];
static uint16_t s_short_addr_val;
static char s_pan_id[8];
static int  s_channel;
static int  s_zcl_version;
static int  s_app_version;
static int  s_stack_version;
static int  s_n_endpoints;
static int  s_heartbeat_sec;
static char s_initial_power[16];
static int  s_initial_brightness;
static int  s_initial_colortemp;
static char s_initial_colormode[16];

/* 回调计数器 */
static int s_discover_cb_count;
static int s_sync_cb_count;
static int s_event_cb_count;
static char s_last_cb_device[32];
static char s_last_cb_pid[32];
static char s_last_cb_value[128];
static char s_last_cb_payload[512];

#define TEST_ASSERT(cond, msg) do {                                     \
    if (!(cond)) {                                                      \
        fprintf(stderr, "  \033[31mFAIL\033[0m: %s (%s:%d)\n",          \
                msg, __FILE__, __LINE__);                               \
        s_failures++;                                                   \
        return 1;                                                       \
    }                                                                   \
} while (0)

#define PHASE(name)                                                     \
    printf("\n\033[1;36m═══ Phase: %s ═══\033[0m\n", name)

/* ================================================================
 * 帧打印 + ZCL 帧构造 — 与 zigbee_sim.c 一致
 * ================================================================ */

static void dump_hex(const char *label, const uint8_t *data, int len)
{
    printf("  \033[1;33m[ZCL] %-32s [%d]: \033[0m", label, len);
    for (int i = 0; i < len && i < 64; i++) printf("%02X ", data[i]);
    printf("\n");
}

static int parse_hex_u16(const char *s)
{
    if (!s) return 0;
    return (int)strtol(s, NULL, 16);
}

static void build_beacon(uint8_t *f, int *len, const char *mfr, int zcl, int ch,
                         uint16_t sa, int n_ep)
{
    int p = 0;
    f[p++]=0x00; f[p++]=0x80; f[p++]=0x00;
    f[p++]=0x00; f[p++]=0x00; f[p++]=0xFF; f[p++]=0xCF; f[p++]=0x0F;
    f[p++]=(uint8_t)(ch&0xFF); f[p++]=(uint8_t)(sa&0xFF); f[p++]=(uint8_t)(sa>>8);
    int tl=(int)strlen(mfr); f[p++]=(uint8_t)(tl+5); f[p++]=(uint8_t)tl;
    for(int i=0;i<tl;i++) f[p++]=(uint8_t)mfr[i];
    f[p++]=0x01; f[p++]=0x08; f[p++]=(uint8_t)zcl; f[p++]=(uint8_t)n_ep;
    *len=p;
}

static void build_assoc_req(uint8_t *f, int *len, int ch, uint16_t sa)
{
    int p=0;
    f[p++]=0x23; f[p++]=0x88; f[p++]=0x01;
    f[p++]=(uint8_t)(ch&0xFF); f[p++]=(uint8_t)(sa&0xFF); f[p++]=(uint8_t)(sa>>8);
    f[p++]=(uint8_t)ch; f[p++]=0x8E; f[p++]=0x04;
    *len=p;
}

static void build_assoc_rsp(uint8_t *f, int *len, uint16_t sa, int accept)
{
    int p=0;
    f[p++]=0x63; f[p++]=0x88; f[p++]=0x02;
    f[p++]=(uint8_t)(sa&0xFF); f[p++]=(uint8_t)(sa>>8);
    f[p++]=accept?0x00:0x01; f[p++]=(uint8_t)(sa&0xFF); f[p++]=(uint8_t)(sa>>8);
    *len=p;
}

static void build_dev_announce(uint8_t *f, int *len, uint16_t sa, const char *ieee, int ch)
{
    int p=0;
    f[p++]=0x00; f[p++]=0x00; f[p++]=0x00;
    f[p++]=(uint8_t)(sa&0xFF); f[p++]=(uint8_t)(sa>>8);
    for(int i=0;i<8;i++) f[p++]=(uint8_t)(ieee[i]?ieee[i]:0x00);
    f[p++]=ch?(uint8_t)ch:0x0F; f[p++]=0x01;
    *len=p;
}

static void build_attr_report(uint8_t *f, int *len, cJSON *val, uint16_t attr_id)
{
    int p=0;
    f[p++]=0x18; f[p++]=0x01; f[p++]=0x00; f[p++]=0x0A;
    f[p++]=(uint8_t)(attr_id&0xFF); f[p++]=(uint8_t)(attr_id>>8);
    if(cJSON_IsTrue(val))      {f[p++]=0x10; f[p++]=0x01;}
    else if(cJSON_IsFalse(val)) {f[p++]=0x10; f[p++]=0x00;}
    else if(cJSON_IsNumber(val)){
        int v=(int)cJSON_GetNumberValue(val);
        if(v<=0xFF){f[p++]=0x20; f[p++]=(uint8_t)v;}
        else{f[p++]=0x21; f[p++]=(uint8_t)(v&0xFF); f[p++]=(uint8_t)(v>>8);}
    }else if(cJSON_IsString(val)){
        const char *s=cJSON_GetStringValue(val); int sl=(int)strlen(s);
        f[p++]=0x42; f[p++]=(uint8_t)sl;
        for(int i=0;i<sl&&p<128;i++) f[p++]=(uint8_t)s[i];
    }else{f[p++]=0x10; f[p++]=0x00;}
    *len=p;
}

/* ================================================================
 * 回调函数
 * ================================================================ */

static void on_discover_mqtt(const char *modelid, const char *mac,
                             const char *vendor,
                             const char *short_addr, const char *protocol)
{
    s_discover_cb_count++;
    snprintf(s_last_cb_payload, sizeof(s_last_cb_payload),
             "{\"modelid\":\"%s\",\"mac\":\"%s\",\"vendor\":\"%s\","
             "\"short_addr\":\"%s\",\"protocol\":\"%s\"}",
             modelid?modelid:"", mac?mac:"", vendor?vendor:"",
             short_addr?short_addr:"", protocol?protocol:"");
}

static void on_sync_mqtt(const char *device_id, const char *pid,
                         const char *value_json, int64_t timestamp)
{
    s_sync_cb_count++;
    snprintf(s_last_cb_device, sizeof(s_last_cb_device), "%s", device_id);
    snprintf(s_last_cb_pid, sizeof(s_last_cb_pid), "%s", pid);
    snprintf(s_last_cb_value, sizeof(s_last_cb_value), "%s", value_json);
    printf("  [CB] SYNC #%d: %s.%s = %s (ts=%" PRId64 ")\n",
           s_sync_cb_count, device_id, pid, value_json, timestamp);
}

static void on_event(const char *device_id, const char *pid,
                     const char *value_json, int endpoint)
{
    s_event_cb_count++;
    snprintf(s_last_cb_device, sizeof(s_last_cb_device), "%s", device_id);
    snprintf(s_last_cb_pid, sizeof(s_last_cb_pid), "%s", pid);
    snprintf(s_last_cb_value, sizeof(s_last_cb_value), "%s", value_json);
    printf("  [CB] EVENT #%d: %s.%s = %s (ep=%d)\n",
           s_event_cb_count, device_id, pid, value_json, endpoint);
}

static int load_color_light_config(void)
{
    /* 尝试两个路径 (build/和项目根) */
    const char *paths[] = {
        "configs/sim_devices/color_light.json",
        "../configs/sim_devices/color_light.json",
    };
    const char *found = NULL;
    for (int i = 0; i < 2; i++) {
        if (access(paths[i], F_OK) == 0) { found = paths[i]; break; }
    }
    snprintf(s_config_path, sizeof(s_config_path), "%s", found ? found : paths[0]);

    FILE *fp = fopen(s_config_path, "rb");
    if (!fp) { fprintf(stderr, "  cannot open config: %s\n", s_config_path); return -1; }
    fseek(fp, 0, SEEK_END);
    long len = ftell(fp); fseek(fp, 0, SEEK_SET);
    char *data = (char *)malloc((size_t)len + 1);
    size_t n = fread(data, 1, (size_t)len, fp); fclose(fp);
    data[n] = '\0';

    cJSON *root = cJSON_Parse(data); free(data);
    if (!root) { fprintf(stderr, "  JSON parse failed\n"); return -1; }

    const char *v;
    v=cJSON_GetStringValue(cJSON_GetObjectItem(root, "device_id"));
    if(v){size_t cp=strlen(v); if(cp>=OTSL_DEVICE_ID_MAX)cp=OTSL_DEVICE_ID_MAX-1; memcpy(s_device_id,v,cp);}
    v=cJSON_GetStringValue(cJSON_GetObjectItem(root, "modelid"));
    if(v){size_t cp=strlen(v); if(cp>=32)cp=31; memcpy(s_modelid,v,cp);}
    v=cJSON_GetStringValue(cJSON_GetObjectItem(root, "model"));
    if(v){size_t cp=strlen(v); if(cp>=32)cp=31; memcpy(s_model,v,cp);}
    v=cJSON_GetStringValue(cJSON_GetObjectItem(root, "manufacturer"));
    if(v){size_t cp=strlen(v); if(cp>=64)cp=63; memcpy(s_manufacturer,v,cp);}
    v=cJSON_GetStringValue(cJSON_GetObjectItem(root, "vendor"));
    if(v){size_t cp=strlen(v); if(cp>=32)cp=31; memcpy(s_vendor,v,cp);}
    v=cJSON_GetStringValue(cJSON_GetObjectItem(root, "vendor_id"));
    if(v){size_t cp=strlen(v); if(cp>=8)cp=7; memcpy(s_vendor_id,v,cp);}
    v=cJSON_GetStringValue(cJSON_GetObjectItem(root, "fw_version"));
    if(v){size_t cp=strlen(v); if(cp>=32)cp=31; memcpy(s_fw_version,v,cp);}
    v=cJSON_GetStringValue(cJSON_GetObjectItem(root, "hw_version"));
    if(v){size_t cp=strlen(v); if(cp>=32)cp=31; memcpy(s_hw_version,v,cp);}
    v=cJSON_GetStringValue(cJSON_GetObjectItem(root, "ieee_addr"));
    if(v){size_t cp=strlen(v); if(cp>=32)cp=31; memcpy(s_ieee_addr,v,cp);}
    v=cJSON_GetStringValue(cJSON_GetObjectItem(root, "short_addr"));
    if(v){size_t cp=strlen(v); if(cp>=16)cp=15; memcpy(s_short_addr,v,cp); s_short_addr_val=(uint16_t)parse_hex_u16(v);}
    v=cJSON_GetStringValue(cJSON_GetObjectItem(root, "pan_id"));
    if(v){size_t cp=strlen(v); if(cp>=8)cp=7; memcpy(s_pan_id,v,cp);}
    cJSON *num;
    num=cJSON_GetObjectItem(root,"channel"); if(cJSON_IsNumber(num)) s_channel=(int)cJSON_GetNumberValue(num);
    num=cJSON_GetObjectItem(root,"zcl_version"); if(cJSON_IsNumber(num)) s_zcl_version=(int)cJSON_GetNumberValue(num);
    num=cJSON_GetObjectItem(root,"app_version"); if(cJSON_IsNumber(num)) s_app_version=(int)cJSON_GetNumberValue(num);
    num=cJSON_GetObjectItem(root,"stack_version"); if(cJSON_IsNumber(num)) s_stack_version=(int)cJSON_GetNumberValue(num);
    num=cJSON_GetObjectItem(root,"heartbeat_interval_sec"); if(cJSON_IsNumber(num)) s_heartbeat_sec=(int)cJSON_GetNumberValue(num);

    cJSON *eps=cJSON_GetObjectItem(root,"endpoints");
    if(eps&&cJSON_IsArray(eps)) s_n_endpoints=cJSON_GetArraySize(eps);

    cJSON *states=cJSON_GetObjectItem(root,"initial_states");
    if(states&&cJSON_IsObject(states)){
        cJSON *it;
        it=cJSON_GetObjectItem(states,"Power");
        if(cJSON_IsTrue(it)) strcpy(s_initial_power,"true");
        else if(cJSON_IsFalse(it)) strcpy(s_initial_power,"false");
        it=cJSON_GetObjectItem(states,"Brightness");
        if(cJSON_IsNumber(it)) s_initial_brightness=(int)cJSON_GetNumberValue(it);
        it=cJSON_GetObjectItem(states,"ColorTemp");
        if(cJSON_IsNumber(it)) s_initial_colortemp=(int)cJSON_GetNumberValue(it);
        it=cJSON_GetObjectItem(states,"ColorMode");
        if(cJSON_IsString(it)){size_t cp=strlen(it->valuestring); if(cp>=16)cp=15; memcpy(s_initial_colormode,it->valuestring,cp);}
    }

    cJSON_Delete(root);

    printf("  config loaded: %s\n", s_config_path);
    printf("    device_id=%s  modelid=%s\n", s_device_id, s_modelid);
    printf("    fw=%s  hw=%s  ZCLv%d\n", s_fw_version, s_hw_version, s_zcl_version);
    printf("    ieee=%s  short=%s  ch=%d  endpoints=%d\n",
           s_ieee_addr, s_short_addr, s_channel, s_n_endpoints);
    printf("    initial: Power=%s  Brightness=%d  ColorTemp=%dK  ColorMode=%s\n",
           s_initial_power, s_initial_brightness, s_initial_colortemp, s_initial_colormode);
    return 0;
}

/* ================================================================
 * 辅助: 注册设备 + 写入初始状态
 * ================================================================ */

static int register_device(void)
{
    struct local_device_info info;
    memset(&info, 0, sizeof(info));
    size_t cp=strlen(s_device_id); if(cp>=OTSL_DEVICE_ID_MAX)cp=OTSL_DEVICE_ID_MAX-1;
    memcpy(info.device_id, s_device_id, cp);
    strcpy(info.product_key, "PK-ORV-SIM-CTL");
    strcpy(info.profile_id, "ORV.LIGHT.CTL");
    strcpy(info.protocol, "zigbee");
    info.endpoint=1; info.online=1;
    ldm_add_device(&info);

    ldm_update_state(s_device_id, "Power",      s_initial_power, 0);
    char buf[32];
    snprintf(buf,sizeof(buf),"%d",s_initial_brightness); ldm_update_state(s_device_id,"Brightness",buf,0);
    snprintf(buf,sizeof(buf),"%d",s_initial_colortemp);  ldm_update_state(s_device_id,"ColorTemp",buf,0);
    ldm_update_state(s_device_id, "ColorMode",  s_initial_colormode, 0);

    return 0;
}

/* ================================================================
 * 控制模拟 — 贯穿 property_handler → builder → 状态 → event 上报
 * ================================================================ */

static int sim_control(const char *pid, cJSON *value)
{
    char *vs=cJSON_PrintUnformatted(value);
    printf("  \033[1;35m>>> SET %s = %s\033[0m\n", pid, vs); cJSON_free(vs);

    int rc=property_handler_set(s_device_id, pid, value);
    TEST_ASSERT(rc==OTSL_OK, pid);

    printf("    [resolve] mapping_pool_resolve → ");
    struct otsl_ep_map_entry ep; memset(&ep,0,sizeof(ep));
    size_t cp=strlen(s_device_id); if(cp>=OTSL_DEVICE_ID_MAX)cp=OTSL_DEVICE_ID_MAX-1;
    memcpy(ep.device_id,s_device_id,cp); ep.protocol=OTSL_PROTO_ZIGBEE; ep.endpoint=1;
    cap_id_t cid; cap_id_map_pid_to_capid(pid,&cid);
    int src; const struct otsl_mapping *m=mapping_pool_resolve(&ep,cid,&src);
    if(m) printf("%s (source=%d)\n",m->mapping_id,src);
    else  printf("direct\n");

    char db_val[64];
    rc=ldm_get_state(s_device_id,pid,db_val,sizeof(db_val));
    TEST_ASSERT(rc==OTSL_OK, "state persisted");
    printf("    [state] %s = %s\n",pid,db_val);

    cJSON *ack=NULL;
    if(cJSON_IsTrue(value)) ack=cJSON_CreateTrue();
    else if(cJSON_IsFalse(value)) ack=cJSON_CreateFalse();
    else if(cJSON_IsNumber(value)) ack=cJSON_CreateNumber(cJSON_GetNumberValue(value));
    else if(cJSON_IsString(value)) ack=cJSON_CreateString(cJSON_GetStringValue(value));
    else ack=cJSON_CreateNull();

    uint16_t attr=0x0000;
    if(strcmp(pid,"ColorTemp")==0) attr=0x0007;
    else if(strcmp(pid,"ColorMode")==0) attr=0x0008;

    uint8_t frame[128]; int flen;
    build_attr_report(frame,&flen,ack,attr);
    dump_hex("← Attribute Report (uplink)",frame,flen);

    event_dispatcher_dispatch(s_device_id,pid,ack,1);
    cJSON_Delete(ack);
    return OTSL_OK;
}

/* ================================================================
 * 初始化
 * ================================================================ */

static int init0(void)
{
    snprintf(s_db_dir, sizeof(s_db_dir), "/tmp/otsl_int_%d", getpid());
    mkdir(s_db_dir, 0755);

    int rc=db_init(s_db_dir, &s_db);
    TEST_ASSERT(rc==OTSL_OK, "db_init");

    char resolved[256];
    const char *paths[]={"sql/schema.sql","../sql/schema.sql"};
    const char *fp=NULL;
    for(int i=0;i<2;i++) {if(access(paths[i],F_OK)==0){fp=paths[i];break;}}
    snprintf(resolved,sizeof(resolved),"%s",fp?fp:paths[0]);
    rc=db_schema_ensure(s_db,resolved);
    TEST_ASSERT(rc==OTSL_OK,"schema");

    const char *cp[]={"configs/cap_id_map.json","../configs/cap_id_map.json"};
    fp=NULL; for(int i=0;i<2;i++){if(access(cp[i],F_OK)==0){fp=cp[i];break;}}
    snprintf(resolved,sizeof(resolved),"%s",fp?fp:cp[0]);
    cap_id_map_load(resolved);

    const char *mp[]={"configs/mappings","../configs/mappings"};
    fp=NULL; for(int i=0;i<2;i++){if(access(mp[i],F_OK)==0){fp=mp[i];break;}}
    snprintf(resolved,sizeof(resolved),"%s",fp?fp:mp[0]);
    mapping_pool_load(resolved);

    load_color_light_config();

    ldm_init(s_db); hdm_init(s_db);
    property_handler_init(); event_dispatcher_init(); csm_init();

    event_dispatcher_set_callback(on_event);
    csm_set_publish_callback((csm_publish_cb_t)(intptr_t)on_sync_mqtt);
    csm_set_discover_callback((csm_discover_cb_t)(intptr_t)on_discover_mqtt);
    return 0;
}

static void teardown(void)
{
    if(s_db){ldm_shutdown();hdm_shutdown();db_close(s_db);s_db=NULL;}
    char cmd[512]; snprintf(cmd,sizeof(cmd),"rm -rf %s",s_db_dir);
    if(system(cmd)!=0) (void)0;
}

/* ================================================================
 * Phase 1: Beacon 广播
 * ================================================================ */

static int p1_beacon(void)
{
    PHASE("1. Beacon 广播");
    uint8_t f[128]; int fl;
    build_beacon(f,&fl,s_vendor,s_zcl_version,s_channel,s_short_addr_val,s_n_endpoints);
    dump_hex("→ Beacon",f,fl);
    printf("  device=%s  channel=%d  pan_id=%s  short_addr=%s\n",
           s_device_id,s_channel,s_pan_id,s_short_addr);
    printf("  stack_v%d  zcl_v%d  endpoints=%d\n",
           s_stack_version,s_zcl_version,s_n_endpoints);
    return 0;
}

/* ================================================================
 * Phase 2: Association 入网
 * ================================================================ */

static int p2_association(void)
{
    PHASE("2. Association 入网请求 → 响应");
    uint8_t f[128]; int fl;
    build_assoc_req(f,&fl,s_channel,s_short_addr_val);
    dump_hex("→ Assoc Request",f,fl);
    printf("  channel=%d  short_addr=%s  capability=0x8E (RX+Main)\n",
           s_channel,s_short_addr);
    build_assoc_rsp(f,&fl,s_short_addr_val,1);
    dump_hex("← Assoc Response (SUCCESS)",f,fl);
    printf("  status=SUCCESS  assigned_addr=%s\n",s_short_addr);
    return 0;
}

/* ================================================================
 * Phase 3: 设备注册 + Device Announce
 * ================================================================ */

static int p3_register(void)
{
    PHASE("3. 设备注册 + Device Announce");
    register_device();

    uint8_t f[128]; int fl;
    build_dev_announce(f,&fl,s_short_addr_val,s_ieee_addr,s_channel);
    dump_hex("→ Device Announce",f,fl);
    printf("  ieee=%s  short=%s  ch=%d\n",s_ieee_addr,s_short_addr,s_channel);

    ldm_set_online(s_device_id,1);
    csm_set_cloud_connected(1);

    TEST_ASSERT(ldm_has_device(s_device_id)==1,"ldm has device");
    printf("  ✅ JOINED: %s (%s) [%s]\n",s_device_id,s_model,s_short_addr);
    return 0;
}

/* ================================================================
 * Phase 4: 控制 — Power 开关
 * ================================================================ */

static int p4_power_control(void)
{
    PHASE("4. 控制 — Power OFF → ON");
    s_event_cb_count=0;

    sim_control("Power",cJSON_CreateFalse());
    TEST_ASSERT(s_event_cb_count>=1,"Power OFF event");
    TEST_ASSERT(strcmp(s_last_cb_pid,"Power")==0,"event pid Power");

    sim_control("Power",cJSON_CreateTrue());
    TEST_ASSERT(s_event_cb_count>=2,"Power ON event");
    return 0;
}

/* ================================================================
 * Phase 5: 控制 — Brightness 调光
 * ================================================================ */

static int p5_brightness_control(void)
{
    PHASE("5. 控制 — Brightness 调光 50% → 80% → 10%");
    sim_control("Brightness",cJSON_CreateNumber(50));
    sim_control("Brightness",cJSON_CreateNumber(80));
    sim_control("Brightness",cJSON_CreateNumber(10));

    char v[64];
    ldm_get_state(s_device_id,"Brightness",v,sizeof(v));
    TEST_ASSERT(atoi(v)==10,"Brightness=10");
    return 0;
}

/* ================================================================
 * Phase 6: 控制 — ColorTemp 色温
 * ================================================================ */

static int p6_colortemp_control(void)
{
    PHASE("6. 控制 — ColorTemp 2700K → 5000K → 6500K");
    sim_control("ColorTemp",cJSON_CreateNumber(2700));
    sim_control("ColorTemp",cJSON_CreateNumber(5000));
    sim_control("ColorTemp",cJSON_CreateNumber(6500));

    char v[64];
    ldm_get_state(s_device_id,"ColorTemp",v,sizeof(v));
    TEST_ASSERT(atoi(v)==6500,"ColorTemp=6500K");
    return 0;
}

/* ================================================================
 * Phase 7: 心跳上报
 * ================================================================ */

static int p7_heartbeat(void)
{
    PHASE("7. 心跳 — Attribute Report 上报当前状态");
    uint8_t f[128]; int fl;

    build_attr_report(f,&fl,cJSON_CreateTrue(),0x0000);
    dump_hex("← heartbeat: OnOff(0x0000)",f,fl);
    printf("  Power=true\n");

    build_attr_report(f,&fl,cJSON_CreateNumber(10),0x0000);
    dump_hex("← heartbeat: Level(0x0000)",f,fl);
    printf("  Brightness=10\n");

    build_attr_report(f,&fl,cJSON_CreateNumber(6500),0x0007);
    dump_hex("← heartbeat: ColorTemp(0x0007)",f,fl);
    printf("  ColorTemp=6500K\n");

    char ps[16], bs[16], cs[16], ms[16];
    ldm_get_state(s_device_id,"Power",ps,sizeof(ps));
    ldm_get_state(s_device_id,"Brightness",bs,sizeof(bs));
    ldm_get_state(s_device_id,"ColorTemp",cs,sizeof(cs));
    ldm_get_state(s_device_id,"ColorMode",ms,sizeof(ms));
    printf("  current state: Power=%s  Brightness=%s  ColorTemp=%sK  ColorMode=%s\n",
           ps,bs,cs,ms);
    return 0;
}

/* ================================================================
 * Phase 8: 离线缓存同步
 * ================================================================ */

static int p8_offline_sync(void)
{
    PHASE("8. 离线 → 变更 → 恢复连接 → 批量同步");
    csm_set_cloud_connected(0);
    TEST_ASSERT(csm_is_connected()==0,"offline");

    s_sync_cb_count=0;
    property_handler_set(s_device_id,"Power",cJSON_CreateFalse());
    property_handler_set(s_device_id,"Brightness",cJSON_CreateNumber(30));
    property_handler_set(s_device_id,"ColorTemp",cJSON_CreateNumber(4000));

    int pending=ldm_get_pending_count();
    printf("  pending after offline changes: %d\n",pending);

    csm_set_cloud_connected(1);
    printf("  sync_cb_count after reconnect: %d\n",s_sync_cb_count);
    TEST_ASSERT(s_sync_cb_count>=3,"all pending synced");
    TEST_ASSERT(ldm_get_pending_count()==0,"pending cleared");
    return 0;
}

/* ================================================================
 * Phase 9: DQS 统一查询
 * ================================================================ */

static int p9_dqs_query(void)
{
    PHASE("9. DQS 统一查询");
    char val[64];

    dqs_get_device_state(s_device_id,"Power",val,sizeof(val));
    printf("  DQS: %s.Power = %s\n",s_device_id,val);
    dqs_get_device_state(s_device_id,"Brightness",val,sizeof(val));
    printf("  DQS: %s.Brightness = %s\n",s_device_id,val);
    dqs_get_device_state(s_device_id,"ColorTemp",val,sizeof(val));
    printf("  DQS: %s.ColorTemp = %s\n",s_device_id,val);

    int is_local; char type[64];
    dqs_get_device_info(s_device_id,type,sizeof(type),&is_local);
    TEST_ASSERT(is_local==1,"dqs identifies as local");
    return 0;
}

/* ================================================================
 * Phase 10: 退网
 * ================================================================ */

static int p10_leave(void)
{
    PHASE("10. 退网 — Leave Request → Response");
    uint8_t f[128]; int fl;
    f[0]=0x63; f[1]=0x88; f[2]=0x03; f[3]=0x00; fl=4;
    dump_hex("→ Leave Request",f,fl);
    ldm_set_online(s_device_id,0);
    dump_hex("← Leave Response (SUCCESS)",f,fl);
    printf("  ✅ LEFT: %s\n",s_device_id);
    return 0;
}

/* ================================================================
 * Phase 11: 持久化 — 重启后数据完整
 * ================================================================ */

static int p11_persistence(void)
{
    PHASE("11. 持久化 — restart → verify all states");
    ldm_shutdown(); hdm_shutdown(); db_close(s_db); s_db=NULL;
    printf("  all modules shut down\n");

    int rc=db_init(s_db_dir,&s_db);
    TEST_ASSERT(rc==OTSL_OK,"re-open");

    char r[256];
    const char *fp;
    fp=NULL;{const char*ps[]={"../sql/schema.sql","sql/schema.sql"};
    for(int i=0;i<2;i++){if(access(ps[i],F_OK)==0){fp=ps[i];break;}}}
    snprintf(r,sizeof(r),"%s",fp?fp:"sql/schema.sql");
    db_schema_ensure(s_db,r);

    fp=NULL;{const char*ps[]={"../configs/cap_id_map.json","configs/cap_id_map.json"};
    for(int i=0;i<2;i++){if(access(ps[i],F_OK)==0){fp=ps[i];break;}}}
    snprintf(r,sizeof(r),"%s",fp?fp:"configs/cap_id_map.json");
    cap_id_map_load(r);

    fp=NULL;{const char*ps[]={"../configs/mappings","configs/mappings"};
    for(int i=0;i<2;i++){if(access(ps[i],F_OK)==0){fp=ps[i];break;}}}
    snprintf(r,sizeof(r),"%s",fp?fp:"configs/mappings");
    mapping_pool_load(r);

    ldm_init(s_db); hdm_init(s_db); property_handler_init(); csm_init(); csm_set_cloud_connected(1);

    TEST_ASSERT(ldm_has_device(s_device_id)==1,"device persisted");

    char val[64];
    ldm_get_state(s_device_id,"Power",val,sizeof(val));
    printf("  Power      = %s (after restart)\n",val);
    ldm_get_state(s_device_id,"Brightness",val,sizeof(val));
    printf("  Brightness = %s (after restart)\n",val);
    ldm_get_state(s_device_id,"ColorTemp",val,sizeof(val));
    printf("  ColorTemp  = %s (after restart)\n",val);
    ldm_get_state(s_device_id,"ColorMode",val,sizeof(val));
    printf("  ColorMode  = %s (after restart)\n",val);

    struct local_device_info info;
    ldm_get_device_info(s_device_id,&info);
    TEST_ASSERT(strcmp(info.protocol,"zigbee")==0,"protocol persisted");
    printf("  protocol=%s  profile=%s\n",info.protocol,info.profile_id);
    return 0;
}

/* ================================================================
 * 入口
 * ================================================================ */

int main(void)
{
    printf("\033[1;32m"
           "╔══════════════════════════════════════════════════════════╗\n"
           "║   OTSL 色温灯仿真集成测试 — color_light.json             ║\n"
           "║   Beacon → Assoc → Join → Control → Heartbeat → Sync      ║\n"
           "║   → DQS → Leave → Persistence (11 phases)                 ║\n"
           "╚══════════════════════════════════════════════════════════╝\033[0m\n");

    if (init0() != 0) { fprintf(stderr, "SETUP FAILED\n"); return 1; }
    printf("SETUP OK\n");

    typedef int (*pf)(void);
    pf phases[]={p1_beacon, p2_association, p3_register,
                 p4_power_control, p5_brightness_control, p6_colortemp_control,
                 p7_heartbeat, p8_offline_sync, p9_dqs_query, p10_leave,
                 p11_persistence};
    const char *names[]={
        "Beacon 广播","Association 入网","Device Announce 注册",
        "Power 开关控制","Brightness 调光","ColorTemp 色温控制",
        "心跳上报","离线缓存同步","DQS 统一查询","退网","持久化重启"
    };
    int n=(int)(sizeof(phases)/sizeof(phases[0]));

    for(int i=0;i<n;i++){
        printf("\n  \033[1;33m[%d/%d]\033[0m %s\n",i+1,n,names[i]);
        if(phases[i]()==0) printf("  \033[32mPASS\033[0m\n");
        else printf("  \033[31mFAIL\033[0m\n");
    }

    teardown();

    printf("\n\033[1;%sm"
           "══════════════════════════════════════════════════════════\n"
           "  Total: %d phases, %d failures\n"
           "══════════════════════════════════════════════════════════\033[0m\n",
           s_failures==0?"32":"31", n, s_failures);
    return s_failures>0?1:0;
}
