#ifndef OTSL_TYPES_H
#define OTSL_TYPES_H

#include <stdint.h>

#define OTSL_DEVICE_ID_MAX          16
#define OTSL_PID_MAX                32
#define OTSL_MAPPING_ID_MAX         64
#define OTSL_TEMPLATE_ID_MAX        64
#define OTSL_PROFILE_ID_MAX         64
#define OTSL_MANUFACTURER_MAX       32
#define OTSL_MODEL_MAX              32
#define OTSL_PRODUCT_KEY_MAX        64
#define OTSL_GATEWAY_ID_MAX         32
#define OTSL_PROTOCOL_MAX           16

#define OTSL_MAX_CAP_ID             512
#define OTSL_MAX_MAPPINGS           256
#define OTSL_MAX_TEMPLATES          64
#define OTSL_MAX_PROFILES           128
#define OTSL_MAX_ENDPOINTS          100
#define OTSL_MAX_BINDINGS           16
#define OTSL_MAX_CAPS_PER_EP        16

#define OTSL_FRAME_MAX              256
#define OTSL_VALUE_JSON_MAX         512
#define OTSL_DESC_MIN_LEN           8

enum {
    OTSL_OK                     = 0,
    OTSL_ERR_UNKNOWN            = -1,
    OTSL_ERR_DEVICE_NOT_FOUND   = -2,
    OTSL_ERR_UNSUPPORTED_CAP    = -3,
    OTSL_ERR_NO_MAPPING         = -4,
    OTSL_ERR_SEND_FAILED        = -5,
    OTSL_ERR_CROSS_GATEWAY      = -6,
    OTSL_ERR_CLOUD_SYNC         = -7,
    OTSL_ERR_CONFIG_INVALID     = -8,
    OTSL_ERR_PARSE_FAILED       = -9,
};

typedef uint16_t cap_id_t;

enum otsl_protocol {
    OTSL_PROTO_ZIGBEE           = 0,
    OTSL_PROTO_UART             = 1,
};

enum otsl_cap_type {
    OTSL_CAP_PROPERTY           = 0,
    OTSL_CAP_EVENT              = 1,
    OTSL_CAP_COMMAND            = 2,
};

enum otsl_access {
    OTSL_ACCESS_READ            = 0,
    OTSL_ACCESS_RW              = 1,
};

enum otsl_resolution_source {
    OTSL_RESOLVE_PROFILE        = 0,
    OTSL_RESOLVE_TEMPLATE       = 1,
    OTSL_RESOLVE_DEFAULT        = 2,
    OTSL_RESOLVE_NONE           = 3,
};

struct otsl_cap_metadata {
    char     pid[OTSL_PID_MAX];
    cap_id_t cap_id;
    int      type;
    int      access;
    char     data_type[16];
    char     range[64];
    char     unit[16];
    char     desc_i18n[64];
};

struct otsl_cap_mapping_bind {
    cap_id_t cap_id;
    uint8_t  mapping_idx;
};

struct otsl_ep_map_entry {
    char     device_id[OTSL_DEVICE_ID_MAX];
    uint16_t zb_short_addr;
    uint64_t ieee_addr;
    uint8_t  endpoint;
    uint16_t profile_ref;
    uint8_t  protocol;
    uint8_t  n_bindings;
    struct   otsl_cap_mapping_bind bindings[OTSL_MAX_BINDINGS];
};

struct otsl_endpoint_def {
    uint8_t  ep;
    char     ep_type[32];
    char     sub_category[32];
    char     name_i18n[64];
    uint8_t  n_caps;
    char     caps[OTSL_MAX_CAPS_PER_EP][OTSL_PID_MAX];
};

struct otsl_template {
    char     template_id[OTSL_TEMPLATE_ID_MAX];
    char     category[32];
    char     name_i18n[64];
    char     icon[32];
    char     power[16];
    char     description[256];
    uint8_t  n_endpoints;
    struct   otsl_endpoint_def endpoints[OTSL_MAX_ENDPOINTS];
};

struct otsl_profile {
    char     profile_id[OTSL_PROFILE_ID_MAX];
    char     based_on[OTSL_TEMPLATE_ID_MAX];
    char     model[OTSL_MODEL_MAX];
    char     manufacturer[OTSL_MANUFACTURER_MAX];
    char     protocol[OTSL_PROTOCOL_MAX];
    uint8_t  protocol_enum;
    char     description[256];
    uint8_t  n_cap_mappings;
    struct {
        char pid[OTSL_PID_MAX];
        char mapping_id[OTSL_MAPPING_ID_MAX];
    } cap_mappings[OTSL_MAX_BINDINGS];
    uint8_t  n_extra_endpoints;
    struct   otsl_endpoint_def extra_endpoints[4];
};

struct otsl_mapping {
    char     mapping_id[OTSL_MAPPING_ID_MAX];
    char     pid[OTSL_PID_MAX];
    uint8_t  protocol;
    int      is_default;
    char     description[256];
    char     downlink_json[OTSL_FRAME_MAX];
    char     uplink_json[OTSL_FRAME_MAX];
};

#endif
