#define MODULE_NAME "DB"
#include "home_device_manager/home_device_db.h"
#include "db_core.h"
#include "log.h"
#include <string.h>

int home_device_db_init(sqlite3 *db)
{
    (void)db;
    return OTSL_OK;
}

int home_device_db_upsert_device(sqlite3 *db, struct home_device_info *info)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "INSERT OR REPLACE INTO home_devices "
        "(device_id, gateway_id, product_key, profile_id, protocol, "
        "online, last_seen, last_updated) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)",
        &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    db_bind_text(stmt, 1, info->device_id);
    db_bind_text(stmt, 2, info->gateway_id);
    if (info->product_key[0]) db_bind_text(stmt, 3, info->product_key);
    else                       db_bind_null(stmt, 3);
    if (info->profile_id[0])  db_bind_text(stmt, 4, info->profile_id);
    else                       db_bind_null(stmt, 4);
    if (info->protocol[0])    db_bind_text(stmt, 5, info->protocol);
    else                       db_bind_null(stmt, 5);
    db_bind_int(stmt, 6, info->online);
    db_bind_int64(stmt, 7, info->last_seen);
    db_bind_int64(stmt, 8, info->last_updated);

    rc = db_step(stmt);
    db_finalize(stmt);

    if (rc != SQLITE_DONE && rc != SQLITE_ROW) {
        LOG_E("home_device_db upsert failed device_id=%s rc=%d",
              info->device_id, rc);
        return OTSL_ERR_UNKNOWN;
    }
    return OTSL_OK;
}

int home_device_db_update_state(sqlite3 *db, const char *device_id,
                                const char *pid, const char *value_json,
                                int64_t timestamp_ms)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "INSERT OR REPLACE INTO home_device_states "
        "(device_id, pid, value, updated_at) VALUES (?1, ?2, ?3, ?4)",
        &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    db_bind_text(stmt, 1, device_id);
    db_bind_text(stmt, 2, pid);
    db_bind_text(stmt, 3, value_json);
    db_bind_int64(stmt, 4, timestamp_ms);

    rc = db_step(stmt);
    db_finalize(stmt);
    return (rc == SQLITE_DONE) ? OTSL_OK : OTSL_ERR_UNKNOWN;
}

int home_device_db_remove_device(sqlite3 *db, const char *device_id)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db, "DELETE FROM home_devices WHERE device_id=?1", &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    db_bind_text(stmt, 1, device_id);
    db_step(stmt);
    db_finalize(stmt);
    return OTSL_OK;
}

int home_device_db_get_device(sqlite3 *db, const char *device_id,
                               struct home_device_info *out)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "SELECT device_id, gateway_id, product_key, profile_id, protocol, "
        "online, last_seen, last_updated FROM home_devices WHERE device_id=?1",
        &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    db_bind_text(stmt, 1, device_id);
    rc = db_step(stmt);
    if (rc != SQLITE_ROW) { db_finalize(stmt); return OTSL_ERR_DEVICE_NOT_FOUND; }

    memset(out, 0, sizeof(*out));
    const char *v;
    v = (const char *)sqlite3_column_text(stmt, 0);
    if (v) { size_t cp = strlen(v); if (cp >= OTSL_DEVICE_ID_MAX) cp = OTSL_DEVICE_ID_MAX-1; memcpy(out->device_id, v, cp); }
    v = (const char *)sqlite3_column_text(stmt, 1);
    if (v) { size_t cp = strlen(v); if (cp >= 32) cp = 31; memcpy(out->gateway_id, v, cp); }
    v = (const char *)sqlite3_column_text(stmt, 2);
    if (v) { size_t cp = strlen(v); if (cp >= 64) cp = 63; memcpy(out->product_key, v, cp); }
    v = (const char *)sqlite3_column_text(stmt, 3);
    if (v) { size_t cp = strlen(v); if (cp >= 64) cp = 63; memcpy(out->profile_id, v, cp); }
    v = (const char *)sqlite3_column_text(stmt, 4);
    if (v) { size_t cp = strlen(v); if (cp >= 16) cp = 15; memcpy(out->protocol, v, cp); }
    out->online       = sqlite3_column_int(stmt, 5);
    out->last_seen    = sqlite3_column_int64(stmt, 6);
    out->last_updated = sqlite3_column_int64(stmt, 7);

    db_finalize(stmt);
    return OTSL_OK;
}

int home_device_db_get_state(sqlite3 *db, const char *device_id,
                              const char *pid,
                              char *out_value, int out_value_size)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "SELECT value FROM home_device_states WHERE device_id=?1 AND pid=?2",
        &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    db_bind_text(stmt, 1, device_id);
    db_bind_text(stmt, 2, pid);
    rc = db_step(stmt);
    if (rc != SQLITE_ROW) { db_finalize(stmt); return OTSL_ERR_DEVICE_NOT_FOUND; }

    const char *val = (const char *)sqlite3_column_text(stmt, 0);
    if (val && out_value && out_value_size > 0) {
        size_t cp = strlen(val);
        if (cp >= (size_t)out_value_size) cp = (size_t)(out_value_size - 1);
        memcpy(out_value, val, cp);
        out_value[cp] = '\0';
    }
    db_finalize(stmt);
    return OTSL_OK;
}

int home_device_db_get_all_ids(sqlite3 *db,
                                char out_ids[][OTSL_DEVICE_ID_MAX],
                                int max_count, int *out_count)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db, "SELECT device_id FROM home_devices", &stmt);
    if (rc != OTSL_OK) { if (out_count) *out_count = 0; return OTSL_ERR_UNKNOWN; }

    int count = 0;
    while (db_step(stmt) == SQLITE_ROW && count < max_count) {
        const char *did = (const char *)sqlite3_column_text(stmt, 0);
        if (did) {
            size_t cp = strlen(did);
            if (cp >= (size_t)OTSL_DEVICE_ID_MAX) cp = (size_t)(OTSL_DEVICE_ID_MAX - 1);
            memcpy(out_ids[count], did, cp);
            out_ids[count][cp] = '\0';
            count++;
        }
    }
    db_finalize(stmt);
    if (out_count) *out_count = count;
    return OTSL_OK;
}

int home_device_db_cleanup_stale(sqlite3 *db, int64_t max_age_seconds)
{
    int64_t cutoff = 0;
    sqlite3_stmt *stmt = NULL;
    db_prepare(db, "SELECT CAST(strftime('%s','now') AS INTEGER)", &stmt);
    if (db_step(stmt) == SQLITE_ROW) {
        cutoff = sqlite3_column_int64(stmt, 0) - max_age_seconds;
    }
    db_finalize(stmt);
    if (cutoff <= 0) return OTSL_OK;

    db_prepare(db, "DELETE FROM home_devices WHERE last_seen < ?1", &stmt);
    db_bind_int64(stmt, 1, cutoff);
    db_step(stmt);
    int removed = sqlite3_changes(db);
    db_finalize(stmt);

    if (removed > 0) {
        LOG_I("home_device_db cleanup_stale removed=%d cutoff=%lld",
              removed, (long long)cutoff);
    }
    return OTSL_OK;
}
