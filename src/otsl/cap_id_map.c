#define MODULE_NAME "CAP"
#include "otsl/cap_id_map.h"
#include "cJSON.h"
#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAP_ID_MAP_MAX_ENTRIES 256

struct cap_id_entry {
    char     pid[OTSL_PID_MAX];
    cap_id_t cap_id;
};

static struct cap_id_entry s_entries[CAP_ID_MAP_MAX_ENTRIES];
static int                 s_entry_count;
static char               *s_reverse_pids[OTSL_MAX_CAP_ID];

int cap_id_map_load(const char *json_path)
{
    char *raw = NULL;
    long  raw_len;
    FILE *fp = fopen(json_path, "rb");
    if (!fp) {
        LOG_E("cap_id_map_load failed: cannot open file path=%s", json_path);
        return OTSL_ERR_CONFIG_INVALID;
    }

    fseek(fp, 0, SEEK_END);
    raw_len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    raw = (char *)malloc(raw_len + 1);
    if (!raw) {
        fclose(fp);
        return OTSL_ERR_UNKNOWN;
    }
    size_t nread = fread(raw, 1, raw_len, fp);
    if (nread != (size_t)raw_len && ferror(fp)) {
        LOG_W("cap_id_map_load short read path=%s expected=%ld got=%zu",
              json_path, raw_len, nread);
    }
    raw[raw_len] = '\0';
    fclose(fp);

    cJSON *root = cJSON_Parse(raw);
    free(raw);

    if (!root) {
        LOG_E("cap_id_map_load json parse error path=%s", json_path);
        return OTSL_ERR_PARSE_FAILED;
    }

    cJSON *map_arr = cJSON_GetObjectItem(root, "map");
    if (!map_arr || !cJSON_IsArray(map_arr)) {
        LOG_E("cap_id_map_load missing 'map' array path=%s", json_path);
        cJSON_Delete(root);
        return OTSL_ERR_CONFIG_INVALID;
    }

    s_entry_count = 0;
    memset(s_reverse_pids, 0, sizeof(s_reverse_pids));

    cJSON *item;
    cJSON_ArrayForEach(item, map_arr) {
        if (s_entry_count >= CAP_ID_MAP_MAX_ENTRIES) {
            LOG_E("cap_id_map_load too many entries, max=%d",
                  CAP_ID_MAP_MAX_ENTRIES);
            cJSON_Delete(root);
            return OTSL_ERR_CONFIG_INVALID;
        }

        cJSON *pid_json = cJSON_GetObjectItem(item, "pid");
        cJSON *cid_json = cJSON_GetObjectItem(item, "cap_id");
        if (!cJSON_IsString(pid_json) || !cJSON_IsNumber(cid_json)) {
            LOG_W("cap_id_map_load skipping invalid entry at index=%d",
                  s_entry_count);
            continue;
        }

        const char *pid = pid_json->valuestring;
        cap_id_t    cid = (cap_id_t)cJSON_GetNumberValue(cid_json);

        if (cid >= OTSL_MAX_CAP_ID) {
            LOG_E("cap_id_map_load cap_id out of range pid=%s cap_id=%u max=%d",
                  pid, cid, OTSL_MAX_CAP_ID);
            cJSON_Delete(root);
            return OTSL_ERR_CONFIG_INVALID;
        }

        strncpy(s_entries[s_entry_count].pid, pid, OTSL_PID_MAX - 1);
        s_entries[s_entry_count].pid[OTSL_PID_MAX - 1] = '\0';
        s_entries[s_entry_count].cap_id = cid;

        s_reverse_pids[cid] = s_entries[s_entry_count].pid;

        LOG_D("cap_id_map_load entry pid=%s cap_id=%u", pid, cid);
        s_entry_count++;
    }

    cJSON_Delete(root);

    LOG_I("cap_id_map_load loaded %d entries path=%s",
          s_entry_count, json_path);
    return OTSL_OK;
}

int cap_id_map_pid_to_capid(const char *pid, cap_id_t *out_capid)
{
    if (!pid || !out_capid) return OTSL_ERR_UNKNOWN;

    for (int i = 0; i < s_entry_count; i++) {
        if (strcmp(s_entries[i].pid, pid) == 0) {
            *out_capid = s_entries[i].cap_id;
            return OTSL_OK;
        }
    }
    return OTSL_ERR_UNSUPPORTED_CAP;
}

int cap_id_map_capid_to_pid(cap_id_t cap_id, const char **out_pid)
{
    if (!out_pid) return OTSL_ERR_UNKNOWN;
    if (cap_id >= OTSL_MAX_CAP_ID) return OTSL_ERR_UNSUPPORTED_CAP;

    if (s_reverse_pids[cap_id] == NULL) return OTSL_ERR_UNSUPPORTED_CAP;

    *out_pid = s_reverse_pids[cap_id];
    return OTSL_OK;
}
