#define MODULE_NAME "MAPPING"
#include "otsl/mapping_pool.h"
#include "otsl/cap_id_map.h"
#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

#define OTSL_PROTO_COUNT      2

static struct otsl_mapping  s_mappings[OTSL_MAX_MAPPINGS];
static int                  s_mapping_count;

static struct {
    char mapping_id[OTSL_MAPPING_ID_MAX];
    int  idx;
} s_name_index[OTSL_MAX_MAPPINGS];

static int16_t s_default_table[OTSL_MAX_CAP_ID][OTSL_PROTO_COUNT];

static int parse_protocol(const char *s)
{
    if (!s) return -1;
    if (strcmp(s, "zigbee") == 0) return OTSL_PROTO_ZIGBEE;
    if (strcmp(s, "uart") == 0)   return OTSL_PROTO_UART;
    return -1;
}

static const char *protocol_str(uint8_t proto)
{
    return (proto == OTSL_PROTO_ZIGBEE) ? "zigbee" : "uart";
}

static int read_file(const char *path, char **out_data, long *out_len)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;

    fseek(fp, 0, SEEK_END);
    *out_len = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    *out_data = (char *)malloc(*out_len + 1);
    if (!*out_data) {
        fclose(fp);
        return -1;
    }

    size_t nread = fread(*out_data, 1, *out_len, fp);
    if (nread != (size_t)*out_len && ferror(fp)) {
        free(*out_data);
        fclose(fp);
        return -1;
    }

    (*out_data)[*out_len] = '\0';
    fclose(fp);
    return 0;
}

static int parse_one_mapping(const char *path)
{
    char *data = NULL;
    long  len  = 0;

    if (read_file(path, &data, &len) != 0) {
        LOG_E("mapping_pool cannot read file path=%s", path);
        return -1;
    }

    cJSON *root = cJSON_Parse(data);
    free(data);

    if (!root) {
        LOG_E("mapping_pool json parse failed path=%s", path);
        return -1;
    }

    cJSON *mid  = cJSON_GetObjectItem(root, "mapping_id");
    cJSON *pid  = cJSON_GetObjectItem(root, "pid");
    cJSON *proto= cJSON_GetObjectItem(root, "protocol");
    cJSON *def  = cJSON_GetObjectItem(root, "default");
    cJSON *desc = cJSON_GetObjectItem(root, "description");

    if (!cJSON_IsString(mid) || !cJSON_IsString(pid) || !cJSON_IsString(proto)) {
        LOG_E("mapping_pool missing required fields path=%s", path);
        cJSON_Delete(root);
        return -1;
    }

    if (s_mapping_count >= OTSL_MAX_MAPPINGS) {
        LOG_E("mapping_pool too many mappings max=%d", OTSL_MAX_MAPPINGS);
        cJSON_Delete(root);
        return -1;
    }

    int proto_id = parse_protocol(proto->valuestring);
    if (proto_id < 0) {
        LOG_E("mapping_pool unknown protocol protocol='%s' path=%s",
              proto->valuestring, path);
        cJSON_Delete(root);
        return -1;
    }

    int idx = s_mapping_count;
    struct otsl_mapping *m = &s_mappings[idx];

    strncpy(m->mapping_id, mid->valuestring, OTSL_MAPPING_ID_MAX - 1);
    m->mapping_id[OTSL_MAPPING_ID_MAX - 1] = '\0';

    strncpy(m->pid, pid->valuestring, OTSL_PID_MAX - 1);
    m->pid[OTSL_PID_MAX - 1] = '\0';

    m->protocol   = (uint8_t)proto_id;
    m->is_default = cJSON_IsTrue(def) ? 1 : 0;

    if (cJSON_IsString(desc)) {
        strncpy(m->description, desc->valuestring, 255);
        m->description[255] = '\0';
    } else {
        m->description[0] = '\0';
    }

    cJSON *downlink = cJSON_GetObjectItem(root, "downlink");
    if (downlink && !cJSON_IsNull(downlink)) {
        char *dl_str = cJSON_PrintUnformatted(downlink);
        if (dl_str) {
            strncpy(m->downlink_json, dl_str, OTSL_FRAME_MAX - 1);
            m->downlink_json[OTSL_FRAME_MAX - 1] = '\0';
            cJSON_free(dl_str);
        } else {
            m->downlink_json[0] = '\0';
        }
    } else {
        m->downlink_json[0] = '\0';
    }

    cJSON *uplink = cJSON_GetObjectItem(root, "uplink");
    if (uplink && !cJSON_IsNull(uplink)) {
        char *ul_str = cJSON_PrintUnformatted(uplink);
        if (ul_str) {
            strncpy(m->uplink_json, ul_str, OTSL_FRAME_MAX - 1);
            m->uplink_json[OTSL_FRAME_MAX - 1] = '\0';
            cJSON_free(ul_str);
        } else {
            m->uplink_json[0] = '\0';
        }
    } else {
        m->uplink_json[0] = '\0';
    }

    strncpy(s_name_index[idx].mapping_id, m->mapping_id, OTSL_MAPPING_ID_MAX - 1);
    s_name_index[idx].mapping_id[OTSL_MAPPING_ID_MAX - 1] = '\0';
    s_name_index[idx].idx = idx;

    LOG_D("mapping_pool loaded mapping_id=%s pid=%s protocol=%s default=%d",
          m->mapping_id, m->pid, protocol_str(m->protocol), m->is_default);

    cJSON_Delete(root);
    s_mapping_count++;

    return 0;
}

