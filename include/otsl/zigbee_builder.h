#ifndef OTSL_ZIGBEE_BUILDER_H
#define OTSL_ZIGBEE_BUILDER_H

#include "otsl_types.h"
#include "mapping_pool.h"
#include "cJSON.h"

int zigbee_builder_build(struct otsl_mapping *mapping,
                         struct otsl_ep_map_entry *ep,
                         cJSON *value,
                         uint8_t *out_frame, int *out_len);

#endif
