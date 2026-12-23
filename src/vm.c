#include "norf.h"
#include "prelude.h"

#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

bool vm_error(VM *vm, const char *format, ...) {
    if (!vm->error[0]) {
        va_list args;
        va_start(args, format);
        vsnprintf(vm->error, sizeof vm->error, format, args);
        va_end(args);
    }
    return false;
}

void vm_init(VM *vm, int argc, char **argv) {
    *vm = (VM){.argc = argc, .argv = argv, .next_gc = 1024 * 1024};
    vm->globals = map_new(vm);
    vm->builtins = map_new(vm);
    vm->modules = map_new(vm);
    stdlib_init(vm);
}

static Value native(VM *vm, ObjString *name, NativeFn fn, Value receiver) {
    ObjNative *n = obj_new(vm, sizeof *n, OBJ_NATIVE);
    n->fn = fn;
    n->name = name;
    n->receiver = receiver;
    return OBJ_VAL(n);
}

void define_native(VM *vm, ObjMap *map, const char *name, NativeFn fn) {
    ObjString *key = string_cstr(vm, name);
    map_set(map, OBJ_VAL(key), native(vm, key, fn, NIL_VAL));
}

static bool property(VM *vm, Value v, ObjString *key, Value *out) {
    if (IS_MAP(v) && map_get(AS_MAP(v), OBJ_VAL(key), out)) return true;
    NativeFn fn = IS_MAP(v) && AS_MAP(v)->module ? NULL : stdlib_method(v, key);
    if (!fn) return vm_error(vm, "unknown property '%s' on %s", key->chars, value_type(v));
    *out = native(vm, key, fn, v);
    return true;
}

static inline void push(VM *vm, Value value) {
    if (vm->top == vm->capacity) {
        vm->capacity = vm->capacity ? vm->capacity * 2 : 256;
        vm->stack = xrealloc(vm->stack, vm->capacity * sizeof(Value));
    }
    vm->stack[vm->top++] = value;
}

static inline Value pop(VM *vm) { return vm->stack[--vm->top]; }
static inline Value peek(VM *vm, size_t depth) { return vm->stack[vm->top - depth - 1]; }

static ObjClosure *closure_new(VM *vm, ObjFunction *fn, ObjMap *globals) {
    ObjClosure *closure = obj_new(vm, sizeof *closure, OBJ_CLOSURE);
    closure->function = fn;
    closure->globals = globals;
    if (fn->upvalue_count) {
        size_t bytes = sizeof(ObjUpvalue *) * (size_t)fn->upvalue_count;
        closure->upvalues = xrealloc(NULL, bytes);
        obj_grow(&closure->obj, bytes);
    }
    return closure;
}

// Open captures are sorted by descending stack index. Indices survive stack
// growth, and closing an entire scope only touches its own captures.
static ObjUpvalue *capture(VM *vm, size_t slot) {
    ObjUpvalue **p = &vm->open;
    while (*p && (*p)->slot > slot) p = &(*p)->next_open;
    if (*p && (*p)->slot == slot) return *p;
    ObjUpvalue *u = obj_new(vm, sizeof *u, OBJ_UPVALUE);
    u->slot = slot;
    u->next_open = *p;
    *p = u;
    return u;
}

static void close_from(VM *vm, size_t first) {
    while (vm->open && vm->open->slot >= first) {
        ObjUpvalue *u = vm->open;
        u->closed = vm->stack[u->slot];
        u->slot = SIZE_MAX;
        vm->open = u->next_open;
        u->next_open = NULL;
    }
}

static bool call(VM *vm, int argc) {
    size_t base = vm->top - (size_t)argc - 1;
    Value callee = vm->stack[base];
    if (OBJ_IS(callee, OBJ_NATIVE)) {
        ObjNative *fn = (ObjNative *)AS_OBJ(callee);
        Value result = NIL_VAL;
        if (!fn->fn(vm, fn->receiver, argc, vm->stack + base + 1, &result)) return false;
        vm->top = base;
        push(vm, result);
        return !vm->error[0];
    }
    if (!OBJ_IS(callee, OBJ_CLOSURE)) return vm_error(vm, "cannot call %s", value_type(callee));
    ObjClosure *c = (ObjClosure *)AS_OBJ(callee);
    if (c->function->arity != argc)
        return vm_error(vm, "%s: expected %d arguments, got %d",
                        c->function->name->chars, c->function->arity, argc);
    if (vm->frame_count == NORF_MAX_FRAMES)
        return vm_error(vm, "stack overflow (maximum %d frames)", NORF_MAX_FRAMES);
    vm->frames[vm->frame_count++] = (CallFrame){
        .closure = c, .ip = c->function->chunk.code, .base = base
    };
    return true;
}

