#ifndef OTSL_HOME_DEVICE_DB_H
#define OTSL_HOME_DEVICE_DB_H

#include <sqlite3.h>
#include "home_device_types.h"

int home_device_db_init(sqlite3 *db);

int home_device_db_upsert_device(sqlite3 *db, struct home_device_info *info);

int home_device_db_update_state(sqlite3 *db, const char *device_id,
                                const char *pid, const char *value_json,
                                int64_t timestamp_ms);

int home_device_db_remove_device(sqlite3 *db, const char *device_id);

int home_device_db_get_device(sqlite3 *db, const char *device_id,
                               struct home_device_info *out);

int home_device_db_get_state(sqlite3 *db, const char *device_id,
                              const char *pid,
                              char *out_value, int out_value_size);

int home_device_db_get_all_ids(sqlite3 *db,
                                char out_ids[][OTSL_DEVICE_ID_MAX],
                                int max_count, int *out_count);

int home_device_db_cleanup_stale(sqlite3 *db, int64_t max_age_seconds);

#endif
