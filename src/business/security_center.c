#define MODULE_NAME "RUNTIME"
#include "business/security_center.h"
int security_center_set_mode(const char *mode) { (void)mode; return 0; }
int security_center_get_mode(char *out_mode, int out_size) { (void)out_mode; (void)out_size; return -1; }
int security_center_on_alarm(const char *device_id, const char *pid, const char *value_json)
{ (void)device_id; (void)pid; (void)value_json; return 0; }
