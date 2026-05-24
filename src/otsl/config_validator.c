#define MODULE_NAME "CAP"
#include "otsl/config_validator.h"
#include "otsl/otsl_types.h"
#include "cJSON.h"
#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

static int validate_description(cJSON *root, const char *file_path)
{
    cJSON *desc = cJSON_GetObjectItem(root, "description");
    if (!cJSON_IsString(desc)) {
        LOG_E("config validate: missing/invalid description field config_file=%s",
              file_path);
        return OTSL_ERR_CONFIG_INVALID;
    }

    const char *desc_str = desc->valuestring;
    int len = (int)strlen(desc_str);
    if (len < OTSL_DESC_MIN_LEN) {
        LOG_E("config validate: description too short len=%d min=%d config_file=%s",
              len, OTSL_DESC_MIN_LEN, file_path);
        return OTSL_ERR_CONFIG_INVALID;
    }

    if (strcmp(desc_str, "TODO") == 0 || strcmp(desc_str, "description") == 0) {
        LOG_E("config validate: description is placeholder value='%s' config_file=%s",
              desc_str, file_path);
        return OTSL_ERR_CONFIG_INVALID;
    }

    return OTSL_OK;
}

static int validate_mapping_pid_in_description(cJSON *root, const char *file_path)
{
    cJSON *pid = cJSON_GetObjectItem(root, "pid");
    cJSON *desc = cJSON_GetObjectItem(root, "description");

    if (!cJSON_IsString(pid) || !cJSON_IsString(desc)) {
        LOG_E("config validate: mapping missing pid or description config_file=%s",
              file_path);
        return OTSL_ERR_CONFIG_INVALID;
    }

    if (!strstr(desc->valuestring, pid->valuestring)) {
        LOG_E("config validate: mapping description does not contain pid pid=%s config_file=%s",
              pid->valuestring, file_path);
        return OTSL_ERR_CONFIG_INVALID;
    }

    return OTSL_OK;
}

static int read_file(const char *path, char **out_data, long *out_len)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;

    fseek(fp, 0, SEEK_END);
    *out_len = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    *out_data = (char *)malloc(*out_len + 1);
    if (!*out_data) {
        fclose(fp);
        return -1;
    }

    size_t nread = fread(*out_data, 1, *out_len, fp);
    if (nread != (size_t)*out_len && ferror(fp)) {
        free(*out_data);
        fclose(fp);
        return -1;
    }

    (*out_data)[*out_len] = '\0';
    fclose(fp);
    return 0;
}

static int validate_json_file(const char *path, const char *file_type)
{
    char *data = NULL;
    long  len  = 0;

    if (read_file(path, &data, &len) != 0) {
        LOG_E("config validate: cannot read file config_file=%s", path);
        return OTSL_ERR_CONFIG_INVALID;
    }

    cJSON *root = cJSON_Parse(data);
    free(data);

    if (!root) {
        LOG_E("config validate: json parse failed config_file=%s", path);
        return OTSL_ERR_PARSE_FAILED;
    }

    int rc = validate_description(root, path);
    if (rc != OTSL_OK) {
        cJSON_Delete(root);
        return rc;
    }

    if (file_type && strcmp(file_type, "mapping") == 0) {
        rc = validate_mapping_pid_in_description(root, path);
    }

    cJSON_Delete(root);
    return rc;
}

static int scan_directory(const char *dir_path, const char *file_type)
{
    DIR *dir = opendir(dir_path);
    if (!dir) {
        LOG_W("config validate: cannot open directory path=%s", dir_path);
        return OTSL_OK;
    }

    int errors = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;

        const char *ext = strrchr(entry->d_name, '.');
        if (!ext || strcmp(ext, ".json") != 0) continue;

        char full_path[512];
        snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, entry->d_name);

        int rc = validate_json_file(full_path, file_type);
        if (rc != OTSL_OK) {
            errors++;
        }
    }

    closedir(dir);
    return (errors == 0) ? OTSL_OK : OTSL_ERR_CONFIG_INVALID;
}

int config_validate_all(const char *config_dir)
{
    int errors = 0;

    LOG_I("config validate: starting config_dir=%s", config_dir);

    char path[512];

    snprintf(path, sizeof(path), "%s/caps.json", config_dir);
    if (validate_json_file(path, NULL) != OTSL_OK) errors++;

    snprintf(path, sizeof(path), "%s/cap_id_map.json", config_dir);
    if (validate_json_file(path, NULL) != OTSL_OK) errors++;

    snprintf(path, sizeof(path), "%s/mappings/zigbee", config_dir);
    if (scan_directory(path, "mapping") != OTSL_OK) errors++;

    snprintf(path, sizeof(path), "%s/mappings/uart", config_dir);
    if (scan_directory(path, "mapping") != OTSL_OK) errors++;

    if (errors > 0) {
        LOG_E("config validate: %d validation error(s) found", errors);
        return OTSL_ERR_CONFIG_INVALID;
    }

    LOG_I("config validate: all checks passed");
    return OTSL_OK;
}

int config_validate_file(const char *file_path, const char *file_type)
{
    return validate_json_file(file_path, file_type);
}
