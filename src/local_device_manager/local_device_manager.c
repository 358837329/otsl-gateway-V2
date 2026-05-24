#define MODULE_NAME "DEVICE"
#include "local_device_manager/local_device_manager.h"
#include "local_device_manager/local_device_db.h"
#include "db_core.h"
#include "cJSON.h"
#include "otsl/otsl_types.h"
#include "log.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static sqlite3              *s_db;
static struct local_device_info s_devices[LDM_MAX_DEVICES];
static int                      s_device_count;

struct state_cache_entry {
    char device_id[OTSL_DEVICE_ID_MAX];
    char pid[OTSL_PID_MAX];
    char value[256];
};
static struct state_cache_entry s_state_cache[LDM_MAX_DEVICES * 16];
static int                      s_state_count;

static struct ldm_pending_discovery s_pending_discoveries[LDM_MAX_PENDING_DISCOVERIES];
static int                          s_pending_disc_count;

static int find_device(const char *device_id)
{
    for (int i = 0; i < s_device_count; i++) {
        if (strcmp(s_devices[i].device_id, device_id) == 0)
            return i;
    }
    return -1;
}

static void update_device_cache(struct local_device_info *info)
{
    int idx = find_device(info->device_id);
    if (idx >= 0) {
        memcpy(&s_devices[idx], info, sizeof(*info));
    } else if (s_device_count < LDM_MAX_DEVICES) {
        memcpy(&s_devices[s_device_count], info, sizeof(*info));
        s_device_count++;
    }
}

static void update_state_cache(const char *device_id, const char *pid,
                               const char *value_json)
{
    for (int i = 0; i < s_state_count; i++) {
        if (strcmp(s_state_cache[i].device_id, device_id) == 0 &&
            strcmp(s_state_cache[i].pid, pid) == 0) {
            strncpy(s_state_cache[i].value, value_json, 255);
            s_state_cache[i].value[255] = '\0';
            return;
        }
    }

    if (s_state_count < (int)(sizeof(s_state_cache) / sizeof(s_state_cache[0]))) {
        struct state_cache_entry *e = &s_state_cache[s_state_count++];
        strncpy(e->device_id, device_id, OTSL_DEVICE_ID_MAX - 1);
        strncpy(e->pid, pid, OTSL_PID_MAX - 1);
        strncpy(e->value, value_json, 255);
        e->device_id[OTSL_DEVICE_ID_MAX - 1] = '\0';
        e->pid[OTSL_PID_MAX - 1] = '\0';
        e->value[255] = '\0';
    }
}

int ldm_init(sqlite3 *db)
{
    s_db = db;
    s_device_count = 0;
    s_state_count  = 0;
    memset(s_devices, 0, sizeof(s_devices));
    memset(s_state_cache, 0, sizeof(s_state_cache));

    char ids[LDM_MAX_DEVICES][OTSL_DEVICE_ID_MAX];
    int count = 0;
    local_device_db_get_all_device_ids(db, ids, LDM_MAX_DEVICES, &count);

    for (int i = 0; i < count; i++) {
        struct local_device_info info;
        if (local_device_db_get_device(db, ids[i], &info) == OTSL_OK) {
            if (s_device_count < LDM_MAX_DEVICES) {
                memcpy(&s_devices[s_device_count], &info, sizeof(info));
                s_device_count++;
            }
        }
    }

    LOG_I("ldm_init loaded %d devices", s_device_count);
    return OTSL_OK;
}

int ldm_add_device(struct local_device_info *info)
{
    if (!info || !info->device_id[0]) return OTSL_ERR_UNKNOWN;

    if (!info->created_at) info->created_at = (int64_t)time(NULL);
    if (!info->updated_at) info->updated_at = info->created_at;

    if (find_device(info->device_id) >= 0) {
        LOG_W("ldm_add_device device already exists device_id=%s", info->device_id);
        return OTSL_ERR_UNKNOWN;
    }

    int rc = local_device_db_insert_device(s_db, info);
    if (rc != OTSL_OK) return rc;

    update_device_cache(info);

    LOG_I("ldm_add_device device_id=%s manufacturer=%s model=%s protocol=%s profile_id=%s",
          info->device_id, "unknown", "unknown",
          info->protocol, info->profile_id);
    return OTSL_OK;
}

