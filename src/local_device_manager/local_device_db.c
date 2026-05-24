#define MODULE_NAME "DB"
#include "local_device_manager/local_device_db.h"
#include "db_core.h"
#include "log.h"
#include <string.h>

int local_device_db_init(sqlite3 *db)
{
    (void)db;
    LOG_I("local_device_db_init done");
    return OTSL_OK;
}

int local_device_db_insert_device(sqlite3 *db, struct local_device_info *info)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "INSERT INTO devices (device_id, product_key, profile_id, protocol, "
        "endpoint, fw_version, online, last_seen, created_at, updated_at) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10)",
        &stmt);
    if (rc != OTSL_OK) {
        LOG_E("local_device_db insert_device prepare failed device_id=%s",
              info->device_id);
        return OTSL_ERR_UNKNOWN;
    }

    db_bind_text(stmt, 1, info->device_id);
    db_bind_text(stmt, 2, info->product_key);
    if (info->profile_id[0]) db_bind_text(stmt, 3, info->profile_id);
    else                      db_bind_null(stmt, 3);
    db_bind_text(stmt, 4, info->protocol);
    db_bind_int(stmt, 5, info->endpoint);
    if (info->fw_version[0]) db_bind_text(stmt, 6, info->fw_version);
    else                      db_bind_null(stmt, 6);
    db_bind_int(stmt, 7, info->online);
    db_bind_int64(stmt, 8, info->last_seen);
    db_bind_int64(stmt, 9, info->created_at ? info->created_at : 0);
    db_bind_int64(stmt, 10, info->updated_at ? info->updated_at : 0);

    rc = db_step(stmt);
    db_finalize(stmt);

    if (rc != SQLITE_DONE && rc != SQLITE_ROW) {
        LOG_E("local_device_db insert_device failed device_id=%s rc=%d",
              info->device_id, rc);
        return OTSL_ERR_UNKNOWN;
    }

    LOG_I("local_device_db insert_device device_id=%s product_key=%s protocol=%s",
          info->device_id, info->product_key, info->protocol);
    return OTSL_OK;
}

int local_device_db_update_device(sqlite3 *db, struct local_device_info *info)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "UPDATE devices SET product_key=?2, profile_id=?3, protocol=?4, "
        "endpoint=?5, fw_version=?6, online=?7, last_seen=?8, updated_at=?9 "
        "WHERE device_id=?1",
        &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    db_bind_text(stmt, 1, info->device_id);
    db_bind_text(stmt, 2, info->product_key);
    if (info->profile_id[0]) db_bind_text(stmt, 3, info->profile_id);
    else                      db_bind_null(stmt, 3);
    db_bind_text(stmt, 4, info->protocol);
    db_bind_int(stmt, 5, info->endpoint);
    if (info->fw_version[0]) db_bind_text(stmt, 6, info->fw_version);
    else                      db_bind_null(stmt, 6);
    db_bind_int(stmt, 7, info->online);
    db_bind_int64(stmt, 8, info->last_seen);
    db_bind_int64(stmt, 9, info->updated_at);

    rc = db_step(stmt);
    db_finalize(stmt);

    if (rc != SQLITE_DONE) {
        LOG_W("local_device_db update_device failed device_id=%s rc=%d",
              info->device_id, rc);
        return OTSL_ERR_UNKNOWN;
    }
    return OTSL_OK;
}

int local_device_db_set_online(sqlite3 *db, const char *device_id, int online,
                               int64_t timestamp)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "UPDATE devices SET online=?2, last_seen=?3, updated_at=?3 "
        "WHERE device_id=?1",
        &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    db_bind_text(stmt, 1, device_id);
    db_bind_int(stmt, 2, online);
    db_bind_int64(stmt, 3, timestamp);

    rc = db_step(stmt);
    int changed = sqlite3_changes(db);
    db_finalize(stmt);

    if (changed == 0) {
        LOG_W("local_device_db set_online device not found device_id=%s",
              device_id);
        return OTSL_ERR_DEVICE_NOT_FOUND;
    }

    LOG_I("local_device_db set_online device_id=%s online=%d", device_id, online);
    return OTSL_OK;
}

int local_device_db_update_state(sqlite3 *db, const char *device_id,
                                 const char *pid, const char *value_json,
                                 int64_t timestamp, int record_pending)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "INSERT OR REPLACE INTO device_states "
        "(device_id, pid, value, updated_at) VALUES (?1, ?2, ?3, ?4)",
        &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    db_bind_text(stmt, 1, device_id);
    db_bind_text(stmt, 2, pid);
    db_bind_text(stmt, 3, value_json);
    db_bind_int64(stmt, 4, timestamp);

    rc = db_step(stmt);
    db_finalize(stmt);

    if (rc != SQLITE_DONE) {
        LOG_E("local_device_db update_state failed device_id=%s pid=%s rc=%d",
              device_id, pid, rc);
        return OTSL_ERR_UNKNOWN;
    }

    if (record_pending) {
        rc = db_prepare(db,
            "INSERT INTO pending_sync_changes "
            "(device_id, pid, operation, value, timestamp, synced) "
            "VALUES (?1, ?2, 'set', ?3, ?4, 0)",
            &stmt);
        if (rc == OTSL_OK) {
            db_bind_text(stmt, 1, device_id);
            db_bind_text(stmt, 2, pid);
            db_bind_text(stmt, 3, value_json);
            db_bind_int64(stmt, 4, timestamp);
            db_step(stmt);
            db_finalize(stmt);
        }
    }

    return OTSL_OK;
}

