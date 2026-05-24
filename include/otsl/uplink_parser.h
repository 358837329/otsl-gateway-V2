#ifndef OTSL_UPLINK_PARSER_H
#define OTSL_UPLINK_PARSER_H

#include "otsl_types.h"
#include "cJSON.h"

int uplink_parser_parse_raw(const uint8_t *raw_frame, int raw_len,
                            uint8_t protocol,
                            char *out_device_id, int device_id_size,
                            char *out_pid, int pid_size,
                            cJSON **out_value,
                            int *out_ep);

int uplink_parser_match_mapping(const uint8_t *raw_frame, int raw_len,
                                const struct otsl_mapping *m,
                                cJSON **out_value, int *out_ep);

#endif
