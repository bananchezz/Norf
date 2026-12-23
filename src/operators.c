#include "norf.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static bool multiply(int64_t a, int64_t b, int64_t *out) {
    if (a > 0) {
        if (b > INT64_MAX / a || b < INT64_MIN / a) return false;
    } else if (a < 0) {
        if ((b > 0 && a < INT64_MIN / b) || (b < 0 && a < INT64_MAX / b)) return false;
    }
    *out = a * b;
    return true;
}

static bool integers(VM *vm, OpCode op, int64_t a, int64_t b, Value *out) {
    int64_t r = 0;
    switch (op) {
    case OP_ADD:
        if (!int_add(a, b, &r)) goto overflow;
        break;
    case OP_SUBTRACT:
        if ((b < 0 && a > INT64_MAX + b) || (b > 0 && a < INT64_MIN + b)) goto overflow;
        r = a - b;
        break;
    case OP_MULTIPLY:
        if (!multiply(a, b, &r)) goto overflow;
        break;
    case OP_MODULO:
        if (!b) return vm_error(vm, "modulo by zero");
        r = b == -1 ? 0 : a % b;
        if (r && (r < 0) != (b < 0)) r += b;
        break;
    case OP_POWER:
        r = 1;
        while (b > 0) {
            if ((b & 1) && !multiply(r, a, &r)) goto overflow;
            b >>= 1;
            if (b && !multiply(a, a, &a)) goto overflow;
        }
        break;
    default: return vm_error(vm, "invalid integer operation");
    }
    *out = INT_VAL(r);
    return true;
overflow:
    return vm_error(vm, "integer overflow");
}

static bool contains(VM *vm, Value container, Value item, Value *out) {
    bool found = false;
    if (IS_MAP(container) && !AS_MAP(container)->module) {
        if (!value_key(item)) return vm_error(vm, "invalid dict key");
        found = map_get(AS_MAP(container), item, NULL);
    } else if (IS_LIST(container)) {
        ObjList *l = AS_LIST(container);
        for (size_t i = 0; i < l->count; i++)
            if (values_equal(l->items[i], item)) { found = true; break; }
    } else if (IS_STRING(container)) {
        if (!IS_STRING(item)) return vm_error(vm, "string membership expects a string");
        ObjString *s = AS_STRING(container), *key = AS_STRING(item);
        for (size_t i = 0; i + key->length <= s->length; i++) {
            if (!memcmp(s->chars + i, key->chars, key->length)) { found = true; break; }
        }
    } else if (IS_RANGE(container)) {
        ObjRange *r = AS_RANGE(container);
        if (IS_FLOAT(item)) {
            double x = AS_FLOAT(item);
            if (x >= -0x1p63 && x < 0x1p63 && x == (double)(int64_t)x)
                item = INT_VAL((int64_t)x);
        }
        if (IS_INT(item)) {
            int64_t n = AS_INT(item);
            if (r->step > 0)
                found = r->start <= n && n < r->stop &&
                        ((uint64_t)n - (uint64_t)r->start) % (uint64_t)r->step == 0;
            else
                found = r->start >= n && n > r->stop &&
                        ((uint64_t)r->start - (uint64_t)n) % (0 - (uint64_t)r->step) == 0;
        }
    } else return vm_error(vm, "%s is not iterable", value_type(container));
    *out = BOOL_VAL(found);
    return true;
}

static bool repeat(VM *vm, Value v, int64_t n, Value *out) {
    size_t len = IS_LIST(v) ? AS_LIST(v)->count : AS_STRING(v)->length;
    if (n < 0 || !len) n = 0;
    if (len && (uint64_t)n > NORF_MAX_ITEMS / len) return vm_error(vm, "result too long");
    if (IS_LIST(v)) {
        ObjList *l = list_sized(vm, (size_t)n * len);
        for (size_t i = 0; i < l->count; i += len)
            memcpy(l->items + i, AS_LIST(v)->items, len * sizeof(Value));
        *out = OBJ_VAL(l);
    } else {
        size_t size = (size_t)n * len;
        ObjString *base = AS_STRING(v);
        ObjString *s = string_alloc(vm, size, base->count * (size_t)n);
        if (size) memcpy(s->chars, base->chars, len);
        // Double the filled prefix, avoiding millions of tiny memcpy calls.
        for (size_t i = len; i < size; i *= 2)
            memcpy(s->chars + i, s->chars, i < size - i ? i : size - i);
        *out = OBJ_VAL(s);
    }
    return true;
}

