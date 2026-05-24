#define MODULE_NAME "DB"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include "db_core.h"
#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

static uint32_t s_crc32_table[256];
static int      s_crc32_ready;

static void crc32_init(void)
{
    if (s_crc32_ready) return;
    for (int i = 0; i < 256; i++) {
        uint32_t crc = (uint32_t)i;
        for (int j = 0; j < 8; j++)
            crc = (crc & 1) ? (0xEDB88320U ^ (crc >> 1)) : (crc >> 1);
        s_crc32_table[i] = crc;
    }
    s_crc32_ready = 1;
}

uint32_t db_crc32_file(const char *file_path)
{
    crc32_init();

    FILE *fp = fopen(file_path, "rb");
    if (!fp) {
        LOG_W("db_crc32_file cannot open path=%s", file_path);
        return 0;
    }

    uint32_t crc = 0xFFFFFFFFU;
    uint8_t buf[4096];
    size_t n;

    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        for (size_t i = 0; i < n; i++)
            crc = (crc >> 8) ^ s_crc32_table[(crc ^ buf[i]) & 0xFF];
    }

    fclose(fp);
    return crc ^ 0xFFFFFFFFU;
}

static int64_t file_mtime(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    return (int64_t)st.st_mtime;
}

int db_open(const char *path, sqlite3 **db)
{
    int rc = sqlite3_open(path, db);
    if (rc != SQLITE_OK) {
        LOG_E("db_open failed path=%s rc=%d msg=%s",
              path, rc, sqlite3_errmsg(*db));
        return OTSL_ERR_UNKNOWN;
    }
    LOG_I("db_open success path=%s", path);
    return OTSL_OK;
}

void db_close(sqlite3 *db)
{
    if (db) {
        sqlite3_close(db);
        LOG_I("db_close done");
    }
}

int db_enable_wal(sqlite3 *db)
{
    char *err = NULL;
    int rc = sqlite3_exec(db, "PRAGMA journal_mode=WAL", NULL, NULL, &err);
    if (rc != SQLITE_OK) {
        LOG_E("db_enable_wal failed msg=%s", err ? err : "unknown");
        sqlite3_free(err);
        return OTSL_ERR_UNKNOWN;
    }

    rc = sqlite3_exec(db, "PRAGMA synchronous=NORMAL", NULL, NULL, &err);
    if (rc != SQLITE_OK) {
        LOG_W("db_enable_wal synchronous=NORMAL failed msg=%s",
              err ? err : "unknown");
        sqlite3_free(err);
    }

    rc = sqlite3_exec(db, "PRAGMA foreign_keys=ON", NULL, NULL, &err);
    if (rc != SQLITE_OK) {
        LOG_W("db_enable_wal foreign_keys=ON failed msg=%s",
              err ? err : "unknown");
        sqlite3_free(err);
    }

    LOG_I("db_enable_wal done");
    return OTSL_OK;
}

int db_checkpoint(sqlite3 *db)
{
    int rc = sqlite3_wal_checkpoint_v2(db, NULL, SQLITE_CHECKPOINT_TRUNCATE,
                                       NULL, NULL);
    if (rc != SQLITE_OK) {
        LOG_W("db_checkpoint failed rc=%d", rc);
        return OTSL_ERR_UNKNOWN;
    }
    return OTSL_OK;
}

int db_prepare(sqlite3 *db, const char *sql, sqlite3_stmt **out_stmt)
{
    int rc = sqlite3_prepare_v2(db, sql, -1, out_stmt, NULL);
    if (rc != SQLITE_OK) {
        LOG_E("db_prepare failed sql='%s' msg=%s", sql, sqlite3_errmsg(db));
        return OTSL_ERR_UNKNOWN;
    }
    return OTSL_OK;
}

void db_finalize(sqlite3_stmt *stmt)
{
    if (stmt) sqlite3_finalize(stmt);
}

