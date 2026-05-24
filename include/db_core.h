#ifndef OTSL_DB_CORE_H
#define OTSL_DB_CORE_H

#include <sqlite3.h>
#include "otsl/otsl_types.h"

#define OTSL_DB_DEFAULT_PATH        "/data/otsl"
#define OTSL_DB_ACTIVE_FILE         "otsl_active.db"
#define OTSL_DB_BACKUP_FILE         "otsl_backup.db"

int db_init(const char *base_path, sqlite3 **out_db);

int db_open(const char *path, sqlite3 **db);
void db_close(sqlite3 *db);

int db_enable_wal(sqlite3 *db);
int db_checkpoint(sqlite3 *db);
int db_dual_bank_backup(sqlite3 *db, const char *base_path);

int db_exec_sql_file(sqlite3 *db, const char *sql_path);

int db_prepare(sqlite3 *db, const char *sql, sqlite3_stmt **out_stmt);
void db_finalize(sqlite3_stmt *stmt);

int db_bind_int(sqlite3_stmt *stmt, int idx, int val);
int db_bind_int64(sqlite3_stmt *stmt, int idx, int64_t val);
int db_bind_text(sqlite3_stmt *stmt, int idx, const char *val);
int db_bind_null(sqlite3_stmt *stmt, int idx);

int db_step(sqlite3_stmt *stmt);
int db_reset(sqlite3_stmt *stmt);
int db_clear_bindings(sqlite3_stmt *stmt);

int db_begin_transaction(sqlite3 *db);
int db_commit(sqlite3 *db);
int db_rollback(sqlite3 *db);

int64_t db_last_rowid(sqlite3 *db);

uint32_t db_crc32_file(const char *file_path);

#endif
