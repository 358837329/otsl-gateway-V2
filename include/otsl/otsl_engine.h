#ifndef OTSL_ENGINE_H
#define OTSL_ENGINE_H

#include "otsl_types.h"

int otsl_engine_init(const char *config_dir);
int otsl_engine_register_device(struct otsl_ep_map_entry *entry);

#endif
