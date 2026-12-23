#include "lib.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <locale.h>
#include <math.h>
#include <time.h>

static NATIVE(n_print) {
    (void)self;
    for (int i = 0; i < argc; i++) {
        ObjString *s = value_string(vm, args[i], false);
        if (!s) return false;
        if ((i && putchar(' ') == EOF) || fwrite(s->chars, 1, s->length, stdout) != s->length)
            return vm_error(vm, "print: cannot write to stdout");
    }
    *out = NIL_VAL;
    return putchar('\n') != EOF || vm_error(vm, "print: cannot write to stdout");
}

static NATIVE(n_input) {
    CHECK_ARGS("input", 0, 1);
    if (argc) {
        ObjString *s = value_string(vm, args[0], false);
        if (!s) return false;
        if (fwrite(s->chars, 1, s->length, stdout) != s->length || fflush(stdout) == EOF)
            return vm_error(vm, "input: cannot write prompt");
    }
    Buffer line = {0};
    int c;
    while ((c = getchar()) != EOF && c != '\n') {
        char ch = (char)c;
        if (!buffer_add(vm, &line, &ch, 1)) {
            free(line.data);
            return false;
        }
    }
    if (ferror(stdin)) {
        free(line.data);
        return vm_error(vm, "input: cannot read from stdin");
    }
    if (c == EOF && !line.len) {
        *out = NIL_VAL;
        return true;
    }
    if (line.len && line.data[line.len - 1] == '\r') line.len--;
    if (line.len && !utf8_valid(line.data, line.len)) {
        free(line.data);
        return vm_error(vm, "input: invalid UTF-8");
    }
    return buffer_finish(vm, &line, out);
}

static NATIVE(n_assert) {
    CHECK_ARGS("assert", 1, 2);
    *out = NIL_VAL;
    if (is_truthy(args[0])) return true;
    if (argc == 1) return vm_error(vm, "assertion failed");
    ObjString *msg = value_string(vm, args[1], false);
    return msg && vm_error(vm, "assertion failed: %s", msg->chars);
}

static NATIVE(n_type) {
    CHECK_ARGS("type", 1, 1);
    *out = OBJ_VAL(string_cstr(vm, value_type(args[0])));
    return true;
}

static NATIVE(n_len) {
    CHECK_ARGS("len", 1, 1);
    Value v = args[0];
    if (!is_iterable(v)) return vm_error(vm, "len: %s has no length", value_type(v));
    *out = INT_VAL((int64_t)iterable_length(v));
    return true;
}

static NATIVE(n_range) {
    CHECK_ARGS("range", 1, 3);
    for (int i = 0; i < argc; i++)
        if (!IS_INT(args[i])) return vm_error(vm, "range expects integer arguments");
    int64_t start = argc > 1 ? AS_INT(args[0]) : 0;
    int64_t stop = AS_INT(args[argc > 1 ? 1 : 0]);
    int64_t step = argc == 3 ? AS_INT(args[2]) : 1;
    if (!step) return vm_error(vm, "range step cannot be zero");
    ObjRange *range = range_new(vm, start, stop, step);
    if (!range) return vm_error(vm, "range is too long");
    *out = OBJ_VAL(range);
    return true;
}

static NATIVE(n_str) {
    CHECK_ARGS("str", 0, 1);
    ObjString *s = argc ? value_string(vm, args[0], false) : string_cstr(vm, "");
    if (!s) return false;
    *out = OBJ_VAL(s);
    return true;
}

static NATIVE(n_bool) {
    CHECK_ARGS("bool", 0, 1);
    *out = BOOL_VAL(argc && is_truthy(args[0]));
    return true;
}

static bool valid_end(ObjString *s, const char *end) {
    if (end == s->chars) return false;
    while (isspace((unsigned char)*end)) end++;
    return end == s->chars + s->length;
}

static bool to_integer(VM *vm, double n, Value *out) {
    if (!(n >= -0x1p63 && n < 0x1p63)) return vm_error(vm, "integer out of range");
    *out = INT_VAL((int64_t)n);
    return true;
}

static NATIVE(n_int) {
    CHECK_ARGS("int", 0, 1);
    if (!argc) *out = INT_VAL(0);
    else if (IS_INT(args[0])) *out = args[0];
    else if (IS_BOOL(args[0])) *out = INT_VAL(AS_BOOL(args[0]));
    else if (IS_FLOAT(args[0])) return to_integer(vm, AS_FLOAT(args[0]), out);
    else if (IS_STRING(args[0])) {
        ObjString *s = AS_STRING(args[0]);
        char *end;
        errno = 0;
        intmax_t n = strtoimax(s->chars, &end, 10);
        if (errno == ERANGE || n < INT64_MIN || n > INT64_MAX || !valid_end(s, end))
            return vm_error(vm, "int: invalid or out-of-range integer");
        *out = INT_VAL((int64_t)n);
    } else return vm_error(vm, "cannot convert %s to int", value_type(args[0]));
    return true;
}