bool binary_op(VM *vm, OpCode op, Value a, Value b, Value *out) {
    if (op == OP_EQUAL || op == OP_NOT_EQUAL) {
        *out = BOOL_VAL(values_equal(a, b) == (op == OP_EQUAL));
        return true;
    }
    if (op == OP_IN) return contains(vm, b, a, out);
    if (op >= OP_GREATER && op <= OP_LESS_EQUAL) {
        int cmp;
        if (!value_compare(a, b, &cmp))
            return vm_error(vm, "cannot compare %s and %s", value_type(a), value_type(b));
        *out = BOOL_VAL(op == OP_GREATER ? cmp > 0 : op == OP_GREATER_EQUAL ? cmp >= 0 :
                        op == OP_LESS ? cmp < 0 : cmp <= 0);
        return true;
    }
    if (op == OP_ADD && IS_LIST(a) && IS_LIST(b)) {
        ObjList *x = AS_LIST(a), *y = AS_LIST(b);
        if (x->count + y->count > NORF_MAX_ITEMS) return vm_error(vm, "list is too long");
        ObjList *l = list_sized(vm, x->count + y->count);
        if (x->count) memcpy(l->items, x->items, x->count * sizeof(Value));
        if (y->count) memcpy(l->items + x->count, y->items, y->count * sizeof(Value));
        *out = OBJ_VAL(l);
        return true;
    }
    if (op == OP_ADD && IS_STRING(a) && IS_STRING(b)) {
        ObjString *x = AS_STRING(a), *y = AS_STRING(b);
        size_t n = x->length + y->length;
        if (n > NORF_MAX_ITEMS) return vm_error(vm, "string is too long");
        if (!x->length || !y->length) { *out = x->length ? a : b; return true; }
        ObjString *s = string_alloc(vm, n, x->count + y->count);
        memcpy(s->chars, x->chars, x->length);
        memcpy(s->chars + x->length, y->chars, y->length);
        *out = OBJ_VAL(s);
        return true;
    }
    if (op == OP_MULTIPLY) {
        if (IS_INT(a) && (IS_STRING(b) || IS_LIST(b))) return repeat(vm, b, AS_INT(a), out);
        if (IS_INT(b) && (IS_STRING(a) || IS_LIST(a))) return repeat(vm, a, AS_INT(b), out);
    }
    if (!IS_NUMBER(a) || !IS_NUMBER(b))
        return vm_error(vm, "unsupported operands: %s and %s", value_type(a), value_type(b));
    if (IS_INT(a) && IS_INT(b) && op != OP_DIVIDE && !(op == OP_POWER && AS_INT(b) < 0))
        return integers(vm, op, AS_INT(a), AS_INT(b), out);
    double x = AS_NUMBER(a), y = AS_NUMBER(b), r;
    switch (op) {
    case OP_ADD: r = x + y; break;
    case OP_SUBTRACT: r = x - y; break;
    case OP_MULTIPLY: r = x * y; break;
    case OP_DIVIDE:
        if (y == 0) return vm_error(vm, "division by zero");
        r = x / y;
        break;
    case OP_MODULO:
        if (y == 0) return vm_error(vm, "modulo by zero");
        r = fmod(x, y);
        if (r != 0.0 && (r < 0) != (y < 0)) r += y;
        break;
    case OP_POWER: r = pow(x, y); break;
    default: return vm_error(vm, "invalid numeric operation");
    }
    if (!isfinite(r)) return vm_error(vm, "numeric result out of range");
    *out = FLOAT_VAL(r);
    return true;
}

static bool index_of(VM *vm, Value key, size_t count, size_t *out) {
    if (!IS_INT(key)) return vm_error(vm, "index must be an integer");
    int64_t index = AS_INT(key);
    if (index < 0) index += (int64_t)count;
    if (index < 0 || (uint64_t)index >= count) return vm_error(vm, "index out of range");
    *out = (size_t)index;
    return true;
}

bool get_index(VM *vm, Value v, Value key, Value *out) {
    size_t i = 0;
    if (IS_LIST(v)) {
        if (!index_of(vm, key, AS_LIST(v)->count, &i)) return false;
        *out = AS_LIST(v)->items[i];
    } else if (IS_RANGE(v)) {
        if (!index_of(vm, key, AS_RANGE(v)->count, &i)) return false;
        *out = range_at(AS_RANGE(v), i);
    } else if (IS_STRING(v)) {
        ObjString *s = AS_STRING(v);
        if (!index_of(vm, key, s->count, &i)) return false;
        size_t pos = string_offset(s, i);
        return iter_next(vm, v, &pos, out);
    } else if (IS_MAP(v)) {
        if (!value_key(key)) return vm_error(vm, "invalid dict key");
        if (!map_get(AS_MAP(v), key, out))
            return vm_error(vm, "key not found: %s", value_string(vm, key, true)->chars);
    } else return vm_error(vm, "cannot index %s", value_type(v));
    return true;
}

bool set_index(VM *vm, Value v, Value key, Value value) {
    if (IS_MAP(v)) {
        if (AS_MAP(v)->module) return vm_error(vm, "module bindings are read-only");
        return map_set(AS_MAP(v), key, value) || vm_error(vm, "invalid dict key");
    }
    if (IS_LIST(v)) {
        size_t i = 0;
        if (!index_of(vm, key, AS_LIST(v)->count, &i)) return false;
        AS_LIST(v)->items[i] = value;
        return true;
    }
    return vm_error(vm, "cannot assign to index of %s", value_type(v));
}

static size_t bound(Value v, size_t length, size_t fallback) {
    if (IS_NIL(v)) return fallback;
    int64_t i = AS_INT(v);
    if (i < 0) i += (int64_t)length;
    return i < 0 ? 0 : (uint64_t)i > length ? length : (size_t)i;
}

bool get_slice(VM *vm, Value v, Value start, Value end, Value *out) {
    if (!IS_STRING(v) && !IS_LIST(v)) return vm_error(vm, "cannot slice %s", value_type(v));
    if ((!IS_NIL(start) && !IS_INT(start)) || (!IS_NIL(end) && !IS_INT(end)))
        return vm_error(vm, "slice bounds must be integers");
    size_t n = IS_LIST(v) ? AS_LIST(v)->count : AS_STRING(v)->count;
    size_t lo = bound(start, n, 0), hi = bound(end, n, n);
    if (lo > hi) lo = hi;
    if (IS_LIST(v)) {
        ObjList *l = list_sized(vm, hi - lo);
        if (l->count) memcpy(l->items, AS_LIST(v)->items + lo, l->count * sizeof(Value));
        *out = OBJ_VAL(l);
    } else {
        ObjString *s = AS_STRING(v);
        size_t from = string_offset(s, lo), to = string_offset(s, hi);
        *out = OBJ_VAL(string_copy(vm, s->chars + from, to - from));
    }
    return true;
}
