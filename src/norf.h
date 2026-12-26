#ifndef NORF_H
#define NORF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define NORF_VERSION "0.3.0"
#define NORF_MAX_ITEMS 16777216
#define NORF_MAX_FRAMES 512

typedef struct VM VM;
typedef struct Obj Obj;
typedef struct ObjString ObjString;
typedef struct ObjList ObjList;
typedef struct ObjMap ObjMap;
typedef struct ObjRange ObjRange;
typedef struct ObjFunction ObjFunction;
typedef struct ObjClosure ObjClosure;
typedef struct ObjUpvalue ObjUpvalue;
typedef struct ObjNative ObjNative;
typedef struct ObjIterator ObjIterator;

typedef struct Value Value;
typedef bool (*NativeFn)(VM *, Value, int, Value *, Value *);
// VAL_METHOD exists only in temporary call slots, never in user data.
typedef enum { VAL_NIL, VAL_BOOL, VAL_INT, VAL_FLOAT, VAL_OBJ, VAL_METHOD } ValueType;
struct Value {
    ValueType type;
    union { bool boolean; int64_t integer; double number; Obj *obj; NativeFn method; } as;
};

#define NIL_VAL        ((Value){.type = VAL_NIL})
#define BOOL_VAL(b)    ((Value){.type = VAL_BOOL, .as.boolean = (b)})
#define INT_VAL(i)     ((Value){.type = VAL_INT, .as.integer = (i)})
#define FLOAT_VAL(f)   ((Value){.type = VAL_FLOAT, .as.number = (f)})
#define OBJ_VAL(p)     ((Value){.type = VAL_OBJ, .as.obj = (Obj *)(p)})
#define IS_NIL(x)      ((x).type == VAL_NIL)
#define IS_BOOL(x)     ((x).type == VAL_BOOL)
#define IS_INT(x)      ((x).type == VAL_INT)
#define IS_FLOAT(x)    ((x).type == VAL_FLOAT)
#define IS_NUMBER(x)   (IS_INT(x) || IS_FLOAT(x))
#define IS_OBJ(x)      ((x).type == VAL_OBJ)
#define AS_BOOL(x)     ((x).as.boolean)
#define AS_INT(x)      ((x).as.integer)
#define AS_FLOAT(x)    ((x).as.number)
#define AS_NUMBER(x)   (IS_INT(x) ? (double)AS_INT(x) : AS_FLOAT(x))
#define AS_OBJ(x)      ((x).as.obj)
#define OBJ_IS(x,k)    (IS_OBJ(x) && AS_OBJ(x)->type == (k))
#define IS_STRING(x)   OBJ_IS(x,OBJ_STRING)
#define IS_LIST(x)     OBJ_IS(x,OBJ_LIST)
#define IS_MAP(x)      OBJ_IS(x,OBJ_MAP)
#define IS_RANGE(x)    OBJ_IS(x,OBJ_RANGE)
#define AS_STRING(x)   ((ObjString *)AS_OBJ(x))
#define AS_LIST(x)     ((ObjList *)AS_OBJ(x))
#define AS_MAP(x)      ((ObjMap *)AS_OBJ(x))
#define AS_RANGE(x)    ((ObjRange *)AS_OBJ(x))

typedef enum {
    OP_CONSTANT, OP_NIL, OP_TRUE, OP_FALSE, OP_POP, OP_DUP, OP_DUP2,
    OP_GET_LOCAL, OP_SET_LOCAL, OP_GET_GLOBAL, OP_DEFINE_GLOBAL, OP_SET_GLOBAL,
    OP_GET_UPVALUE, OP_SET_UPVALUE, OP_CLOSE_UPVALUE, OP_GET_INDEX, OP_SET_INDEX,
    OP_GET_PROPERTY, OP_SET_PROPERTY, OP_SLICE, OP_LIST, OP_MAP, OP_ADD,
    OP_SUBTRACT, OP_MULTIPLY, OP_DIVIDE, OP_MODULO, OP_POWER, OP_NEGATE, OP_NOT,
    OP_EQUAL, OP_NOT_EQUAL, OP_GREATER, OP_GREATER_EQUAL, OP_LESS, OP_LESS_EQUAL,
    OP_IN, OP_JUMP, OP_JUMP_IF_FALSE, OP_JUMP_IF_TRUE, OP_LOOP, OP_CALL,
    OP_ADD_LOCAL, OP_ADD_CONSTANT, OP_TEST_LT_LOCAL, OP_TEST_LT_CONSTANT, OP_GET_METHOD,
    OP_GLOBAL_SLOT, OP_DEFAULT, OP_STRINGIFY, OP_INTERPOLATE,
    OP_CLOSURE, OP_RETURN, OP_ITER, OP_NEXT, OP_IMPORT, OP_ECHO, OP_THROW
} OpCode;

// Entries are linked innermost first and consulted only on failure.
typedef struct ExceptionHandler {
    int begin, end, target, locals;
    struct ExceptionHandler *next;
} ExceptionHandler;

typedef struct { int offset, line; } LineRun;
typedef struct {
    ExceptionHandler *handlers;
    int count, capacity;
    uint8_t *code;
    LineRun *lines;
    int line_count, line_capacity;
    int constant_count, constant_capacity;
    Value *constants;
} Chunk;