char *read_source(VM *vm, FILE *stream, const char *path, size_t *length) {
    size_t n = 0, cap = 4096;
    char *data = xrealloc(NULL, cap + 1);
    for (;;) {
        n += fread(data + n, 1, cap - n, stream);
        if (ferror(stream)) {
            vm_error(vm, "%s: read error", path);
            free(data);
            return NULL;
        }
        if (n < cap) break;
        if (cap == NORF_MAX_ITEMS) {
            if (fgetc(stream) != EOF || ferror(stream)) {
                vm_error(vm, "%s: file too large or unreadable", path);
                free(data);
                return NULL;
            }
            break;
        }
        cap *= 2;
        data = xrealloc(data, cap + 1);
    }
    data[n] = '\0';
    *length = n;
    return data;
}

static ObjFunction *compile_source(VM *vm, const char *src, size_t len, const char *path) {
    if (len > NORF_MAX_ITEMS || memchr(src, '\0', len) || !utf8_valid(src, len)) {
        vm_error(vm, "%s: expected UTF-8 source without NUL (max 16 MiB)", path);
        return NULL;
    }
    if (len >= 3 && !memcmp(src, "\xef\xbb\xbf", 3)) src += 3;
    return compile(vm, src, path);
}

static ObjString *resolve_path(VM *vm, const char *from, const char *file) {
    size_t prefix = 0;
    bool absolute = file[0] == '/';
#ifdef _WIN32
    absolute = absolute || file[0] == '\\' || (file[0] && file[1] == ':');
#endif
    if (!absolute) {
        for (size_t i = 0; from[i]; i++) {
            if (from[i] == '/') prefix = i + 1;
#ifdef _WIN32
            if (from[i] == '\\') prefix = i + 1;
#endif
        }
    }
    char *joined = xrealloc(NULL, prefix + strlen(file) + 1);
    memcpy(joined, from, prefix);
    strcpy(joined + prefix, file);
    char *full = norf_realpath(joined);
    ObjString *path = string_cstr(vm, full ? full : joined);
    free(joined);
    free(full);
    return path;
}

// Module initialization is a normal bytecode call. A nil cache entry denotes
// a module in progress, replaced with its namespace by OP_RETURN.
static bool import_module(VM *vm, ObjString *from, ObjString *name) {
    bool file = name->length > 5 && !strcmp(name->chars + name->length - 5, ".norf");
    ObjString *key = file ? resolve_path(vm, from->chars, name->chars) : name;
    Value module;
    if (map_get(vm->modules, OBJ_VAL(key), &module)) {
        if (IS_NIL(module)) return vm_error(vm, "circular import of '%s'", key->chars);
        push(vm, module);
        return true;
    }
    if (!file) {
        if (!stdlib_import(vm, name, &module)) return vm_error(vm, "unknown module '%s'", name->chars);
        map_set(vm->modules, OBJ_VAL(key), module);
        push(vm, module);
        return true;
    }
    FILE *stream = norf_fopen(key->chars, "rb");
    if (!stream) return vm_error(vm, "cannot import '%s': %s", key->chars, strerror(errno));
    size_t n;
    char *src = read_source(vm, stream, key->chars, &n);
    fclose(stream);
    if (!src) return false;
    ObjFunction *fn = compile_source(vm, src, n, key->chars);
    free(src);
    if (!fn) return false;
    ObjMap *globals = map_new(vm);
    globals->module = true;
    push(vm, OBJ_VAL(closure_new(vm, fn, globals)));
    if (!call(vm, 0)) return false;
    vm->frames[vm->frame_count - 1].import_path = key;
    map_set(vm->modules, OBJ_VAL(key), NIL_VAL);
    return true;
}

static inline uint16_t word(CallFrame *f) {
    uint16_t n = (uint16_t)((f->ip[0] << 8) | f->ip[1]);
    f->ip += 2;
    return n;
}

static inline Value constant(CallFrame *f) {
    return f->closure->function->chunk.constants[word(f)];
}