static int load_directory(const char *dir_path)
{
    DIR *dir = opendir(dir_path);
    if (!dir) {
        LOG_W("mapping_pool cannot open directory path=%s", dir_path);
        return 0;
    }

    int loaded = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;

        const char *ext = strrchr(entry->d_name, '.');
        if (!ext || strcmp(ext, ".json") != 0) continue;

        char full_path[512];
        snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, entry->d_name);

        if (parse_one_mapping(full_path) == 0) {
            loaded++;
        }
    }

    closedir(dir);
    return loaded;
}

int mapping_pool_load(const char *mappings_dir)
{
    s_mapping_count = 0;
    memset(s_name_index, 0, sizeof(s_name_index));
    memset(s_default_table, 0xFF, sizeof(s_default_table));

    LOG_I("mapping_pool loading mappings dir=%s", mappings_dir);

    char path[512];
    int total = 0;

    snprintf(path, sizeof(path), "%s/zigbee", mappings_dir);
    total += load_directory(path);

    snprintf(path, sizeof(path), "%s/uart", mappings_dir);
    total += load_directory(path);

    LOG_I("mapping_pool loaded %d mappings", total);

    int rc = mapping_pool_rebuild_default_table();

    return rc;
}

int mapping_pool_rebuild_default_table(void)
{
    int conflicts = 0;

    memset(s_default_table, 0xFF, sizeof(s_default_table));

    for (int i = 0; i < s_mapping_count; i++) {
        struct otsl_mapping *m = &s_mappings[i];
        if (!m->is_default) continue;

        cap_id_t cap_id;
        int rc = cap_id_map_pid_to_capid(m->pid, &cap_id);
        if (rc != OTSL_OK) {
            LOG_W("mapping_pool default mapping has unknown pid pid=%s mapping_id=%s",
                  m->pid, m->mapping_id);
            continue;
        }

        if (cap_id >= OTSL_MAX_CAP_ID) {
            LOG_W("mapping_pool cap_id out of range pid=%s cap_id=%u",
                  m->pid, cap_id);
            continue;
        }

        int proto = m->protocol;
        int16_t existing = s_default_table[cap_id][proto];

        if (existing >= 0 && existing != i) {
            LOG_W("mapping_pool duplicate default for pid=%s protocol=%s "
                  "existing=%s new=%s",
                  m->pid, protocol_str((uint8_t)proto),
                  s_mappings[existing].mapping_id, m->mapping_id);
            conflicts++;
        }

        s_default_table[cap_id][proto] = (int16_t)i;
    }

    LOG_I("mapping_pool default table rebuilt entries=%d conflicts=%d",
          s_mapping_count, conflicts);
    return (conflicts > 0) ? OTSL_ERR_CONFIG_INVALID : OTSL_OK;
}

const struct otsl_mapping *mapping_pool_resolve(
    const struct otsl_ep_map_entry *ep, cap_id_t cap_id,
    int *out_source)
{
    if (!ep) {
        if (out_source) *out_source = OTSL_RESOLVE_NONE;
        return NULL;
    }

    for (int i = 0; i < ep->n_bindings; i++) {
        if (ep->bindings[i].cap_id == cap_id) {
            int idx = ep->bindings[i].mapping_idx;
            if (idx >= 0 && idx < s_mapping_count) {
                if (out_source) *out_source = OTSL_RESOLVE_PROFILE;
                LOG_D("mapping_pool resolve via profile device_id=%s cap_id=%u "
                      "mapping_id=%s",
                      ep->device_id, cap_id, s_mappings[idx].mapping_id);
                return &s_mappings[idx];
            }
        }
    }

    if (cap_id < OTSL_MAX_CAP_ID) {
        int proto = ep->protocol;
        if (proto >= 0 && proto < OTSL_PROTO_COUNT) {
            int16_t idx = s_default_table[cap_id][proto];
            if (idx >= 0 && idx < s_mapping_count) {
                if (out_source) *out_source = OTSL_RESOLVE_DEFAULT;
                LOG_D("mapping_pool resolve via default device_id=%s cap_id=%u "
                      "mapping_id=%s",
                      ep->device_id, cap_id, s_mappings[idx].mapping_id);
                return &s_mappings[idx];
            }
        }
    }

    LOG_W("mapping_pool resolve failed device_id=%s cap_id=%u protocol=%d "
          "n_bindings=%d",
          ep->device_id, cap_id, ep->protocol, ep->n_bindings);

    if (out_source) *out_source = OTSL_RESOLVE_NONE;
    return NULL;
}

const struct otsl_mapping *mapping_pool_get(const char *mapping_id)
{
    if (!mapping_id) return NULL;

    for (int i = 0; i < s_mapping_count; i++) {
        if (strcmp(s_name_index[i].mapping_id, mapping_id) == 0) {
            return &s_mappings[s_name_index[i].idx];
        }
    }
    return NULL;
}

int mapping_pool_get_index(const char *mapping_id)
{
    if (!mapping_id) return -1;

    for (int i = 0; i < s_mapping_count; i++) {
        if (strcmp(s_name_index[i].mapping_id, mapping_id) == 0) {
            return s_name_index[i].idx;
        }
    }
    return -1;
}

int mapping_pool_get_count(void)
{
    return s_mapping_count;
}

void mapping_pool_dump(void)
{
    LOG_I("mapping_pool dump count=%d", s_mapping_count);
    for (int i = 0; i < s_mapping_count; i++) {
        struct otsl_mapping *m = &s_mappings[i];
        LOG_I("  [%d] mapping_id=%s pid=%s protocol=%s default=%d "
              "has_downlink=%d has_uplink=%d",
              i, m->mapping_id, m->pid, protocol_str(m->protocol),
              m->is_default,
              m->downlink_json[0] ? 1 : 0,
              m->uplink_json[0] ? 1 : 0);
    }
}
