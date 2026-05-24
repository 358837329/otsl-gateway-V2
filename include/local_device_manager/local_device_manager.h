#ifndef OTSL_LOCAL_DEVICE_MANAGER_H
#define OTSL_LOCAL_DEVICE_MANAGER_H

#include "local_device_types.h"
#include <sqlite3.h>

#define LDM_MAX_DEVICES             128
#define LDM_MAX_PENDING_DISCOVERIES 32

struct ldm_pending_discovery {
    char modelid[64];
    char mac[64];
    char vendor[64];
    char short_addr[16];
    char protocol[16];
    int64_t timestamp;
};

typedef void (*ldm_sync_callback_t)(const char *device_id, const char *pid,
                                    const char *value_json, int64_t timestamp);

typedef void (*ldm_discover_callback_t)(const char *modelid, const char *mac,
                                        const char *vendor,
                                        const char *short_addr,
                                        const char *protocol);

int ldm_init(sqlite3 *db);

int ldm_add_device(struct local_device_info *info);

int ldm_add_device_with_states(struct local_device_info *info,
                               const char *states_json);

int ldm_update_state(const char *device_id, const char *pid,
                     const char *value_json, int record_pending);

int ldm_set_online(const char *device_id, int online);

int ldm_remove_device(const char *device_id);

int ldm_has_device(const char *device_id);

int ldm_get_device_info(const char *device_id, struct local_device_info *out);

int ldm_get_state(const char *device_id, const char *pid,
                  char *out_value, int out_size);

int ldm_get_all_device_ids(char out_ids[][OTSL_DEVICE_ID_MAX],
                           int max_count, int *out_count);

int ldm_get_pending_count(void);

int ldm_sync_pending(ldm_sync_callback_t cb, int max_count);

int ldm_shutdown(void);

int ldm_add_pending_discovery(const char *modelid, const char *mac,
                              const char *vendor, const char *short_addr,
                              const char *protocol);

int ldm_flush_pending_discoveries(ldm_discover_callback_t cb);

#endif