static bool execute(VM *vm) {
    while (vm->frame_count) {
        if (vm->error[0]) return false;
        if (vm->allocated > vm->next_gc) gc_collect(vm);
        CallFrame *f = &vm->frames[vm->frame_count - 1];
        ObjMap *globals = f->closure->globals;
        OpCode op = (OpCode)*f->ip++;
        Value a, b, result;
        switch (op) {
        case OP_CONSTANT: push(vm, constant(f)); break;
        case OP_NIL: push(vm, NIL_VAL); break;
        case OP_TRUE: push(vm, BOOL_VAL(true)); break;
        case OP_FALSE: push(vm, BOOL_VAL(false)); break;
        case OP_POP: pop(vm); break;
        case OP_DUP: push(vm, peek(vm, 0)); break;
        case OP_DUP2:
            push(vm, peek(vm, 1));
            push(vm, peek(vm, 1));
            break;
        case OP_GET_LOCAL: push(vm, vm->stack[f->base + word(f)]); break;
        case OP_SET_LOCAL: vm->stack[f->base + word(f)] = peek(vm, 0); break;
        case OP_GET_GLOBAL:
            a = constant(f);
            if (!map_get(globals, a, &result) && !map_get(vm->builtins, a, &result))
                return vm_error(vm, "undefined variable '%s'", AS_STRING(a)->chars);
            push(vm, result);
            break;
        case OP_DEFINE_GLOBAL: map_set(globals, constant(f), pop(vm)); break;
        case OP_SET_GLOBAL:
            a = constant(f);
            if (!map_get(globals, a, NULL))
                return vm_error(vm, "undefined variable '%s'", AS_STRING(a)->chars);
            map_set(globals, a, peek(vm, 0));
            break;
        case OP_GET_UPVALUE: case OP_SET_UPVALUE: {
            ObjUpvalue *u = f->closure->upvalues[*f->ip++];
            Value *slot = u->slot == SIZE_MAX ? &u->closed : &vm->stack[u->slot];
            if (op == OP_GET_UPVALUE) push(vm, *slot);
            else *slot = peek(vm, 0);
            break;
        }
        case OP_CLOSE_UPVALUE:
            close_from(vm, vm->top - 1);
            pop(vm);
            break;
        case OP_GET_INDEX:
            b = pop(vm);
            a = pop(vm);
            if (!get_index(vm, a, b, &result)) return false;
            push(vm, result);
            break;
        case OP_GET_PROPERTY:
            a = constant(f);
            if (!property(vm, pop(vm), AS_STRING(a), &result)) return false;
            push(vm, result);
            break;
        case OP_SET_INDEX: case OP_SET_PROPERTY:
            result = pop(vm);
            b = op == OP_SET_INDEX ? pop(vm) : constant(f);
            if (!set_index(vm, pop(vm), b, result)) return false;
            push(vm, result);
            break;
        case OP_SLICE:
            b = pop(vm);
            a = pop(vm);
            if (!get_slice(vm, pop(vm), a, b, &result)) return false;
            push(vm, result);
            break;
        case OP_LIST: {
            size_t base = vm->top - word(f);
            ObjList *l = list_new(vm);
            for (size_t i = base; i < vm->top; i++) list_push(l, vm->stack[i]);
            vm->top = base;
            push(vm, OBJ_VAL(l));
            break;
        }
        case OP_MAP: {
            size_t base = vm->top - 2u * word(f);
            ObjMap *m = map_new(vm);
            for (size_t i = base; i < vm->top; i += 2) {
                if (!map_set(m, vm->stack[i], vm->stack[i + 1]))
                    return vm_error(vm, "invalid dict key");
            }
            vm->top = base;
            push(vm, OBJ_VAL(m));
            break;
        }
        case OP_NEGATE:
            a = pop(vm);
            if (IS_INT(a)) {
                if (AS_INT(a) == INT64_MIN) return vm_error(vm, "integer overflow");
                push(vm, INT_VAL(-AS_INT(a)));
            } else if (IS_FLOAT(a)) push(vm, FLOAT_VAL(-AS_FLOAT(a)));
            else return vm_error(vm, "cannot negate %s", value_type(a));
            break;
        case OP_NOT:
            a = pop(vm);
            push(vm, BOOL_VAL(!is_truthy(a)));
            break;
        case OP_ADD: case OP_SUBTRACT: case OP_MULTIPLY: case OP_DIVIDE:
        case OP_MODULO: case OP_POWER: case OP_EQUAL: case OP_NOT_EQUAL:
        case OP_GREATER: case OP_GREATER_EQUAL: case OP_LESS: case OP_LESS_EQUAL:
        case OP_IN:
            // The common loop operations can reuse the left stack slot.
            b = pop(vm);
            a = peek(vm, 0);
            if (op == OP_ADD && IS_INT(a) && IS_INT(b)) {
                if (!int_add(AS_INT(a), AS_INT(b), &vm->stack[vm->top - 1].as.integer))
                    return vm_error(vm, "integer overflow");
            } else if (op == OP_LESS && IS_INT(a) && IS_INT(b)) {
                vm->stack[vm->top - 1] = BOOL_VAL(AS_INT(a) < AS_INT(b));
            } else {
                if (!binary_op(vm, op, a, b, &result)) return false;
                vm->stack[vm->top - 1] = result;
            }
            break;
        case OP_JUMP: case OP_JUMP_IF_TRUE: case OP_JUMP_IF_FALSE: case OP_LOOP: {
            int offset = word(f);
            if (op == OP_LOOP) f->ip -= offset;
            else if (op == OP_JUMP || is_truthy(peek(vm, 0)) == (op == OP_JUMP_IF_TRUE))
                f->ip += offset;
            break;
        }
        case OP_CALL:
            if (!call(vm, *f->ip++)) return false;
            break;
        case OP_CLOSURE: {
            ObjFunction *fn = (ObjFunction *)AS_OBJ(constant(f));
            ObjClosure *c = closure_new(vm, fn, globals);
            push(vm, OBJ_VAL(c));
            for (int i = 0; i < fn->upvalue_count; i++) {
                bool local = *f->ip++ != 0;
                int index = word(f);
                c->upvalues[i] = local ? capture(vm, f->base + (size_t)index) :
                                        f->closure->upvalues[index];
            }
            break;
        }
        case OP_RETURN:
            result = pop(vm);
            close_from(vm, f->base);
            vm->top = f->base;
            vm->frame_count--;
            if (f->import_path) {
                result = OBJ_VAL(globals);
                map_set(vm->modules, OBJ_VAL(f->import_path), result);
            }
            push(vm, result);
            break;
        case OP_ITER: {
            a = pop(vm);
            if (!is_iterable(a)) return vm_error(vm, "%s is not iterable", value_type(a));
            ObjIterator *it = obj_new(vm, sizeof *it, OBJ_ITERATOR);
            it->iterable = a;
            push(vm, OBJ_VAL(it));
            break;
        }
        case OP_NEXT: {
            int count = *f->ip++;
            int offset = word(f);
            ObjIterator *it = (ObjIterator *)AS_OBJ(peek(vm, 0));
            if (!iter_next(vm, it->iterable, &it->position, &a)) {
                f->ip += offset;
                break;
            }
            if (count == 2) {
                if (IS_MAP(it->iterable)) {
                    push(vm, a);
                    a = AS_MAP(it->iterable)->entries[it->index].value;
                } else push(vm, INT_VAL((int64_t)it->index));
            }
            push(vm, a);
            it->index++;
            break;
        }
        case OP_IMPORT:
            if (!import_module(vm, f->closure->function->path, AS_STRING(constant(f)))) return false;
            break;
        case OP_ECHO:
            a = pop(vm);
            if (!IS_NIL(a)) puts(value_string(vm, a, true)->chars);
            break;
        }
    }
    return !vm->error[0];
}