typedef enum {
    OBJ_STRING, OBJ_LIST, OBJ_MAP, OBJ_RANGE, OBJ_FUNCTION, OBJ_CLOSURE,
    OBJ_UPVALUE, OBJ_NATIVE, OBJ_ITERATOR
} ObjType;
struct Obj {
    ObjType type;
    bool marked;
    Obj *next;
    VM *owner;
    size_t size;
};
struct ObjString {
    Obj obj;
    size_t length, count;
    uint32_t hash;
    char chars[];
};
struct ObjList {
    Obj obj;
    Value *items;
    size_t count, capacity;
};
typedef struct { Value key, value; } Entry;
struct ObjMap {
    Obj obj;
    Entry *entries;
    size_t count, capacity;
    uint32_t *slots;
    bool module;
    bool may_have_strings; // A conservative guard for method lookup.
};
struct ObjRange {
    Obj obj;
    int64_t start, stop, step;
    size_t count;
};
struct ObjFunction {
    Obj obj;
    ObjString *name, *path;
    int arity, required, upvalue_count;
    Chunk chunk;
};
struct ObjClosure {
    Obj obj;
    ObjFunction *function;
    ObjMap *globals;
    ObjUpvalue **upvalues;
};
struct ObjUpvalue {
    Obj obj;
    ObjUpvalue *next_open;
    size_t slot;
    Value closed;
};
struct ObjNative {
    Obj obj;
    ObjString *name;
    NativeFn fn;
    Value receiver;
};
struct ObjIterator {
    Obj obj;
    Value iterable;
    size_t position;
    size_t index;
};
typedef struct {
    ObjClosure *closure;
    uint8_t *ip;
    size_t base;
    ObjString *import_path;
} CallFrame;
struct VM {
    struct HttpState *http;
    struct Server *server;
    Obj *objects;
    // Weak string caches are discarded before sweeping.
    ObjString *characters[256];
    ObjString *last_string;
    size_t last_index, last_offset;
    size_t allocated, next_gc;
    ObjMap *globals, *builtins, *modules;
    ObjUpvalue *open;
    Value *stack;
    size_t top, capacity;
    CallFrame frames[NORF_MAX_FRAMES];
    int frame_count;
    int argc;
    char **argv;
    uint64_t rng;
    bool repl;
    bool prelude_loaded;
    char error[2048];
};

static inline bool int_add(int64_t a, int64_t b, int64_t *result) {
#if defined(__GNUC__) || defined(__clang__)
    return !__builtin_add_overflow(a, b, result);
#else
    if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b)) return false;
    *result = a + b;
    return true;
#endif
}

bool format_source(const char *src, size_t size);
bool run_packages(VM *vm);
void http_shutdown(VM *vm);
void server_shutdown(VM *vm);
int norf_main(int argc, char **argv);
FILE *norf_fopen(const char *path, const char *mode);
char *norf_realpath(const char *path);
bool norf_exists(const char *path);
void *xrealloc(void *ptr, size_t bytes);
size_t utf8_decode(const char *s, size_t available, uint32_t *cp);
size_t utf8_encode(uint32_t cp, char *out);
bool utf8_valid(const char *s, size_t length);
size_t string_offset(ObjString *s, size_t index);
bool string_is(ObjString *s, const char *literal);

void chunk_write(Chunk *chunk, uint8_t byte, int line);
int chunk_line(const Chunk *chunk, int offset);
int chunk_constant(Chunk *chunk, Value value);
ObjFunction *compile(VM *vm, const char *source, const char *path);
ObjFunction *function_new(VM *vm, ObjString *name, ObjString *path);
ObjString *string_alloc(VM *vm, size_t length, size_t count);
ObjString *string_copy(VM *vm, const char *chars, size_t length);
ObjString *string_cstr(VM *vm, const char *chars);
ObjList *list_new(VM *vm);
ObjList *list_sized(VM *vm, size_t count);
void list_push(ObjList *list, Value value);
ObjMap *map_new(VM *vm);
uint32_t map_index(ObjMap *map, Value key);
bool map_get(ObjMap *map, Value key, Value *out);
bool map_update(ObjMap *map, Value key, Value value);
bool map_set(ObjMap *map, Value key, Value value);
bool map_delete(ObjMap *map, Value key);
void map_clear(ObjMap *map);
bool value_key(Value key);
static inline Value range_at(ObjRange *r, size_t i) {
    uint64_t bits = (uint64_t)r->start + i * (uint64_t)r->step;
    return INT_VAL(bits <= INT64_MAX ? (int64_t)bits : -1 - (int64_t)~bits);
}

ObjRange *range_new(VM *vm, int64_t start, int64_t stop, int64_t step);
bool is_iterable(Value value);
bool iter_next(VM *vm, Value iterable, size_t *position, Value *item);
ObjList *collect_iterable(VM *vm, Value value);
bool values_equal(Value a, Value b);
bool value_compare(Value a, Value b, int *out);
const char *value_type(Value value);
bool is_truthy(Value value);
bool binary_op(VM *vm, OpCode op, Value a, Value b, Value *out);
bool get_index(VM *vm, Value v, Value key, Value *out);
bool set_index(VM *vm, Value v, Value key, Value value);
bool get_slice(VM *vm, Value v, Value start, Value end, Value *out);
ObjString *value_string(VM *vm, Value value, bool repr);

void stdlib_init(VM *vm);
bool stdlib_import(VM *vm, ObjString *name, Value *out);
NativeFn stdlib_method(Value receiver, ObjString *name);
void define_native(VM *vm, ObjMap *map, const char *name, NativeFn fn);
void *obj_new(VM *vm, size_t size, ObjType type);
void obj_grow(Obj *object, size_t bytes);
void gc_collect(VM *vm);
void vm_init(VM *vm, int argc, char **argv);
void vm_free(VM *vm);
bool vm_error(VM *vm, const char *format, ...);
bool vm_run(VM *vm, const char *src, size_t len, const char *path, bool check);
char *read_source(VM *vm, FILE *stream, const char *path, size_t *length);
#endif
