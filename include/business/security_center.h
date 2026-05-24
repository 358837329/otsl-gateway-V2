#ifndef OTSL_SECURITY_CENTER_H
#define OTSL_SECURITY_CENTER_H

int security_center_set_mode(const char *mode);
int security_center_get_mode(char *out_mode, int out_size);
int security_center_on_alarm(const char *device_id, const char *pid,
                             const char *value_json);

#endif
