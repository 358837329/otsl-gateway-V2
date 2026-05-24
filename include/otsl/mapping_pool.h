#ifndef OTSL_MAPPING_POOL_H
#define OTSL_MAPPING_POOL_H

#include "otsl_types.h"
#include "cJSON.h"

int mapping_pool_load(const char *mappings_dir);

int mapping_pool_rebuild_default_table(void);

const struct otsl_mapping *mapping_pool_resolve(
    const struct otsl_ep_map_entry *ep, cap_id_t cap_id,
    int *out_source);

const struct otsl_mapping *mapping_pool_get(const char *mapping_id);

int mapping_pool_get_index(const char *mapping_id);

int mapping_pool_get_count(void);

void mapping_pool_dump(void);

#endif
