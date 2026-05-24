#ifndef OTSL_EXPRESSION_EXECUTOR_H
#define OTSL_EXPRESSION_EXECUTOR_H

#include "cJSON.h"
#include "expr_parser.h"

#define OTSL_EXPR_MAX_STACK 64

struct otsl_expr_context {
    cJSON *var_value;
    cJSON *var_raw;
    cJSON *var_bytes;
    int    var_ep;
};

int expr_execute_init(struct otsl_expr_context *ctx, cJSON *value);

int expr_execute_init_full(struct otsl_expr_context *ctx,
                           cJSON *value, cJSON *raw,
                           const uint8_t *bytes_data, int bytes_len,
                           int ep);

int expr_execute(const struct otsl_expr_bytecode *bc,
                 struct otsl_expr_context *ctx,
                 cJSON **out_result);

#endif
