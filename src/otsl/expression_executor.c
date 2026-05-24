#define MODULE_NAME "EXPR"
#include "otsl/expression_executor.h"
#include "log.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

static cJSON *s_stack[OTSL_EXPR_MAX_STACK];
static int    s_sp;

static int read_int32(const uint8_t *ops, int *ip)
{
    int32_t val = (int32_t)ops[*ip] | ((int32_t)ops[*ip + 1] << 8)
                | ((int32_t)ops[*ip + 2] << 16) | ((int32_t)ops[*ip + 3] << 24);
    *ip += 4;
    return val;
}

static int16_t read_int16(const uint8_t *ops, int *ip)
{
    int16_t val = (int16_t)(ops[*ip] | (ops[*ip + 1] << 8));
    *ip += 2;
    return val;
}

static void push(cJSON *v)
{
    if (s_sp < OTSL_EXPR_MAX_STACK) {
        s_stack[s_sp++] = v;
    }
}

static cJSON *pop(void)
{
    if (s_sp > 0) return s_stack[--s_sp];
    return NULL;
}

static cJSON *peek(void)
{
    if (s_sp > 0) return s_stack[s_sp - 1];
    return NULL;
}

static int is_truthy(cJSON *v)
{
    if (!v) return 0;
    if (cJSON_IsTrue(v)) return 1;
    if (cJSON_IsFalse(v)) return 0;
    if (cJSON_IsNull(v)) return 0;
    if (cJSON_IsNumber(v)) return cJSON_GetNumberValue(v) != 0;
    if (cJSON_IsString(v)) return strlen(v->valuestring) > 0;
    if (cJSON_IsArray(v)) return cJSON_GetArraySize(v) > 0;
    return 0;
}

static int int_val(cJSON *v)
{
    if (cJSON_IsNumber(v)) return (int)cJSON_GetNumberValue(v);
    return 0;
}

static cJSON *exec_func(int func_id, int nargs, struct otsl_expr_context *ctx)
{
    cJSON *args[8];
    for (int i = nargs - 1; i >= 0; i--) {
        args[i] = pop();
    }

    switch (func_id) {
    case OTSL_FUNC_ROUND:
        return cJSON_CreateNumber(round(cJSON_GetNumberValue(args[0])));

    case OTSL_FUNC_LOW:
        return cJSON_CreateNumber(int_val(args[0]) & 0xFF);

    case OTSL_FUNC_HIGH:
        return cJSON_CreateNumber((int_val(args[0]) >> 8) & 0xFF);

    case OTSL_FUNC_MIN:
        return cJSON_CreateNumber(
            fmin(cJSON_GetNumberValue(args[0]), cJSON_GetNumberValue(args[1])));

    case OTSL_FUNC_MAX:
        return cJSON_CreateNumber(
            fmax(cJSON_GetNumberValue(args[0]), cJSON_GetNumberValue(args[1])));

    case OTSL_FUNC_MIREDS:
        return cJSON_CreateNumber(1000000.0 / cJSON_GetNumberValue(args[0]));

    case OTSL_FUNC_CRC8: {
        uint8_t crc = 0;
        if (cJSON_IsArray(args[0])) {
            int n = cJSON_GetArraySize(args[0]);
            for (int i = 0; i < n; i++) {
                cJSON *item = cJSON_GetArrayItem(args[0], i);
                crc ^= (uint8_t)int_val(item);
                for (int j = 0; j < 8; j++)
                    crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
            }
        }
        return cJSON_CreateNumber(crc);
    }

    case OTSL_FUNC_POW:
        return cJSON_CreateNumber(
            pow(cJSON_GetNumberValue(args[0]), cJSON_GetNumberValue(args[1])));

    case OTSL_FUNC_FXOR: {
        int result = 0;
        if (cJSON_IsArray(args[0])) {
            int n = cJSON_GetArraySize(args[0]);
            for (int i = 0; i < n; i++) {
                result ^= int_val(cJSON_GetArrayItem(args[0], i));
            }
        }
        return cJSON_CreateNumber(result);
    }

    default:
        LOG_W("exec_func unknown func_id=%d", func_id);
        return cJSON_CreateNull();
    }

    (void)ctx;
    for (int i = 0; i < nargs; i++) {
        if (args[i]) cJSON_Delete(args[i]);
    }
}

int expr_execute_init(struct otsl_expr_context *ctx, cJSON *value)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->var_value = value;
    ctx->var_raw   = value;
    ctx->var_ep    = 1;
    return 0;
}

int expr_execute_init_full(struct otsl_expr_context *ctx,
                           cJSON *value, cJSON *raw,
                           const uint8_t *bytes_data, int bytes_len,
                           int ep)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->var_value = value;
    ctx->var_raw   = raw ? raw : value;
    ctx->var_ep    = ep;

    if (bytes_data && bytes_len > 0) {
        ctx->var_bytes = cJSON_CreateArray();
        for (int i = 0; i < bytes_len; i++) {
            cJSON_AddItemToArray(ctx->var_bytes,
                                 cJSON_CreateNumber(bytes_data[i]));
        }
    }
    return 0;
}

