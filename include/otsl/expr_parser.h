#ifndef OTSL_EXPR_PARSER_H
#define OTSL_EXPR_PARSER_H

#include <stdint.h>

#define OTSL_EXPR_MAX_BYTECODE 512

enum otsl_expr_opcode {
    OTSL_OP_NOP         = 0x00,
    OTSL_OP_PUSH_INT    = 0x01,
    OTSL_OP_PUSH_STR    = 0x02,
    OTSL_OP_PUSH_VAR    = 0x03,
    OTSL_OP_PUSH_NULL   = 0x04,
    OTSL_OP_DUP         = 0x05,
    OTSL_OP_POP         = 0x06,

    OTSL_OP_ADD         = 0x10,
    OTSL_OP_SUB         = 0x11,
    OTSL_OP_MUL         = 0x12,
    OTSL_OP_DIV         = 0x13,
    OTSL_OP_MOD         = 0x14,
    OTSL_OP_NEG         = 0x15,

    OTSL_OP_AND         = 0x20,
    OTSL_OP_OR          = 0x21,
    OTSL_OP_XOR         = 0x22,
    OTSL_OP_NOT         = 0x23,
    OTSL_OP_SHL         = 0x24,
    OTSL_OP_SHR         = 0x25,

    OTSL_OP_EQ          = 0x30,
    OTSL_OP_NE          = 0x31,
    OTSL_OP_LT          = 0x32,
    OTSL_OP_GT          = 0x33,
    OTSL_OP_LE          = 0x34,
    OTSL_OP_GE          = 0x35,

    OTSL_OP_JMP         = 0x40,
    OTSL_OP_JMP_FALSE   = 0x41,
    OTSL_OP_JMP_TRUE    = 0x42,

    OTSL_OP_CALL        = 0x50,
    OTSL_OP_RET         = 0x51,

    OTSL_OP_PUSH_ARRAY  = 0x60,
    OTSL_OP_PUSH_OBJECT = 0x61,
    OTSL_OP_LOAD_MAP    = 0x62,
    OTSL_OP_LOAD_IDX    = 0x63,
    OTSL_OP_LOAD_MEMBER = 0x64,
};

enum otsl_expr_var_id {
    OTSL_VAR_VALUE  = 0,
    OTSL_VAR_RAW    = 1,
    OTSL_VAR_BYTES  = 2,
    OTSL_VAR_EP     = 3,
};

enum otsl_expr_func_id {
    OTSL_FUNC_ROUND     = 0,
    OTSL_FUNC_LOW       = 1,
    OTSL_FUNC_HIGH      = 2,
    OTSL_FUNC_MIN       = 3,
    OTSL_FUNC_MAX       = 4,
    OTSL_FUNC_MIREDS    = 5,
    OTSL_FUNC_CRC8      = 6,
    OTSL_FUNC_POW       = 7,
    OTSL_FUNC_FXOR      = 8,
};

struct otsl_expr_bytecode {
    uint8_t ops[OTSL_EXPR_MAX_BYTECODE];
    int     len;
};

int expr_parse(const char *source, struct otsl_expr_bytecode *out_bc);

#endif
