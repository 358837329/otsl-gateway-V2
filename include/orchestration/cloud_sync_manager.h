#ifndef OTSL_CLOUD_SYNC_MANAGER_H
#define OTSL_CLOUD_SYNC_MANAGER_H

int csm_init(void);
int csm_set_cloud_connected(int connected);
int csm_is_connected(void);
int csm_sync_pending(void);

typedef void (*csm_publish_cb_t)(const char *topic, const char *payload);
void csm_set_publish_callback(csm_publish_cb_t cb);

typedef void (*csm_discover_cb_t)(const char *modelid, const char *mac,
                                  const char *vendor, const char *short_addr,
                                  const char *protocol);
void csm_set_discover_callback(csm_discover_cb_t cb);

int csm_flush_pending_discoveries(void);

#endif