int ldm_add_device_with_states(struct local_device_info *info,
                               const char *states_json)
{
    int rc = ldm_add_device(info);
    if (rc != OTSL_OK) return rc;

    if (states_json && states_json[0]) {
        cJSON *states = cJSON_Parse(states_json);
        if (states && cJSON_IsObject(states)) {
            cJSON *item;
            cJSON_ArrayForEach(item, states) {
                if (cJSON_IsString(item)) {
                    ldm_update_state(info->device_id,
                                     item->string,
                                     item->valuestring,
                                     0);
                } else {
                    char *val_str = cJSON_PrintUnformatted(item);
                    if (val_str) {
                        ldm_update_state(info->device_id,
                                         item->string,
                                         val_str, 0);
                        cJSON_free(val_str);
                    }
                }
            }
        }
        if (states) cJSON_Delete(states);
    }
    return OTSL_OK;
}

int ldm_update_state(const char *device_id, const char *pid,
                     const char *value_json, int record_pending)
{
    if (!device_id || !pid || !value_json) return OTSL_ERR_UNKNOWN;

    if (find_device(device_id) < 0) {
        LOG_W("ldm_update_state device not found device_id=%s", device_id);
        return OTSL_ERR_DEVICE_NOT_FOUND;
    }

    int64_t now = (int64_t)time(NULL);
    int rc = local_device_db_update_state(s_db, device_id, pid, value_json,
                                          now, record_pending);
    if (rc != OTSL_OK) return rc;

    update_state_cache(device_id, pid, value_json);

    LOG_D("ldm_update_state device_id=%s pid=%s value=%s pending=%d",
          device_id, pid, value_json, record_pending);
    return OTSL_OK;
}

int ldm_set_online(const char *device_id, int online)
{
    int idx = find_device(device_id);
    if (idx < 0) {
        LOG_W("ldm_set_online device not found device_id=%s", device_id);
        return OTSL_ERR_DEVICE_NOT_FOUND;
    }

    int64_t now = (int64_t)time(NULL);
    int rc = local_device_db_set_online(s_db, device_id, online, now);
    if (rc != OTSL_OK) return rc;

    s_devices[idx].online    = online;
    s_devices[idx].last_seen = now;
    s_devices[idx].updated_at = now;

    if (!online) {
        sqlite3_stmt *stmt = NULL;
        int prep_rc = db_prepare(s_db,
            "INSERT INTO pending_sync_changes "
            "(device_id, operation, timestamp, synced) "
            "VALUES (?1, 'offline', ?2, 0)", &stmt);
        if (prep_rc == OTSL_OK) {
            db_bind_text(stmt, 1, device_id);
            db_bind_int64(stmt, 2, now);
            db_step(stmt);
            db_finalize(stmt);
        }
    }

    LOG_I("ldm_set_online device_id=%s online=%d", device_id, online);
    return OTSL_OK;
}

int ldm_remove_device(const char *device_id)
{
    int idx = find_device(device_id);
    if (idx < 0) return OTSL_ERR_DEVICE_NOT_FOUND;

    int rc = local_device_db_delete_device(s_db, device_id);
    if (rc != OTSL_OK) return rc;

    if (idx < s_device_count - 1) {
        memmove(&s_devices[idx], &s_devices[idx + 1],
                (size_t)(s_device_count - idx - 1) * sizeof(s_devices[0]));
    }
    s_device_count--;

    for (int i = 0; i < s_state_count; ) {
        if (strcmp(s_state_cache[i].device_id, device_id) == 0) {
            if (i < s_state_count - 1) {
                memmove(&s_state_cache[i], &s_state_cache[i + 1],
                        (size_t)(s_state_count - i - 1) * sizeof(s_state_cache[0]));
            }
            s_state_count--;
        } else {
            i++;
        }
    }

    LOG_I("ldm_remove_device device_id=%s", device_id);
    return OTSL_OK;
}

int ldm_has_device(const char *device_id)
{
    return find_device(device_id) >= 0 ? 1 : 0;
}

int ldm_get_device_info(const char *device_id, struct local_device_info *out)
{
    int idx = find_device(device_id);
    if (idx < 0) return OTSL_ERR_DEVICE_NOT_FOUND;

    if (out) memcpy(out, &s_devices[idx], sizeof(*out));
    return OTSL_OK;
}

