#define MODULE_NAME "CLI"
#include "db_core.h"
#include "db_schema.h"
#include "otsl/cap_id_map.h"
#include "otsl/mapping_pool.h"
#include "local_device_manager/local_device_manager.h"
#include "home_device_manager/home_device_manager.h"
#include "device_query_service/device_query_service.h"
#include "orchestration/property_handler.h"
#include "orchestration/cloud_sync_manager.h"
#include "log.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static sqlite3 *s_db = NULL;

static int init(const char *db_dir, const char *config_dir)
{
    int rc = db_init(db_dir, &s_db);
    if (rc != OTSL_OK) return rc;

    rc = db_schema_ensure(s_db, "sql/schema.sql");
    if (rc != OTSL_OK) return rc;

    char path_buf[256];
    snprintf(path_buf, sizeof(path_buf), "%s/cap_id_map.json", config_dir);
    cap_id_map_load(path_buf);

    snprintf(path_buf, sizeof(path_buf), "%s/mappings", config_dir);
    mapping_pool_load(path_buf);

    ldm_init(s_db);
    hdm_init(s_db);
    property_handler_init();
    csm_init();
    csm_set_cloud_connected(1);

    return 0;
}

static int cmd_set(const char *device_id, const char *pid, const char *val_str)
{
    cJSON *value = NULL;

    if (strcmp(val_str, "true") == 0)       value = cJSON_CreateTrue();
    else if (strcmp(val_str, "false") == 0)  value = cJSON_CreateFalse();
    else if (strchr(val_str, '.') || strchr(val_str, '-'))
        value = cJSON_CreateNumber(atof(val_str));
    else
        value = cJSON_CreateNumber(atoi(val_str));

    int rc = property_handler_set(device_id, pid, value);
    cJSON_Delete(value);

    if (rc == OTSL_OK) {
        printf("OK: set %s %s=%s\n", device_id, pid, val_str);
    } else {
        printf("ERR: set failed rc=%d device_id=%s pid=%s\n",
               rc, device_id, pid);
    }
    return rc;
}

static int cmd_get(const char *device_id, const char *pid)
{
    char val[256];
    int rc = dqs_get_device_state(device_id, pid, val, sizeof(val));

    if (rc == OTSL_OK) {
        char source[64];
        int is_local;
        dqs_get_device_info(device_id, source, sizeof(source), &is_local);
        printf("%s %s=%s (%s)\n", device_id, pid, val,
               is_local ? "local" : source);
    } else {
        printf("ERR: get failed rc=%d device_id=%s pid=%s\n",
               rc, device_id, pid);
    }
    return rc;
}

static int cmd_list(void)
{
    char ids[256][OTSL_DEVICE_ID_MAX];
    int count = 0;
    dqs_get_all_device_ids(ids, 256, &count);

    printf("Total devices: %d\n", count);
    for (int i = 0; i < count; i++) {
        char source[64];
        int is_local;
        dqs_get_device_info(ids[i], source, sizeof(source), &is_local);
        printf("  %-20s %-10s", ids[i], is_local ? "local" : source);

        struct local_device_info info;
        if (is_local && ldm_get_device_info(ids[i], &info) == OTSL_OK) {
            printf(" proto=%s online=%d", info.protocol, info.online);
        }
        printf("\n");
    }
    return 0;
}

static int cmd_register(const char *model, const char *protocol,
                        const char *manufacturer)
{
    char device_id[OTSL_DEVICE_ID_MAX];
    int n = snprintf(device_id, sizeof(device_id), "ZB-%s-%d",
             manufacturer ? manufacturer : "UNK",
             (int)time(NULL) % 10000);
    if (n < 0 || (size_t)n >= sizeof(device_id))
        strcpy(device_id, "D-UNKNOWN");

    struct local_device_info info;
    memset(&info, 0, sizeof(info));
    size_t cp = strlen(device_id);
    if (cp >= OTSL_DEVICE_ID_MAX) cp = OTSL_DEVICE_ID_MAX - 1;
    memcpy(info.device_id, device_id, cp);
    info.device_id[cp] = '\0';
    snprintf(info.product_key, sizeof(info.product_key), "PK-%s", model);
    snprintf(info.profile_id, sizeof(info.profile_id),
             "ORV.%s.%s",
             (strcmp(protocol, "zigbee") == 0) ? "ZB" : "UART",
             manufacturer ? manufacturer : "DEFAULT");
    cp = strlen(protocol);
    if (cp >= sizeof(info.protocol)) cp = sizeof(info.protocol) - 1;
    memcpy(info.protocol, protocol, cp);
    info.protocol[cp] = '\0';
    info.endpoint = 1;
    info.online = 1;

    int rc = ldm_add_device(&info);
    if (rc == OTSL_OK) {
        printf("OK: registered %s profile=%s protocol=%s\n",
               info.device_id, info.profile_id, info.protocol);
    } else {
        printf("ERR: register failed rc=%d\n", rc);
    }
    return rc;
}

static int cmd_online(const char *device_id, int online)
{
    int rc = ldm_set_online(device_id, online);
    if (rc == OTSL_OK) {
        printf("OK: %s online=%d\n", device_id, online);
    } else {
        printf("ERR: set online failed rc=%d\n", rc);
    }
    return rc;
}

static int cmd_dump(void)
{
    mapping_pool_dump();
    return 0;
}

static void usage(const char *prog)
{
    printf("Usage: %s <command> [args...]\n", prog);
    printf("Commands:\n");
    printf("  register <model> <protocol> <manufacturer>\n");
    printf("  set <device_id> <pid> <value>\n");
    printf("  get <device_id> <pid>\n");
    printf("  online <device_id> <0|1>\n");
    printf("  list\n");
    printf("  dump\n");
    printf("  simulate <modelid> <mac> <vendor> <short_addr>\n");
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        usage(argv[0]);
        return 1;
    }

    const char *db_dir = "/tmp/otsl_cli_db";
    const char *config_dir = "configs";

    if (init(db_dir, config_dir) != 0) {
        fprintf(stderr, "CLI init failed\n");
        return 1;
    }

    const char *cmd = argv[1];
    int rc = 0;

    if (strcmp(cmd, "register") == 0 && argc >= 5) {
        rc = cmd_register(argv[2], argv[3], argv[4]);
    } else if (strcmp(cmd, "set") == 0 && argc >= 5) {
        rc = cmd_set(argv[2], argv[3], argv[4]);
    } else if (strcmp(cmd, "get") == 0 && argc >= 4) {
        rc = cmd_get(argv[2], argv[3]);
    } else if (strcmp(cmd, "online") == 0 && argc >= 4) {
        rc = cmd_online(argv[2], atoi(argv[3]));
    } else if (strcmp(cmd, "list") == 0) {
        rc = cmd_list();
    } else if (strcmp(cmd, "dump") == 0) {
        rc = cmd_dump();
    } else {
        usage(argv[0]);
        rc = 1;
    }

    ldm_shutdown();
    hdm_shutdown();
    if (s_db) { db_checkpoint(s_db); db_close(s_db); s_db = NULL; }

    return rc;
}
