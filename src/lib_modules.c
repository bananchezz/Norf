#include "lib.h"

#include <errno.h>
#include <math.h>
#include <time.h>

static const double pi = 3.14159265358979323846;

static bool math_result(VM *vm, const char *name, double n, Value *out) {
    if (!isfinite(n)) return vm_error(vm, "math.%s: domain or range error", name);
    *out = FLOAT_VAL(n);
    return true;
}

#define MATH1(name, expression) \
    static NATIVE(m_##name) { \
        CHECK_ARGS("math." #name, 1, 1); \
        if (!IS_NUMBER(args[0])) return vm_error(vm, "math." #name " expects a number"); \
        double x = AS_NUMBER(args[0]); \
        return math_result(vm, #name, expression, out); \
    }

#define MATH2(name) \
    static NATIVE(m_##name) { \
        CHECK_ARGS("math." #name, 2, 2); \
        if (!IS_NUMBER(args[0]) || !IS_NUMBER(args[1])) \
            return vm_error(vm, "math." #name " expects two numbers"); \
        return math_result(vm, #name, name(AS_NUMBER(args[0]), AS_NUMBER(args[1])), out); \
    }

MATH1(sqrt, sqrt(x))
MATH1(sin, sin(x))
MATH1(cos, cos(x))
MATH1(tan, tan(x))
MATH1(asin, asin(x))
MATH1(acos, acos(x))
MATH1(atan, atan(x))
MATH1(exp, exp(x))
MATH1(log10, log10(x))
MATH1(degrees, x * (180 / pi))
MATH1(radians, x * (pi / 180))
MATH2(atan2)
MATH2(pow)
MATH2(hypot)

static NATIVE(m_log) {
    CHECK_ARGS("math.log", 1, 2);
    if (!IS_NUMBER(args[0]) || (argc > 1 && !IS_NUMBER(args[1])))
        return vm_error(vm, "math.log expects numbers");
    double result = log(AS_NUMBER(args[0]));
    if (argc > 1) {
        double base = AS_NUMBER(args[1]);
        if (base <= 0 || base == 1) return vm_error(vm, "math.log: invalid base");
        result /= log(base);
    }
    return math_result(vm, "log", result, out);
}

static bool integral(VM *vm, Value v, Value *out, bool up) {
    if (IS_INT(v)) {
        *out = v;
        return true;
    }
    if (!IS_FLOAT(v)) return vm_error(vm, "math.%s expects a number", up ? "ceil" : "floor");
    double n = up ? ceil(AS_FLOAT(v)) : floor(AS_FLOAT(v));
    if (!(n >= -0x1p63 && n < 0x1p63)) return vm_error(vm, "integer out of range");
    *out = INT_VAL((int64_t)n);
    return true;
}

static NATIVE(m_ceil) {
    CHECK_ARGS("math.ceil", 1, 1);
    return integral(vm, args[0], out, true);
}

static NATIVE(m_floor) {
    CHECK_ARGS("math.floor", 1, 1);
    return integral(vm, args[0], out, false);
}

static NATIVE(t_now) {
    CHECK_ARGS("time.now", 0, 0);
#ifdef TIME_UTC
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) == TIME_UTC) {
        *out = FLOAT_VAL((double)ts.tv_sec + (double)ts.tv_nsec / 1e9);
        return true;
    }
#endif
    time_t now = time(NULL);
    if (now == (time_t)-1) return vm_error(vm, "time.now: clock unavailable");
    *out = FLOAT_VAL((double)now);
    return true;
}

static NATIVE(t_clock) {
    CHECK_ARGS("time.clock", 0, 0);
    clock_t ticks = clock();
    if (ticks == (clock_t)-1) return vm_error(vm, "time.clock: clock unavailable");
    *out = FLOAT_VAL((double)ticks / (double)CLOCKS_PER_SEC);
    return true;
}

/* SplitMix64 for deterministic simulations. The state belongs to this VM. */
static uint64_t next_random(VM *vm) {
    uint64_t n = (vm->rng += UINT64_C(0x9e3779b97f4a7c15));
    n = (n ^ (n >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    n = (n ^ (n >> 27)) * UINT64_C(0x94d049bb133111eb);
    return n ^ (n >> 31);
}

/* Rejection sampling avoids modulo bias. A zero span means 2^64. */
static uint64_t bounded(VM *vm, uint64_t span) {
    if (!span) return next_random(vm);
    uint64_t threshold = (0 - span) % span;
    uint64_t n;
    do { n = next_random(vm); } while (n < threshold);
    return n % span;
}

static NATIVE(r_seed) {
    CHECK_ARGS("random.seed", 1, 1);
    if (!IS_INT(args[0])) return vm_error(vm, "random.seed expects an integer");
    vm->rng = (uint64_t)AS_INT(args[0]);
    *out = NIL_VAL;
    return true;
}

static NATIVE(r_random) {
    CHECK_ARGS("random.random", 0, 0);
    *out = FLOAT_VAL((double)(next_random(vm) >> 11) * 0x1p-53);
    return true;
}

static NATIVE(r_randint) {
    CHECK_ARGS("random.randint", 2, 2);
    if (!IS_INT(args[0]) || !IS_INT(args[1]) || AS_INT(args[0]) > AS_INT(args[1]))
        return vm_error(vm, "random.randint expects integer bounds (lower <= upper)");
    uint64_t lo = (uint64_t)AS_INT(args[0]), hi = (uint64_t)AS_INT(args[1]);
    uint64_t n = lo + bounded(vm, hi - lo + 1);
    *out = INT_VAL(n <= INT64_MAX ? (int64_t)n : -1 - (int64_t)~n);
    return true;
}

static NATIVE(r_choice) {
    CHECK_ARGS("random.choice", 1, 1);
    Value v = args[0];
    if (!is_iterable(v) || !is_truthy(v)) return vm_error(vm, "random.choice expects a nonempty iterable");
    size_t pos = (size_t)bounded(vm, iterable_length(v));
    if (IS_STRING(v)) pos = string_offset(AS_STRING(v), pos);
    return iter_next(vm, v, &pos, out);
}

static NATIVE(r_shuffle) {
    CHECK_ARGS("random.shuffle", 1, 1);
    if (!IS_LIST(args[0])) return vm_error(vm, "random.shuffle expects a list");
    ObjList *list = AS_LIST(args[0]);
    for (size_t i = list->count; i > 1; i--) {
        size_t j = (size_t)bounded(vm, i);
        Value tmp = list->items[i - 1];
        list->items[i - 1] = list->items[j];
        list->items[j] = tmp;
    }
    *out = NIL_VAL;
    return true;
}

static bool cstring(Value v) {
    return IS_STRING(v) && !memchr(AS_STRING(v)->chars, 0, AS_STRING(v)->length);
}

static NATIVE(os_getenv) {
    CHECK_ARGS("os.getenv", 1, 2);
    if (!cstring(args[0]) || !AS_STRING(args[0])->length || strchr(AS_STRING(args[0])->chars, '='))
        return vm_error(vm, "os.getenv expects a valid environment variable name");
    const char *s = getenv(AS_STRING(args[0])->chars);
    if (!s) *out = argc == 2 ? args[1] : NIL_VAL;
    else if (!utf8_valid(s, strlen(s))) return vm_error(vm, "os.getenv: invalid UTF-8");
    else *out = OBJ_VAL(string_cstr(vm, s));
    return true;
}

static NATIVE(t_iso) {
    CHECK_ARGS("time.iso", 0, 1);
    double seconds = argc && IS_NUMBER(args[0]) ? AS_NUMBER(args[0]) :
                     argc ? -1.0 : (double)time(NULL);
    if (!isfinite(seconds) || seconds<0 || seconds>=32535216000.0)
        return vm_error(vm, "time.iso: expected Unix seconds between 1970 and 3000");
    time_t ts = (time_t)seconds;
    struct tm *tm = gmtime(&ts);
    char text[32];
    if (!tm || !strftime(text,sizeof text,"%Y-%m-%dT%H:%M:%SZ",tm))
        return vm_error(vm, "time.iso: invalid date");
    *out = OBJ_VAL(string_cstr(vm,text));
    return true;
}

static NATIVE(t_parse) {
    CHECK_ARGS("time.parse",1,1);
    const char *s = cstring(args[0]) ? AS_STRING(args[0])->chars : "";
    const char *fmt = "0000-00-00T00:00:00Z";
    if (strlen(s)!=20) return vm_error(vm,"time.parse: expected YYYY-MM-DDTHH:MM:SSZ");
    for (int i=0;i<20;i++) {
        if (fmt[i]=='0' ? s[i]<'0' || s[i]>'9' : s[i]!=fmt[i])
            return vm_error(vm,"time.parse: expected YYYY-MM-DDTHH:MM:SSZ");
    }
    int year=atoi(s), month=atoi(s+5), day=atoi(s+8), h=atoi(s+11), m=atoi(s+14), sec=atoi(s+17);
    bool leap = !(year%4) && (year%100 || !(year%400));
    int days[] = {31,28+leap,31,30,31,30,31,31,30,31,30,31};
    if (year<1970 || year>3000 || month<1 || month>12 || day<1 || day>days[month-1] || h>23 || m>59 || sec>59)
        return vm_error(vm,"time.parse: invalid UTC date");
    int y=year-1;
    int64_t total=(year-1970)*365 + y/4 - y/100 + y/400 - (1969/4 - 1969/100 + 1969/400);
    for (int i=1;i<month;i++) total+=days[i-1];
    *out=INT_VAL((total+day-1)*86400+h*3600+m*60+sec);
    return true;
}

static NATIVE(io_exists) {
    CHECK_ARGS("io.exists", 1, 1);
    if (!cstring(args[0])) return vm_error(vm, "io.exists expects a valid path");
    const char *path = AS_STRING(args[0])->chars;
    *out = BOOL_VAL(norf_exists(path));
    return true;
}

static NATIVE(io_read) {
    CHECK_ARGS("io.read", 1, 1);
    if (!cstring(args[0])) return vm_error(vm, "io.read expects a valid path");
    const char *path = AS_STRING(args[0])->chars;
    FILE *f = norf_fopen(path, "rb");
    if (!f) return vm_error(vm, "io.read: %s: %s", path, strerror(errno));
    size_t len;
    char *data = read_source(vm, f, path, &len);
    fclose(f);
    if (!data) return false;
    bool ok = utf8_valid(data, len);
    if (ok) *out = OBJ_VAL(string_copy(vm, data, len));
    free(data);
    return ok || vm_error(vm, "io.read: %s: invalid UTF-8", path);
}

static bool write_text(VM *vm, Value *args, Value *out, bool append) {
    const char *name = append ? "io.append" : "io.write";
    if (!cstring(args[0]) || !IS_STRING(args[1]))
        return vm_error(vm, "%s expects a path and a string", name);
    const char *path = AS_STRING(args[0])->chars;
    ObjString *s = AS_STRING(args[1]);
    FILE *f = norf_fopen(path, append ? "ab" : "wb");
    if (!f) return vm_error(vm, "%s: %s: %s", name, path, strerror(errno));
    size_t written = fwrite(s->chars, 1, s->length, f);
    int status = fclose(f);
    if (written != s->length || status != 0) return vm_error(vm, "%s: failed writing %s", name, path);
    *out = NIL_VAL;
    return true;
}

static NATIVE(io_write) {
    CHECK_ARGS("io.write", 2, 2);
    return write_text(vm, args, out, false);
}

static NATIVE(io_append) {
    CHECK_ARGS("io.append", 2, 2);
    return write_text(vm, args, out, true);
}

static const Binding math_functions[] = {
    {"abs", lib_abs}, {"round", lib_round}, {"min", lib_min}, {"max", lib_max},
    {"sqrt", m_sqrt}, {"pow", m_pow}, {"sin", m_sin}, {"cos", m_cos}, {"tan", m_tan},
    {"asin", m_asin}, {"acos", m_acos}, {"atan", m_atan}, {"atan2", m_atan2},
    {"exp", m_exp}, {"log", m_log}, {"log10", m_log10}, {"ceil", m_ceil},
    {"floor", m_floor}, {"hypot", m_hypot}, {"degrees", m_degrees}, {"radians", m_radians},
    {NULL, NULL}
};

static const Binding random_functions[] = {
    {"seed", r_seed}, {"random", r_random}, {"randint", r_randint},
    {"choice", r_choice}, {"shuffle", r_shuffle}, {NULL, NULL}
};

static const Binding os_functions[] = {{"getenv", os_getenv}, {NULL, NULL}};
static const Binding io_functions[] = {
    {"list", io_list}, {"mkdir", io_mkdir}, {"read", io_read}, {"write", io_write}, {"append", io_append}, {"exists", io_exists}, {NULL, NULL}
};
static const Binding time_functions[] = {{"iso", t_iso}, {"parse", t_parse}, {"now", t_now}, {"clock", t_clock}, {NULL, NULL}};
static const Binding json_functions[] = {{"loads", json_loads}, {"dumps", json_dumps}, {NULL, NULL}};

bool stdlib_import(VM *vm, ObjString *name, Value *out) {
    const Binding *functions;
    if (string_is(name, "math")) functions = math_functions;
    else if (string_is(name, "strings")) functions = string_methods;
    else if (string_is(name, "time")) functions = time_functions;
    else if (string_is(name, "random")) functions = random_functions;
    else if (string_is(name, "json")) functions = json_functions;
    else if (string_is(name, "os")) functions = os_functions;
    else if (string_is(name, "path")) functions = path_functions;
    else if (string_is(name, "regex")) functions = regex_functions;
    else if (string_is(name, "sqlite")) functions = sqlite_functions;
    else if (string_is(name, "io")) functions = io_functions;
    else if (string_is(name, "http")) functions = http_functions;
    else if (string_is(name, "server")) functions = server_functions;
    else return false;

    ObjMap *module = map_new(vm);
    module->module = true;
    bind_all(vm, module, functions);
    if (functions == math_functions) {
        map_set(module, OBJ_VAL(string_cstr(vm, "pi")), FLOAT_VAL(pi));
        map_set(module, OBJ_VAL(string_cstr(vm, "tau")), FLOAT_VAL(2 * pi));
        map_set(module, OBJ_VAL(string_cstr(vm, "e")), FLOAT_VAL(exp(1)));
    } else if (functions == os_functions) {
        ObjList *args = list_new(vm);
        for (int i = 0; i < vm->argc; i++) {
            const char *s = vm->argv[i];
            if (!utf8_valid(s, strlen(s))) return vm_error(vm, "os.args: invalid UTF-8");
            list_push(args, OBJ_VAL(string_cstr(vm, s)));
        }
        map_set(module, OBJ_VAL(string_cstr(vm, "args")), OBJ_VAL(args));
    }
    *out = OBJ_VAL(module);
    return true;
}
