#define MODULE_NAME "DEVICE"
#include "home_device_manager/home_device_manager.h"
#include "home_device_manager/home_device_db.h"
#include "log.h"
#include <string.h>

static sqlite3              *s_db;
static struct home_device_info s_devices[HDM_MAX_DEVICES];
static int                     s_device_count;

static int find_device(const char *device_id)
{
    for (int i = 0; i < s_device_count; i++) {
        if (strcmp(s_devices[i].device_id, device_id) == 0)
            return i;
    }
    return -1;
}

int hdm_init(sqlite3 *db)
{
    s_db = db;
    s_device_count = 0;
    memset(s_devices, 0, sizeof(s_devices));

    char ids[HDM_MAX_DEVICES][OTSL_DEVICE_ID_MAX];
    int count = 0;
    home_device_db_get_all_ids(db, ids, HDM_MAX_DEVICES, &count);

    for (int i = 0; i < count && i < HDM_MAX_DEVICES; i++) {
        struct home_device_info info;
        if (home_device_db_get_device(db, ids[i], &info) == OTSL_OK) {
            memcpy(&s_devices[s_device_count], &info, sizeof(info));
            s_device_count++;
        }
    }

    LOG_I("hdm_init loaded %d home devices", s_device_count);
    return OTSL_OK;
}

int hdm_update_device_info(struct home_device_info *info)
{
    if (!info || !info->device_id[0]) return OTSL_ERR_UNKNOWN;

    int rc = home_device_db_upsert_device(s_db, info);
    if (rc != OTSL_OK) return rc;

    int idx = find_device(info->device_id);
    if (idx >= 0) {
        memcpy(&s_devices[idx], info, sizeof(*info));
    } else if (s_device_count < HDM_MAX_DEVICES) {
        memcpy(&s_devices[s_device_count], info, sizeof(*info));
        s_device_count++;
    }

    return OTSL_OK;
}

int hdm_update_device_state(const char *device_id, const char *pid,
                            const char *value_json, int64_t timestamp_ms)
{
    return home_device_db_update_state(s_db, device_id, pid, value_json,
                                       timestamp_ms);
}

int hdm_remove_device(const char *device_id)
{
    int rc = home_device_db_remove_device(s_db, device_id);
    if (rc != OTSL_OK) return rc;

    int idx = find_device(device_id);
    if (idx >= 0) {
        if (idx < s_device_count - 1) {
            memmove(&s_devices[idx], &s_devices[idx + 1],
                    (size_t)(s_device_count - idx - 1) * sizeof(s_devices[0]));
        }
        s_device_count--;
    }
    return OTSL_OK;
}

int hdm_get_device_info(const char *device_id, struct home_device_info *out)
{
    int idx = find_device(device_id);
    if (idx >= 0) {
        if (out) memcpy(out, &s_devices[idx], sizeof(*out));
        return OTSL_OK;
    }
    return home_device_db_get_device(s_db, device_id, out);
}

int hdm_get_device_state(const char *device_id, const char *pid,
                         char *out_value, int out_size)
{
    return home_device_db_get_state(s_db, device_id, pid, out_value, out_size);
}

int hdm_has_device(const char *device_id)
{
    return find_device(device_id) >= 0 ? 1 : 0;
}

int hdm_get_all_device_ids(char out_ids[][OTSL_DEVICE_ID_MAX],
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

int hdm_cleanup_stale(int64_t max_age_seconds)
{
    return home_device_db_cleanup_stale(s_db, max_age_seconds);
}

int hdm_shutdown(void)
{
    LOG_I("hdm_shutdown device_count=%d", s_device_count);
    s_db = NULL;
    s_device_count = 0;
    return OTSL_OK;
}
