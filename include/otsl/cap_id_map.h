#ifndef OTSL_CAP_ID_MAP_H
#define OTSL_CAP_ID_MAP_H

#include "otsl_types.h"

int cap_id_map_load(const char *json_path);
int cap_id_map_pid_to_capid(const char *pid, cap_id_t *out_capid);
int cap_id_map_capid_to_pid(cap_id_t cap_id, const char **out_pid);

#endif