static void report_error(VM *vm) {
    fprintf(stderr, "%s%s\n", vm->frame_count ? "runtime error: " : "", vm->error);
    for (int i = vm->frame_count - 1; i >= 0; i--) {
        CallFrame *frame = &vm->frames[i];
        ObjFunction *fn = frame->closure->function;
        ptrdiff_t pos = frame->ip - fn->chunk.code;
        if (i >= vm->frame_count - 12 || i < 3)
            fprintf(stderr, "  at %s (%s:%d)\n", fn->name->chars, fn->path->chars,
                    fn->chunk.lines[pos ? pos - 1 : 0]);
        else if (i == 3) fprintf(stderr, "  ... %d more frames\n", vm->frame_count - 15);
        if (frame->import_path) map_delete(vm->modules, OBJ_VAL(frame->import_path));
    }
    close_from(vm, 0);
    vm->frame_count = 0;
    vm->top = 0;
}

bool vm_run(VM *vm, const char *src, size_t len, const char *path, bool check) {
    vm->error[0] = '\0';
    if (!check && !vm->prelude_loaded) {
        ObjFunction *lib = compile(vm, prelude, "<stdlib>");
        if (!lib) { report_error(vm); return false; }
        push(vm, OBJ_VAL(closure_new(vm, lib, vm->builtins)));
        if (!call(vm, 0) || !execute(vm)) { report_error(vm); return false; }
        pop(vm);
        vm->prelude_loaded = true;
    }
    ObjFunction *script = compile_source(vm, src, len, path);
    if (!script || vm->error[0]) { report_error(vm); return false; }
    if (check) return true;
    if (!vm->repl && path[0] != '<')
        map_set(vm->modules, OBJ_VAL(resolve_path(vm, "", path)), NIL_VAL);
    push(vm, OBJ_VAL(closure_new(vm, script, vm->globals)));
    if (!call(vm, 0) || !execute(vm)) { report_error(vm); return false; }
    pop(vm);
    Value main_fn;
    if (!vm->repl && map_get(vm->globals, OBJ_VAL(string_cstr(vm, "main")), &main_fn)) {
        push(vm, main_fn);
        if (!call(vm, 0) || !execute(vm)) { report_error(vm); return false; }
        pop(vm);
    }
    return true;
}
