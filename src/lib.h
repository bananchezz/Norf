#ifndef NORF_LIB_H
#define NORF_LIB_H

#include "norf.h"
#include <stdlib.h>
#include <string.h>

/* Call after is_iterable. This is the number of logical elements,
   independent of the encoding used by iter_next for cursor positions. */
static inline size_t iterable_length(Value v) {
    if (IS_STRING(v)) return AS_STRING(v)->count;
    if (IS_LIST(v)) return AS_LIST(v)->count;
    if (IS_MAP(v)) return AS_MAP(v)->count;
    return AS_RANGE(v)->count;
}

/* Native calls hold GC until return. Scratch buffers use ordinary heap
   memory so large intermediate results can be released immediately. */
typedef struct {
    char *data;
    size_t len, capacity;
} Buffer;

static inline bool buffer_add(VM *vm, Buffer *buf, const char *s, size_t n) {
    if (n > NORF_MAX_ITEMS - buf->len)
        return vm_error(vm, "string exceeds size limit (%d bytes)", (int)NORF_MAX_ITEMS);
    if (buf->len + n > buf->capacity) {
        size_t cap = buf->capacity ? buf->capacity : 64;
        while (cap < buf->len + n) cap *= 2;
        buf->data = xrealloc(buf->data, cap);
        buf->capacity = cap;
    }
    if (n) memcpy(buf->data + buf->len, s, n);
    buf->len += n;
    return true;
}

static inline bool buffer_finish(VM *vm, Buffer *buf, Value *out) {
    *out = OBJ_VAL(string_copy(vm, buf->len ? buf->data : "", buf->len));
    free(buf->data);
    return true;
}

#define NATIVE(name) bool name(VM *vm, Value self, int argc, Value *args, Value *out)
#define CHECK_ARGS(name, lo, hi) do { \
    (void)self; (void)args; \
    if (argc < (lo) || argc > (hi)) { \
        if ((lo) == (hi)) \
            return vm_error(vm, "%s expects %d arguments, got %d", name, lo, argc); \
        return vm_error(vm, "%s expects %d to %d arguments, got %d", name, lo, hi, argc); \
    } \
} while (0)

typedef struct {
    const char *name;
    NativeFn fn;
} Binding;

void bind_all(VM *vm, ObjMap *map, const Binding *bindings);
void bind_collections(VM *vm, ObjMap *map);
extern const Binding string_methods[];
typedef struct {
    const char *method, *url, *body;
    ObjMap *headers;
    long timeout;
} HttpRequest;

bool http_submit(VM *vm, const HttpRequest *request, bool async, Value *out);
bool http_response(VM *vm, Buffer *headers, Buffer *body, Value *out);
NATIVE(http_timer);
NATIVE(http_ready);
NATIVE(http_poll);
NATIVE(http_await);
NATIVE(http_cancel);
extern const Binding server_functions[];
extern const Binding http_functions[];
extern const Binding path_functions[];
extern const Binding sqlite_functions[];
extern const Binding regex_functions[];
NATIVE(io_list);
NATIVE(io_mkdir);
NATIVE(lib_abs);
NATIVE(lib_round);
NATIVE(lib_min);
NATIVE(lib_max);
NATIVE(json_loads);
NATIVE(json_dumps);

#endif