int ldm_get_state(const char *device_id, const char *pid,
                  char *out_value, int out_size)
{
    for (int i = 0; i < s_state_count; i++) {
        if (strcmp(s_state_cache[i].device_id, device_id) == 0 &&
            strcmp(s_state_cache[i].pid, pid) == 0) {
            if (out_value && out_size > 0) {
                strncpy(out_value, s_state_cache[i].value,
                        (size_t)(out_size - 1));
                out_value[out_size - 1] = '\0';
            }
            return OTSL_OK;
        }
    }

    int rc = local_device_db_get_state(s_db, device_id, pid,
                                       out_value, out_size);
    if (rc == OTSL_OK && out_value && out_value[0]) {
        update_state_cache(device_id, pid, out_value);
    }
    return rc;
}

int ldm_get_all_device_ids(char out_ids[][OTSL_DEVICE_ID_MAX],
                           int max_count, int *out_count)
{
    int n = (s_device_count < max_count) ? s_device_count : max_count;
    for (int i = 0; i < n; i++) {
        size_t cp = strlen(s_devices[i].device_id);
        if (cp >= (size_t)OTSL_DEVICE_ID_MAX) cp = (size_t)(OTSL_DEVICE_ID_MAX - 1);
        memcpy(out_ids[i], s_devices[i].device_id, cp);
        out_ids[i][cp] = '\0';
    }
    if (out_count) *out_count = n;
    return OTSL_OK;
}

int ldm_get_pending_count(void)
{
    struct pending_change_row rows[64];
    int count = 0;
    local_device_db_get_pending(s_db, 64, rows, &count);
    return count;
}

int ldm_sync_pending(ldm_sync_callback_t cb, int max_count)
{
    if (!cb) return OTSL_ERR_UNKNOWN;

    struct pending_change_row rows[64];
    int count = 0;
    int rc = local_device_db_get_pending(s_db, max_count, rows, &count);
    if (rc != OTSL_OK || count == 0) return rc;

    int64_t synced_ids[64];
    int synced_count = 0;

    for (int i = 0; i < count; i++) {
        cb(rows[i].device_id, rows[i].pid, rows[i].value,
           rows[i].timestamp);
        synced_ids[synced_count++] = rows[i].id;
    }

    local_device_db_mark_synced(s_db, synced_ids, synced_count);
    return synced_count;
}

int ldm_shutdown(void)
{
    LOG_I("ldm_shutdown device_count=%d", s_device_count);
    s_db = NULL;
    s_device_count = 0;
    s_state_count  = 0;
    s_pending_disc_count = 0;
    return OTSL_OK;
}

int ldm_add_pending_discovery(const char *modelid, const char *mac,
                              const char *vendor, const char *short_addr,
                              const char *protocol)
{
    if (s_pending_disc_count >= LDM_MAX_PENDING_DISCOVERIES) {
        LOG_W("ldm_add_pending_discovery queue full, dropping device");
        return OTSL_ERR_UNKNOWN;
    }

    struct ldm_pending_discovery *d = &s_pending_discoveries[s_pending_disc_count++];
    snprintf(d->modelid, sizeof(d->modelid), "%s", modelid ? modelid : "");
    snprintf(d->mac, sizeof(d->mac), "%s", mac ? mac : "");
    snprintf(d->vendor, sizeof(d->vendor), "%s", vendor ? vendor : "");
    snprintf(d->short_addr, sizeof(d->short_addr), "%s", short_addr ? short_addr : "");
    snprintf(d->protocol, sizeof(d->protocol), "%s", protocol ? protocol : "");
    d->timestamp = (int64_t)time(NULL);

    LOG_I("ldm_add_pending_discovery modelid=%s mac=%s vendor=%s addr=%s proto=%s count=%d",
          d->modelid, d->mac, d->vendor, d->short_addr, d->protocol,
          s_pending_disc_count);
    return OTSL_OK;
}

int ldm_flush_pending_discoveries(ldm_discover_callback_t cb)
{
    if (!cb || s_pending_disc_count == 0) return 0;

    int flushed = 0;
    for (int i = 0; i < s_pending_disc_count; i++) {
        struct ldm_pending_discovery *d = &s_pending_discoveries[i];
        cb(d->modelid, d->mac, d->vendor, d->short_addr, d->protocol);
        flushed++;
    }

    s_pending_disc_count = 0;
    LOG_I("ldm_flush_pending_discoveries flushed=%d", flushed);
    return flushed;
}
