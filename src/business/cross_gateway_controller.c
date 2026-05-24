#define MODULE_NAME "RUNTIME"
#include "business/cross_gateway_controller.h"
int cgc_init(const char *local_gateway_id, const char *local_ip, int http_port)
{ (void)local_gateway_id; (void)local_ip; (void)http_port; return 0; }
int cgc_control_remote(const char *target_device_id, const char *pid,
                       cJSON *value, char *out_error, int out_error_size)
{ (void)target_device_id; (void)pid; (void)value; (void)out_error; (void)out_error_size; return -1; }