int db_bind_int(sqlite3_stmt *stmt, int idx, int val)
{
    int rc = sqlite3_bind_int(stmt, idx, val);
    if (rc != SQLITE_OK) {
        LOG_W("db_bind_int failed idx=%d val=%d rc=%d", idx, val, rc);
        return OTSL_ERR_UNKNOWN;
    }
    return OTSL_OK;
}

int db_bind_int64(sqlite3_stmt *stmt, int idx, int64_t val)
{
    int rc = sqlite3_bind_int64(stmt, idx, val);
    if (rc != SQLITE_OK) {
        LOG_W("db_bind_int64 failed idx=%d rc=%d", idx, rc);
        return OTSL_ERR_UNKNOWN;
    }
    return OTSL_OK;
}

int db_bind_text(sqlite3_stmt *stmt, int idx, const char *val)
{
    int rc = sqlite3_bind_text(stmt, idx, val, -1, SQLITE_TRANSIENT);
    if (rc != SQLITE_OK) {
        LOG_W("db_bind_text failed idx=%d val='%s' rc=%d", idx, val, rc);
        return OTSL_ERR_UNKNOWN;
    }
    return OTSL_OK;
}

int db_bind_null(sqlite3_stmt *stmt, int idx)
{
    int rc = sqlite3_bind_null(stmt, idx);
    if (rc != SQLITE_OK) {
        LOG_W("db_bind_null failed idx=%d rc=%d", idx, rc);
        return OTSL_ERR_UNKNOWN;
    }
    return OTSL_OK;
}

int db_step(sqlite3_stmt *stmt)
{
    return sqlite3_step(stmt);
}

int db_reset(sqlite3_stmt *stmt)
{
    return sqlite3_reset(stmt);
}

int db_clear_bindings(sqlite3_stmt *stmt)
{
    return sqlite3_clear_bindings(stmt);
}

int db_begin_transaction(sqlite3 *db)
{
    char *err = NULL;
    int rc = sqlite3_exec(db, "BEGIN", NULL, NULL, &err);
    if (rc != SQLITE_OK) {
        LOG_E("db_begin_transaction failed msg=%s", err ? err : "unknown");
        sqlite3_free(err);
        return OTSL_ERR_UNKNOWN;
    }
    return OTSL_OK;
}

int db_commit(sqlite3 *db)
{
    char *err = NULL;
    int rc = sqlite3_exec(db, "COMMIT", NULL, NULL, &err);
    if (rc != SQLITE_OK) {
        LOG_E("db_commit failed msg=%s", err ? err : "unknown");
        sqlite3_free(err);
        return OTSL_ERR_UNKNOWN;
    }
    return OTSL_OK;
}

int db_rollback(sqlite3 *db)
{
    char *err = NULL;
    int rc = sqlite3_exec(db, "ROLLBACK", NULL, NULL, &err);
    if (rc != SQLITE_OK) {
        LOG_E("db_rollback failed msg=%s", err ? err : "unknown");
        sqlite3_free(err);
        return OTSL_ERR_UNKNOWN;
    }
    return OTSL_OK;
}

int64_t db_last_rowid(sqlite3 *db)
{
    return sqlite3_last_insert_rowid(db);
}

int db_exec_sql_file(sqlite3 *db, const char *sql_path)
{
    FILE *fp = fopen(sql_path, "r");
    if (!fp) {
        LOG_E("db_exec_sql_file cannot open path=%s", sql_path);
        return OTSL_ERR_CONFIG_INVALID;
    }

    fseek(fp, 0, SEEK_END);
    long len = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    char *sql = (char *)malloc((size_t)len + 1);
    if (!sql) { fclose(fp); return OTSL_ERR_UNKNOWN; }

    size_t nread = fread(sql, 1, (size_t)len, fp);
    fclose(fp);
    sql[nread] = '\0';

    char *err = NULL;
    int rc = sqlite3_exec(db, sql, NULL, NULL, &err);
    free(sql);

    if (rc != SQLITE_OK) {
        LOG_E("db_exec_sql_file failed path=%s sql_statement=%s error_code=%d error_message=%s",
              sql_path, "schema.sql", rc, err ? err : "unknown");
        sqlite3_free(err);
        return OTSL_ERR_CONFIG_INVALID;
    }

    LOG_I("db_exec_sql_file done path=%s bytes=%ld", sql_path, (long)nread);
    return OTSL_OK;
}