int expr_execute(const struct otsl_expr_bytecode *bc,
                 struct otsl_expr_context *ctx,
                 cJSON **out_result)
{
    if (!bc || !ctx || !out_result) return -1;
    if (bc->len == 0) { *out_result = cJSON_CreateNull(); return 0; }

    s_sp = 0;
    memset(s_stack, 0, sizeof(s_stack));

    int ip = 0;
    const uint8_t *ops = bc->ops;

    while (ip < bc->len) {
        uint8_t op = ops[ip++];

        switch (op) {
        case OTSL_OP_NOP:
            break;

        case OTSL_OP_PUSH_INT:
            push(cJSON_CreateNumber(read_int32(ops, &ip)));
            break;

        case OTSL_OP_PUSH_STR: {
            int slen = ops[ip++];
            if (slen > 127) slen = 127;
            char tmp[128];
            memcpy(tmp, ops + ip, slen);
            tmp[slen] = '\0';
            ip += slen;
            push(cJSON_CreateString(tmp));
            break;
        }

        case OTSL_OP_PUSH_VAR: {
            uint8_t vid = ops[ip++];
            cJSON *v = NULL;
            switch (vid) {
            case OTSL_VAR_VALUE:
                v = ctx->var_value ? cJSON_Duplicate(ctx->var_value, 1) : cJSON_CreateNull();
                break;
            case OTSL_VAR_RAW:
                v = ctx->var_raw ? cJSON_Duplicate(ctx->var_raw, 1) : cJSON_CreateNull();
                break;
            case OTSL_VAR_BYTES:
                v = ctx->var_bytes ? cJSON_Duplicate(ctx->var_bytes, 1) : cJSON_CreateArray();
                break;
            case OTSL_VAR_EP:
                v = cJSON_CreateNumber(ctx->var_ep);
                break;
            default:
                v = cJSON_CreateNull();
                break;
            }
            push(v);
            break;
        }

        case OTSL_OP_PUSH_NULL:
            push(cJSON_CreateNull());
            break;

        case OTSL_OP_DUP: {
            cJSON *top = peek();
            push(top ? cJSON_Duplicate(top, 1) : cJSON_CreateNull());
            break;
        }

        case OTSL_OP_POP: {
            cJSON *v = pop();
            if (v) cJSON_Delete(v);
            break;
        }

        case OTSL_OP_ADD:
        case OTSL_OP_SUB:
        case OTSL_OP_MUL:
        case OTSL_OP_DIV:
        case OTSL_OP_MOD: {
            cJSON *b = pop();
            cJSON *a = pop();
            double av = a ? cJSON_GetNumberValue(a) : 0;
            double bv = b ? cJSON_GetNumberValue(b) : 0;
            double r;
            switch (op) {
            case OTSL_OP_ADD: r = av + bv; break;
            case OTSL_OP_SUB: r = av - bv; break;
            case OTSL_OP_MUL: r = av * bv; break;
            case OTSL_OP_DIV: r = bv != 0 ? av / bv : 0; break;
            case OTSL_OP_MOD: r = bv != 0 ? fmod(av, bv) : 0; break;
            default: r = 0; break;
            }
            push(cJSON_CreateNumber(r));
            if (a) cJSON_Delete(a);
            if (b) cJSON_Delete(b);
            break;
        }

        case OTSL_OP_NEG: {
            cJSON *a = pop();
            push(cJSON_CreateNumber(-cJSON_GetNumberValue(a)));
            if (a) cJSON_Delete(a);
            break;
        }

        case OTSL_OP_AND:
        case OTSL_OP_OR:
        case OTSL_OP_XOR: {
            cJSON *b = pop();
            cJSON *a = pop();
            int r;
            switch (op) {
            case OTSL_OP_AND: r = int_val(a) & int_val(b); break;
            case OTSL_OP_OR:  r = int_val(a) | int_val(b); break;
            case OTSL_OP_XOR: r = int_val(a) ^ int_val(b); break;
            default: r = 0; break;
            }
            push(cJSON_CreateNumber(r));
            if (a) cJSON_Delete(a);
            if (b) cJSON_Delete(b);
            break;
        }

        case OTSL_OP_NOT: {
            cJSON *a = pop();
            int truthy = is_truthy(a);
            push(truthy ? cJSON_CreateFalse() : cJSON_CreateTrue());
            if (a) cJSON_Delete(a);
            break;
        }

        case OTSL_OP_SHL:
        case OTSL_OP_SHR: {
            cJSON *b = pop();
            cJSON *a = pop();
            int r;
            if (op == OTSL_OP_SHL) r = int_val(a) << int_val(b);
            else                    r = int_val(a) >> int_val(b);
            push(cJSON_CreateNumber(r));
            if (a) cJSON_Delete(a);
            if (b) cJSON_Delete(b);
            break;
        }

        case OTSL_OP_EQ:
        case OTSL_OP_NE:
        case OTSL_OP_LT:
        case OTSL_OP_GT:
        case OTSL_OP_LE:
        case OTSL_OP_GE: {
            cJSON *b = pop();
            cJSON *a = pop();
            double av = a ? cJSON_GetNumberValue(a) : 0;
            double bv = b ? cJSON_GetNumberValue(b) : 0;
            int r;
            switch (op) {
            case OTSL_OP_EQ: r = (av == bv); break;
            case OTSL_OP_NE: r = (av != bv); break;
            case OTSL_OP_LT: r = (av < bv);  break;
            case OTSL_OP_GT: r = (av > bv);  break;
            case OTSL_OP_LE: r = (av <= bv); break;
            case OTSL_OP_GE: r = (av >= bv); break;
            default: r = 0; break;
            }
            push(r ? cJSON_CreateTrue() : cJSON_CreateFalse());
            if (a) cJSON_Delete(a);
            if (b) cJSON_Delete(b);
            break;
        }

        case OTSL_OP_JMP: {
            int16_t off = read_int16(ops, &ip);
            ip += off;
            break;
        }

        case OTSL_OP_JMP_FALSE: {
            int16_t off = read_int16(ops, &ip);
            cJSON *cond = pop();
            if (!is_truthy(cond)) ip += off;
            if (cond) cJSON_Delete(cond);
            break;
        }

        case OTSL_OP_JMP_TRUE: {
            int16_t off = read_int16(ops, &ip);
            cJSON *cond = pop();
            if (is_truthy(cond)) ip += off;
            if (cond) cJSON_Delete(cond);
            break;
        }

        case OTSL_OP_CALL: {
            uint8_t fid = ops[ip++];
            uint8_t nargs = ops[ip++];
            push(exec_func(fid, nargs, ctx));
            break;
        }

        case OTSL_OP_PUSH_ARRAY: {
            uint8_t n = ops[ip++];
            cJSON *arr = cJSON_CreateArray();
            cJSON *items[64];
            for (int i = n - 1; i >= 0; i--) {
                items[i] = pop();
            }
            for (int i = 0; i < n; i++) {
                cJSON_AddItemToArray(arr, items[i] ? items[i] : cJSON_CreateNull());
            }
            push(arr);
            break;
        }

        case OTSL_OP_PUSH_OBJECT: {
            uint8_t npairs = ops[ip++];
            cJSON *obj = cJSON_CreateObject();
            for (int pi = 0; pi < npairs; pi++) {
                cJSON *val = pop();
                cJSON *key = pop();
                const char *k = key && key->valuestring ? key->valuestring : "";
                cJSON_AddItemToObject(obj, k, val ? val : cJSON_CreateNull());
                if (key) cJSON_Delete(key);
            }
            push(obj);
            break;
        }

        case OTSL_OP_LOAD_IDX: {
            cJSON *idx_json = pop();
            cJSON *base = pop();
            if (cJSON_IsObject(base)) {
                const char *key = cJSON_GetStringValue(idx_json);
                cJSON *item = key ? cJSON_GetObjectItem(base, key) : NULL;
                push(item ? cJSON_Duplicate(item, 1) : cJSON_CreateNull());
            } else if (cJSON_IsArray(base)) {
                int idx = int_val(idx_json);
                cJSON *item = cJSON_GetArrayItem(base, idx);
                push(item ? cJSON_Duplicate(item, 1) : cJSON_CreateNull());
            } else {
                push(cJSON_CreateNull());
            }
            if (idx_json) cJSON_Delete(idx_json);
            if (base) cJSON_Delete(base);
            break;
        }

        case OTSL_OP_LOAD_MEMBER: {
            cJSON *key = pop();
            cJSON *obj = pop();
            const char *k = key && key->valuestring ? key->valuestring : "";
            cJSON *item = cJSON_GetObjectItem(obj, k);
            push(item ? cJSON_Duplicate(item, 1) : cJSON_CreateNull());
            if (key) cJSON_Delete(key);
            if (obj) cJSON_Delete(obj);
            break;
        }

        default:
            LOG_E("expr_execute unknown opcode op=0x%02X ip=%d", op, ip - 1);
            *out_result = cJSON_CreateNull();
            return -1;
        }
    }

    cJSON *result = pop();
    if (!result) result = cJSON_CreateNull();
    *out_result = result;

    while (s_sp > 0) {
        cJSON *leftover = pop();
        if (leftover) cJSON_Delete(leftover);
    }

    return 0;
}
