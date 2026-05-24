#include "db_core.h"
#include "db_schema.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

static int s_failures = 0;
static sqlite3 *s_db = NULL;
static char s_test_dir[256];

#define TEST_ASSERT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        s_failures++; \
        return 1; \
    } \
} while (0)

static int setup(void)
{
    snprintf(s_test_dir, sizeof(s_test_dir), "/tmp/otsl_test_%d", getpid());
    mkdir(s_test_dir, 0755);

    int rc = db_init(s_test_dir, &s_db);
    TEST_ASSERT(rc == OTSL_OK, "db_init success");
    TEST_ASSERT(s_db != NULL, "db is valid");

    rc = db_schema_ensure(s_db, "sql/schema.sql");
    TEST_ASSERT(rc == OTSL_OK, "schema ensure success");

    return 0;
}

static void teardown(void)
{
    if (s_db) {
        db_checkpoint(s_db);
        db_close(s_db);
        s_db = NULL;
    }
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", s_test_dir);
    if (system(cmd) != 0) {
        (void)0;
    }
}

static int test_db_init_creates_file(void)
{
    char fpath[512];
    snprintf(fpath, sizeof(fpath), "%s/%s", s_test_dir, OTSL_DB_ACTIVE_FILE);
    TEST_ASSERT(access(fpath, F_OK) == 0, "active db file created");
    return 0;
}

static int test_tables_exist(void)
{
    sqlite3_stmt *stmt = NULL;
    int rc = db_prepare(s_db,
        "SELECT name FROM sqlite_master WHERE type='table' ORDER BY name",
        &stmt);
    TEST_ASSERT(rc == OTSL_OK, "prepare table list");

    int found_devices = 0, found_states = 0, found_pending = 0;
    int found_cap = 0, found_mapping = 0, found_endpoint = 0;

    while (db_step(stmt) == SQLITE_ROW) {
        const char *name = (const char *)sqlite3_column_text(stmt, 0);
        if (strcmp(name, "devices") == 0) found_devices = 1;
        if (strcmp(name, "device_states") == 0) found_states = 1;
        if (strcmp(name, "pending_sync_changes") == 0) found_pending = 1;
        if (strcmp(name, "cap") == 0) found_cap = 1;
        if (strcmp(name, "mapping") == 0) found_mapping = 1;
        if (strcmp(name, "endpoint") == 0) found_endpoint = 1;
    }
    db_finalize(stmt);

    TEST_ASSERT(found_devices, "devices table exists");
    TEST_ASSERT(found_states, "device_states table exists");
    TEST_ASSERT(found_pending, "pending_sync_changes table exists");
    TEST_ASSERT(found_cap, "cap table exists");
    TEST_ASSERT(found_mapping, "mapping table exists");
    TEST_ASSERT(found_endpoint, "endpoint table exists");
    return 0;
}

static int test_insert_device(void)
{
    sqlite3_stmt *stmt = NULL;
    db_prepare(s_db,
        "INSERT INTO devices (device_id, product_key, protocol, profile_id) "
        "VALUES (?1, ?2, ?3, ?4)",
        &stmt);

    db_bind_text(stmt, 1, "DEV-TEST-001");
    db_bind_text(stmt, 2, "PK-12345");
    db_bind_text(stmt, 3, "zigbee");
    db_bind_text(stmt, 4, "ORV.LIGHT.BASIC");

    int rc = db_step(stmt);
    TEST_ASSERT(rc == SQLITE_DONE, "insert device done");

    int64_t rowid = db_last_rowid(s_db);
    TEST_ASSERT(rowid > 0, "last_rowid valid");
    db_finalize(stmt);
    return 0;
}

static int test_query_device(void)
{
    sqlite3_stmt *stmt = NULL;
    db_prepare(s_db,
        "SELECT device_id, product_key, protocol, profile_id "
        "FROM devices WHERE device_id = ?1",
        &stmt);

    db_bind_text(stmt, 1, "DEV-TEST-001");
    TEST_ASSERT(db_step(stmt) == SQLITE_ROW, "query device found");

    const char *did = (const char *)sqlite3_column_text(stmt, 0);
    const char *pk  = (const char *)sqlite3_column_text(stmt, 1);
    const char *pro = (const char *)sqlite3_column_text(stmt, 2);
    const char *pid = (const char *)sqlite3_column_text(stmt, 3);

    TEST_ASSERT(did && strcmp(did, "DEV-TEST-001") == 0, "device_id match");
    TEST_ASSERT(pk && strcmp(pk, "PK-12345") == 0, "product_key match");
    TEST_ASSERT(pro && strcmp(pro, "zigbee") == 0, "protocol match");
    TEST_ASSERT(pid && strcmp(pid, "ORV.LIGHT.BASIC") == 0, "profile_id match");

    TEST_ASSERT(db_step(stmt) != SQLITE_ROW, "no second row");
    db_finalize(stmt);
    return 0;
}

