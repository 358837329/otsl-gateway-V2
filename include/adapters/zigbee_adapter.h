#ifndef OTSL_ZIGBEE_ADAPTER_H
#define OTSL_ZIGBEE_ADAPTER_H

#include <stdint.h>

typedef void (*zigbee_device_discover_cb_t)(const char *modelid, const char *mac,
                                            const char *vendor, uint16_t short_addr);

int zigbee_adapter_init(void);
int zigbee_adapter_send(const uint8_t *frame, int len);

void zigbee_adapter_set_discover_callback(zigbee_device_discover_cb_t cb);

void zigbee_adapter_simulate_new_device(const char *modelid, const char *mac,
                                        const char *vendor, uint16_t short_addr);

#endif