int db_dual_bank_backup(sqlite3 *db, const char *base_path)
{
    char active_path[640];
    char backup_path[640];
    snprintf(active_path, sizeof(active_path), "%s/%s",
             base_path, OTSL_DB_ACTIVE_FILE);
    snprintf(backup_path, sizeof(backup_path), "%s/%s",
             base_path, OTSL_DB_BACKUP_FILE);

    char *err = NULL;
    char sql[640];
    snprintf(sql, sizeof(sql), "VACUUM INTO '%s'", backup_path);

    int rc = sqlite3_exec(db, sql, NULL, NULL, &err);
    if (rc != SQLITE_OK) {
        LOG_E("db_dual_bank_backup VACUUM INTO failed msg=%s",
              err ? err : "unknown");
        sqlite3_free(err);
        return OTSL_ERR_UNKNOWN;
    }

    uint32_t crc = db_crc32_file(backup_path);
    LOG_I("db_dual_bank_backup done backup=%s crc=0x%08X", backup_path, crc);

    return OTSL_OK;
}

int db_init(const char *base_path, sqlite3 **out_db)
{
    if (!base_path) base_path = OTSL_DB_DEFAULT_PATH;

    char active_path[640];
    char backup_path[640];
    snprintf(active_path, sizeof(active_path), "%.500s/%s",
             base_path, OTSL_DB_ACTIVE_FILE);
    snprintf(backup_path, sizeof(backup_path), "%.500s/%s",
             base_path, OTSL_DB_BACKUP_FILE);

    int active_exists = (access(active_path, F_OK) == 0);
    int backup_exists = (access(backup_path, F_OK) == 0);

    const char *chosen_path = active_path;

    if (!active_exists && !backup_exists) {
        LOG_I("db_init no existing db, creating active=%s", active_path);
    } else if (!active_exists && backup_exists) {
        uint32_t backup_crc = db_crc32_file(backup_path);
        if (backup_crc != 0) {
            LOG_I("db_init active missing, using backup backup=%s crc=0x%08X",
                  backup_path, backup_crc);
            chosen_path = backup_path;
        } else {
            LOG_W("db_init active missing and backup CRC=0, creating new");
        }
    } else if (active_exists && !backup_exists) {
        uint32_t active_crc = db_crc32_file(active_path);
        LOG_D("db_init active exists, no backup crc=0x%08X", active_crc);
    } else {
        uint32_t active_crc  = db_crc32_file(active_path);
        uint32_t backup_crc  = db_crc32_file(backup_path);
        int64_t  active_mtime = file_mtime(active_path);
        int64_t  backup_mtime = file_mtime(backup_path);

        if (active_crc == 0 && backup_crc != 0) {
            LOG_I("db_init active corrupt (CRC=0), using backup crc=0x%08X",
                  backup_crc);
            chosen_path = backup_path;
        } else if (active_crc != 0 && backup_crc != 0 &&
                   backup_mtime > active_mtime) {
            LOG_I("db_init backup is newer, using backup mtime_active=%lld mtime_backup=%lld",
                  (long long)active_mtime, (long long)backup_mtime);
            chosen_path = backup_path;
        }
    }

    int rc = db_open(chosen_path, out_db);
    if (rc != OTSL_OK) {
        return rc;
    }

    rc = db_enable_wal(*out_db);
    if (rc != OTSL_OK) {
        db_close(*out_db);
        *out_db = NULL;
        return rc;
    }

    LOG_I("db_init done chosen=%s", chosen_path);
    return OTSL_OK;
}
#pragma GCC diagnostic pop
