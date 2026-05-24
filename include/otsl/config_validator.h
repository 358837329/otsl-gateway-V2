#ifndef OTSL_CONFIG_VALIDATOR_H
#define OTSL_CONFIG_VALIDATOR_H

#include "otsl_types.h"

int config_validate_all(const char *config_dir);

int config_validate_file(const char *file_path, const char *file_type);

#endif