static int test_update_state(void)
{
    sqlite3_stmt *stmt = NULL;
    db_prepare(s_db,
        "INSERT OR REPLACE INTO device_states "
        "(device_id, pid, value, updated_at) VALUES (?1, ?2, ?3, ?4)",
        &stmt);

    db_bind_text(stmt, 1, "DEV-TEST-001");
    db_bind_text(stmt, 2, "Power");
    db_bind_text(stmt, 3, "true");
    db_bind_int64(stmt, 4, 1716552000LL);

    int rc = db_step(stmt);
    TEST_ASSERT(rc == SQLITE_DONE, "insert state done");
    db_finalize(stmt);

    db_prepare(s_db,
        "SELECT value FROM device_states WHERE device_id=?1 AND pid=?2",
        &stmt);
    db_bind_text(stmt, 1, "DEV-TEST-001");
    db_bind_text(stmt, 2, "Power");
    TEST_ASSERT(db_step(stmt) == SQLITE_ROW, "query state found");
    const char *val = (const char *)sqlite3_column_text(stmt, 0);
    TEST_ASSERT(val && strcmp(val, "true") == 0, "state value match");
    db_finalize(stmt);
    return 0;
}

static int test_transaction_rollback(void)
{
    db_begin_transaction(s_db);

    sqlite3_stmt *stmt = NULL;
    db_prepare(s_db,
        "INSERT INTO devices (device_id, product_key, protocol) "
        "VALUES (?1, ?2, ?3)", &stmt);
    db_bind_text(stmt, 1, "DEV-ROLLBACK");
    db_bind_text(stmt, 2, "PK-ROLLBACK");
    db_bind_text(stmt, 3, "zigbee");
    db_step(stmt);
    db_finalize(stmt);

    db_rollback(s_db);

    db_prepare(s_db, "SELECT COUNT(*) FROM devices WHERE device_id=?1", &stmt);
    db_bind_text(stmt, 1, "DEV-ROLLBACK");
    TEST_ASSERT(db_step(stmt) == SQLITE_ROW, "rollback query ok");
    int count = sqlite3_column_int(stmt, 0);
    TEST_ASSERT(count == 0, "rollback device not found");
    db_finalize(stmt);
    return 0;
}

static int test_transaction_commit(void)
{
    db_begin_transaction(s_db);

    sqlite3_stmt *stmt = NULL;
    db_prepare(s_db,
        "INSERT INTO devices (device_id, product_key, protocol) "
        "VALUES (?1, ?2, ?3)", &stmt);
    db_bind_text(stmt, 1, "DEV-COMMIT");
    db_bind_text(stmt, 2, "PK-COMMIT");
    db_bind_text(stmt, 3, "zigbee");
    db_step(stmt);
    db_finalize(stmt);

    db_commit(s_db);

    db_prepare(s_db, "SELECT COUNT(*) FROM devices WHERE device_id=?1", &stmt);
    db_bind_text(stmt, 1, "DEV-COMMIT");
    TEST_ASSERT(db_step(stmt) == SQLITE_ROW, "commit query ok");
    int count = sqlite3_column_int(stmt, 0);
    TEST_ASSERT(count == 1, "commit device found");
    db_finalize(stmt);
    return 0;
}

static int test_pending_sync(void)
{
    sqlite3_stmt *stmt = NULL;
    db_prepare(s_db,
        "INSERT INTO pending_sync_changes "
        "(device_id, pid, operation, value, timestamp) "
        "VALUES (?1, ?2, ?3, ?4, ?5)", &stmt);

    db_bind_text(stmt, 1, "DEV-TEST-001");
    db_bind_text(stmt, 2, "Power");
    db_bind_text(stmt, 3, "set");
    db_bind_text(stmt, 4, "false");
    db_bind_int64(stmt, 5, 1716553000000LL);

    int rc = db_step(stmt);
    TEST_ASSERT(rc == SQLITE_DONE, "insert pending done");
    db_finalize(stmt);

    db_prepare(s_db,
        "SELECT id, device_id, pid, operation, value, synced "
        "FROM pending_sync_changes WHERE device_id=?1 AND synced=0",
        &stmt);
    db_bind_text(stmt, 1, "DEV-TEST-001");
    TEST_ASSERT(db_step(stmt) == SQLITE_ROW, "pending query found");
    TEST_ASSERT(strcmp((const char *)sqlite3_column_text(stmt, 1), "DEV-TEST-001") == 0,
                "pending device_id match");
    TEST_ASSERT(sqlite3_column_int(stmt, 5) == 0, "pending synced=0");
    db_finalize(stmt);

    db_prepare(s_db,
        "UPDATE pending_sync_changes SET synced=1 WHERE device_id=?1",
        &stmt);
    db_bind_text(stmt, 1, "DEV-TEST-001");
    db_step(stmt);
    db_finalize(stmt);

    db_prepare(s_db,
        "SELECT COUNT(*) FROM pending_sync_changes WHERE device_id=?1 AND synced=0",
        &stmt);
    db_bind_text(stmt, 1, "DEV-TEST-001");
    TEST_ASSERT(db_step(stmt) == SQLITE_ROW, "pending synced query ok");
    TEST_ASSERT(sqlite3_column_int(stmt, 0) == 0, "all pending synced");
    db_finalize(stmt);
    return 0;
}

