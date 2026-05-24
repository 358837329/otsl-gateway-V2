#ifndef OTSL_LOCAL_DEVICE_DB_H
#define OTSL_LOCAL_DEVICE_DB_H

#include <sqlite3.h>
#include "local_device_types.h"

int local_device_db_init(sqlite3 *db);

int local_device_db_insert_device(sqlite3 *db, struct local_device_info *info);

int local_device_db_update_device(sqlite3 *db, struct local_device_info *info);

int local_device_db_set_online(sqlite3 *db, const char *device_id, int online,
                               int64_t timestamp);

int local_device_db_update_state(sqlite3 *db, const char *device_id,
                                 const char *pid, const char *value_json,
                                 int64_t timestamp, int record_pending);

int local_device_db_delete_device(sqlite3 *db, const char *device_id);

int local_device_db_get_device(sqlite3 *db, const char *device_id,
                                struct local_device_info *out);

int local_device_db_get_state(sqlite3 *db, const char *device_id,
                               const char *pid,
                               char *out_value, int out_value_size);

int local_device_db_get_all_device_ids(sqlite3 *db,
                                        char out_ids[][OTSL_DEVICE_ID_MAX],
                                        int max_count, int *out_count);

struct pending_change_row {
    int64_t  id;
    char     device_id[OTSL_DEVICE_ID_MAX];
    char     pid[OTSL_PID_MAX];
    char     operation[16];
    char     value[256];
    int64_t  timestamp;
};

int local_device_db_get_pending(sqlite3 *db, int limit,
                                struct pending_change_row *out_rows,
                                int *out_count);

int local_device_db_mark_synced(sqlite3 *db, const int64_t *ids, int count);

#endif