static NATIVE(n_float) {
    CHECK_ARGS("float", 0, 1);
    if (!argc) *out = FLOAT_VAL(0);
    else if (IS_NUMBER(args[0])) *out = FLOAT_VAL(AS_NUMBER(args[0]));
    else if (IS_BOOL(args[0])) *out = FLOAT_VAL(AS_BOOL(args[0]) ? 1.0 : 0.0);
    else if (IS_STRING(args[0])) {
        ObjString *s = AS_STRING(args[0]);
        char *end;
        double n = strtod(s->chars, &end);
        if (!isfinite(n) || !valid_end(s, end))
            return vm_error(vm, "float: invalid or out-of-range number");
        *out = FLOAT_VAL(n);
    } else return vm_error(vm, "cannot convert %s to float", value_type(args[0]));
    return true;
}

static NATIVE(n_chr) {
    CHECK_ARGS("chr", 1, 1);
    char bytes[4];
    if (!IS_INT(args[0]) || AS_INT(args[0]) < 0 || AS_INT(args[0]) > 0x10ffff)
        return vm_error(vm, "chr expects a Unicode code point");
    size_t n = utf8_encode((uint32_t)AS_INT(args[0]), bytes);
    if (!n) return vm_error(vm, "chr: invalid Unicode code point");
    *out = OBJ_VAL(string_copy(vm, bytes, n));
    return true;
}

static NATIVE(n_ord) {
    CHECK_ARGS("ord", 1, 1);
    if (!IS_STRING(args[0]) || AS_STRING(args[0])->count != 1)
        return vm_error(vm, "ord expects one Unicode character");
    ObjString *s = AS_STRING(args[0]);
    uint32_t cp;
    if (!utf8_decode(s->chars, s->length, &cp)) return vm_error(vm, "ord: invalid UTF-8");
    *out = INT_VAL(cp);
    return true;
}

NATIVE(lib_abs) {
    CHECK_ARGS("abs", 1, 1);
    if (IS_INT(args[0])) {
        int64_t n = AS_INT(args[0]);
        if (n == INT64_MIN) return vm_error(vm, "abs: integer overflow");
        *out = INT_VAL(n >= 0 ? n : -n);
    } else if (IS_FLOAT(args[0])) *out = FLOAT_VAL(fabs(AS_FLOAT(args[0])));
    else return vm_error(vm, "abs expects a number");
    return true;
}

NATIVE(lib_round) {
    CHECK_ARGS("round", 1, 2);
    if (!IS_NUMBER(args[0]) || (argc == 2 && !IS_INT(args[1])))
        return vm_error(vm, "round expects a number and optional integer precision");
    int64_t places = argc == 2 ? AS_INT(args[1]) : 0;
    if (places > 308 || places < -308) return vm_error(vm, "round: precision must be -308..308");
    if (IS_INT(args[0]) && places >= 0) {
        *out = args[0];
        return true;
    }
    double n = AS_NUMBER(args[0]);
    if (argc == 1) return to_integer(vm, round(n), out);
    double factor = pow(10.0, fabs((double)places));
    if (places < 0) n = round(n / factor) * factor;
    else if (isfinite(n * factor)) n = round(n * factor) / factor;
    if (!isfinite(n)) return vm_error(vm, "round: result out of range");
    *out = FLOAT_VAL(n);
    return true;
}

void bind_all(VM *vm, ObjMap *map, const Binding *bindings) {
    for (const Binding *b = bindings; b->name; b++)
        define_native(vm, map, b->name, b->fn);
}

void stdlib_init(VM *vm) {
    static const Binding globals[] = {
        {"print", n_print}, {"println", n_print}, {"input", n_input},
        {"type", n_type}, {"assert", n_assert}, {"len", n_len}, {"range", n_range},
        {"int", n_int}, {"float", n_float}, {"str", n_str}, {"bool", n_bool},
        {"chr", n_chr}, {"ord", n_ord}, {"abs", lib_abs}, {"round", lib_round},
        {NULL, NULL}
    };
    setlocale(LC_CTYPE, "");
    vm->rng = (uint64_t)time(NULL) ^ (uint64_t)clock();
    bind_all(vm, vm->builtins, globals);
    bind_collections(vm, vm->builtins);
}
