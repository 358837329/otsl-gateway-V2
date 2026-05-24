#ifndef OTSL_HOME_DEVICE_MANAGER_H
#define OTSL_HOME_DEVICE_MANAGER_H

#include "home_device_types.h"
#include <sqlite3.h>

#define HDM_MAX_DEVICES 128

int hdm_init(sqlite3 *db);

int hdm_update_device_info(struct home_device_info *info);

int hdm_update_device_state(const char *device_id, const char *pid,
                            const char *value_json, int64_t timestamp_ms);

int hdm_remove_device(const char *device_id);

int hdm_get_device_info(const char *device_id, struct home_device_info *out);

int hdm_get_device_state(const char *device_id, const char *pid,
                         char *out_value, int out_size);

int hdm_has_device(const char *device_id);

int hdm_get_all_device_ids(char out_ids[][OTSL_DEVICE_ID_MAX],
                           int max_count, int *out_count);

int hdm_cleanup_stale(int64_t max_age_seconds);

int hdm_shutdown(void);

#endif
