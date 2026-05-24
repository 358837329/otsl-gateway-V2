#define MODULE_NAME "RUNTIME"
#include "otsl/otsl_types.h"
#include "otsl/otsl_engine.h"
#include "log.h"

int otsl_engine_init(const char *config_dir)
{
    (void)config_dir;
    LOG_I("otsl_engine_init stub dir=%s", config_dir);
    return OTSL_OK;
}

int otsl_engine_register_device(struct otsl_ep_map_entry *entry)
{
    (void)entry;
    LOG_W("otsl_engine_register_device stub");
    return -1;
}