int local_device_db_delete_device(sqlite3 *db, const char *device_id)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db, "DELETE FROM devices WHERE device_id=?1", &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    db_bind_text(stmt, 1, device_id);
    rc = db_step(stmt);
    int changed = sqlite3_changes(db);
    db_finalize(stmt);

    if (changed == 0) {
        LOG_W("local_device_db delete_device not found device_id=%s", device_id);
        return OTSL_ERR_DEVICE_NOT_FOUND;
    }

    LOG_I("local_device_db delete_device device_id=%s", device_id);
    return OTSL_OK;
}

int local_device_db_get_device(sqlite3 *db, const char *device_id,
                                struct local_device_info *out)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "SELECT device_id, product_key, profile_id, protocol, endpoint, "
        "fw_version, online, last_seen, created_at, updated_at "
        "FROM devices WHERE device_id=?1",
        &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    db_bind_text(stmt, 1, device_id);
    rc = db_step(stmt);

    if (rc != SQLITE_ROW) {
        db_finalize(stmt);
        return OTSL_ERR_DEVICE_NOT_FOUND;
    }

    memset(out, 0, sizeof(*out));
    const char *did = (const char *)sqlite3_column_text(stmt, 0);
    if (did) { strncpy(out->device_id, did, OTSL_DEVICE_ID_MAX - 1); }
    const char *pk = (const char *)sqlite3_column_text(stmt, 1);
    if (pk) { strncpy(out->product_key, pk, 63); }
    const char *pr = (const char *)sqlite3_column_text(stmt, 2);
    if (pr) { strncpy(out->profile_id, pr, 63); }
    const char *po = (const char *)sqlite3_column_text(stmt, 3);
    if (po) { strncpy(out->protocol, po, 15); }
    out->endpoint    = sqlite3_column_int(stmt, 4);
    const char *fw = (const char *)sqlite3_column_text(stmt, 5);
    if (fw) { strncpy(out->fw_version, fw, 31); }
    out->online      = sqlite3_column_int(stmt, 6);
    out->last_seen   = sqlite3_column_int64(stmt, 7);
    out->created_at  = sqlite3_column_int64(stmt, 8);
    out->updated_at  = sqlite3_column_int64(stmt, 9);

    db_finalize(stmt);
    return OTSL_OK;
}

int local_device_db_get_state(sqlite3 *db, const char *device_id,
                               const char *pid,
                               char *out_value, int out_value_size)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "SELECT value FROM device_states WHERE device_id=?1 AND pid=?2",
        &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    db_bind_text(stmt, 1, device_id);
    db_bind_text(stmt, 2, pid);
    rc = db_step(stmt);

    if (rc != SQLITE_ROW) {
        db_finalize(stmt);
        return OTSL_ERR_DEVICE_NOT_FOUND;
    }

    const char *val = (const char *)sqlite3_column_text(stmt, 0);
    if (val && out_value && out_value_size > 0) {
        strncpy(out_value, val, (size_t)(out_value_size - 1));
        out_value[out_value_size - 1] = '\0';
    }
    db_finalize(stmt);
    return OTSL_OK;
}

int local_device_db_get_all_device_ids(sqlite3 *db,
                                        char out_ids[][OTSL_DEVICE_ID_MAX],
                                        int max_count, int *out_count)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db, "SELECT device_id FROM devices", &stmt);
    if (rc != OTSL_OK) {
        if (out_count) *out_count = 0;
        return OTSL_ERR_UNKNOWN;
    }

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

int local_device_db_get_pending(sqlite3 *db, int limit,
                                struct pending_change_row *out_rows,
                                int *out_count)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "SELECT id, device_id, pid, operation, value, timestamp "
        "FROM pending_sync_changes WHERE synced=0 ORDER BY id LIMIT ?1",
        &stmt);
    if (rc != OTSL_OK) {
        if (out_count) *out_count = 0;
        return OTSL_ERR_UNKNOWN;
    }

    db_bind_int(stmt, 1, limit);

    int count = 0;
    while (db_step(stmt) == SQLITE_ROW && count < 64) {
        struct pending_change_row *row = &out_rows[count];
        memset(row, 0, sizeof(*row));
        row->id = sqlite3_column_int64(stmt, 0);
        const char *did = (const char *)sqlite3_column_text(stmt, 1);
        if (did) { strncpy(row->device_id, did, OTSL_DEVICE_ID_MAX - 1); }
        const char *pid = (const char *)sqlite3_column_text(stmt, 2);
        if (pid) { strncpy(row->pid, pid, OTSL_PID_MAX - 1); }
        const char *op = (const char *)sqlite3_column_text(stmt, 3);
        if (op) { strncpy(row->operation, op, 15); }
        const char *val = (const char *)sqlite3_column_text(stmt, 4);
        if (val) { strncpy(row->value, val, 255); }
        row->timestamp = sqlite3_column_int64(stmt, 5);
        count++;
    }
    db_finalize(stmt);

    if (out_count) *out_count = count;
    return OTSL_OK;
}

int local_device_db_mark_synced(sqlite3 *db, const int64_t *ids, int count)
{
    if (count <= 0) return OTSL_OK;

    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(db,
        "UPDATE pending_sync_changes SET synced=1 WHERE id=?1", &stmt);
    if (rc != OTSL_OK) return OTSL_ERR_UNKNOWN;

    int updated = 0;
    for (int i = 0; i < count; i++) {
        db_bind_int64(stmt, 1, ids[i]);
        rc = db_step(stmt);
        if (rc == SQLITE_DONE) {
            updated += sqlite3_changes(db);
        }
        db_reset(stmt);
    }
    db_finalize(stmt);

    LOG_I("local_device_db mark_synced count=%d updated=%d", count, updated);
    return OTSL_OK;
}