static int test_cascade_delete(void)
{
    sqlite3_stmt *stmt = NULL;
    db_prepare(s_db, "DELETE FROM devices WHERE device_id=?1", &stmt);
    db_bind_text(stmt, 1, "DEV-TEST-001");
    db_step(stmt);
    db_finalize(stmt);

    db_prepare(s_db,
        "SELECT COUNT(*) FROM device_states WHERE device_id=?1", &stmt);
    db_bind_text(stmt, 1, "DEV-TEST-001");
    TEST_ASSERT(db_step(stmt) == SQLITE_ROW, "cascade query ok");
    TEST_ASSERT(sqlite3_column_int(stmt, 0) == 0, "cascade: states deleted");
    db_finalize(stmt);

    db_prepare(s_db,
        "SELECT COUNT(*) FROM pending_sync_changes WHERE device_id=?1",
        &stmt);
    db_bind_text(stmt, 1, "DEV-TEST-001");
    TEST_ASSERT(db_step(stmt) == SQLITE_ROW, "cascade pending query ok");
    TEST_ASSERT(sqlite3_column_int(stmt, 0) == 0, "cascade: pending deleted");
    db_finalize(stmt);
    return 0;
}

static int test_crc32_known(void)
{
    const char *testfile = "/tmp/otsl_crc_test.txt";
    FILE *fp = fopen(testfile, "w");
    if (fp) {
        fprintf(fp, "123456789");
        fclose(fp);
    }

    uint32_t crc = db_crc32_file(testfile);
    unlink(testfile);

    TEST_ASSERT(crc != 0, "CRC32 non-zero for existing file");

    crc = db_crc32_file("/tmp/otsl_nonexistent_xyz.dat");
    TEST_ASSERT(crc == 0, "CRC32 zero for non-existent file");
    return 0;
}

static int test_dual_bank_backup(void)
{
    int rc = db_dual_bank_backup(s_db, s_test_dir);
    TEST_ASSERT(rc == OTSL_OK, "dual bank backup ok");

    char backup_path[640];
    snprintf(backup_path, sizeof(backup_path), "%s/%s",
             s_test_dir, OTSL_DB_BACKUP_FILE);
    TEST_ASSERT(access(backup_path, F_OK) == 0, "backup file exists");

    uint32_t crc = db_crc32_file(backup_path);
    TEST_ASSERT(crc != 0, "backup CRC non-zero");
    return 0;
}

static int test_schema_foreign_keys(void)
{
    sqlite3_stmt *stmt = NULL;
    db_prepare(s_db, "PRAGMA foreign_keys", &stmt);
    TEST_ASSERT(db_step(stmt) == SQLITE_ROW, "foreign_keys pragma ok");
    int fk_on = sqlite3_column_int(stmt, 0);
    TEST_ASSERT(fk_on == 1, "foreign_keys enabled");
    db_finalize(stmt);
    return 0;
}

typedef int (*test_func_t)(void);

int main(void)
{
    if (setup() != 0) {
        fprintf(stderr, "FAIL: setup failed\n");
        return 1;
    }

    test_func_t tests[] = {
        test_db_init_creates_file,
        test_tables_exist,
        test_insert_device,
        test_query_device,
        test_update_state,
        test_transaction_rollback,
        test_transaction_commit,
        test_pending_sync,
        test_cascade_delete,
        test_crc32_known,
        test_dual_bank_backup,
        test_schema_foreign_keys,
    };
    int n_tests = sizeof(tests) / sizeof(tests[0]);

    for (int i = 0; i < n_tests; i++) {
        printf("  Running test %d/%d...\n", i + 1, n_tests);
        if (tests[i]() == 0) {
            printf("  PASS\n");
        }
    }

    teardown();

    if (s_failures == 0) {
        printf("All %d tests passed.\n", n_tests);
        return 0;
    } else {
        printf("%d test(s) failed.\n", s_failures);
        return 1;
    }
}
