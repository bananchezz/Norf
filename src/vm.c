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
    *vm = (VM){.argc = argc, .argv = argv, .next_gc = 192 * 1024};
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

static inline void push(VM *vm, Value value);

static bool property(VM *vm, Value v, ObjString *key, bool direct, Value *out) {
    if (IS_MAP(v) && AS_MAP(v)->may_have_strings &&
        map_get(AS_MAP(v), OBJ_VAL(key), out)) return true;
    NativeFn fn = IS_MAP(v) && AS_MAP(v)->module ? NULL : stdlib_method(v, key);
    if (!fn) return vm_error(vm, "unknown property '%s' on %s", key->chars, value_type(v));
    if (direct) {
        // Keep the receiver on the VM stack while evaluating arguments.
        // Extracting a method as a first-class value still allocates a binding.
        push(vm, v);
        *out = (Value){.type = VAL_METHOD, .as.method = fn};
    } else *out = native(vm, key, fn, v);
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
    if (callee.type == VAL_METHOD || OBJ_IS(callee, OBJ_NATIVE)) {
        bool direct = callee.type == VAL_METHOD;
        ObjNative *n = direct ? NULL : (ObjNative *)AS_OBJ(callee);
        NativeFn fn = direct ? callee.as.method : n->fn;
        Value receiver = direct ? vm->stack[base - 1] : n->receiver;
        Value result = NIL_VAL;
        if (!fn(vm, receiver, argc, vm->stack + base + 1, &result)) return false;
        vm->top = direct ? base - 1 : base;
        push(vm, result);
        return !vm->error[0];
    }
    if (!OBJ_IS(callee, OBJ_CLOSURE)) return vm_error(vm, "cannot call %s", value_type(callee));
    ObjClosure *c = (ObjClosure *)AS_OBJ(callee);
    ObjFunction *fn = c->function;
    if (argc != fn->arity && (argc < fn->required || argc > fn->arity)) {
        if (fn->required == fn->arity)
            return vm_error(vm, "%s: expected %d arguments, got %d", fn->name->chars, fn->arity, argc);
        return vm_error(vm, "%s: expected %d to %d arguments, got %d",
                        fn->name->chars, fn->required, fn->arity, argc);
    }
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

static bool separator(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

static bool package_name(ObjString *name) {
    if (!name->length || name->length > 64) return false;
    for (size_t i = 0; i < name->length; i++) {
        char c = name->chars[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' ||
            (i && c >= '0' && c <= '9')) continue;
        return false;
    }
    return true;
}

// Look next to the importing file first, then walk up to and including the
// nearest manifest. A dependency may have its own private package tree.
static ObjString *package_path(VM *vm, ObjString *from, ObjString *name) {
    if (!package_name(name)) return NULL;
    bool interactive = string_is(from, "<eval>") || string_is(from, "<stdin>") ||
                       string_is(from, "<repl>");
    char *dir = norf_realpath(interactive ? "." : from->chars);
    if (!dir) return NULL;
    size_t n = strlen(dir);
    if (!interactive) {
        while (n && !separator(dir[n - 1])) n--;
    }
    if (n && separator(dir[n - 1])) n--;
    size_t root = 0;
#ifdef _WIN32
    // Do not walk above a UNC share and turn a package name into a share.
    if (n >= 2 && separator(dir[0]) && separator(dir[1])) {
        root = 2;
        while (root < n && !separator(dir[root])) root++;
        if (root < n) root++;
        while (root < n && !separator(dir[root])) root++;
    }
#endif
    size_t room = sizeof "/norf_modules//main.norf" + name->length;
    dir = xrealloc(dir, n + room);
    ObjString *found = NULL;
    for (;;) {
        snprintf(dir + n, room, "/norf_modules/%s/main.norf", name->chars);
        if (norf_exists(dir)) {
            found = resolve_path(vm, "", dir);
            break;
        }
        strcpy(dir + n, "/norf.json");
        if (n <= root || norf_exists(dir)) break;
        while (n && !separator(dir[n - 1])) n--;
        if (!n) break;
        n--;
    }
    free(dir);
    return found;
}

// Module initialization is a normal bytecode call. A nil cache entry denotes
// a module in progress, replaced with its namespace by OP_RETURN.
static bool import_module(VM *vm, ObjString *from, ObjString *name) {
    Value module;
    ObjString *key;
    if (name->length > 5 && !strcmp(name->chars + name->length - 5, ".norf")) {
        key = resolve_path(vm, from->chars, name->chars);
    } else {
        // Built-ins cannot be shadowed by a local package.
        if (map_get(vm->modules, OBJ_VAL(name), &module)) {
            push(vm, module);
            return true;
        }
        if (stdlib_import(vm, name, &module)) {
            map_set(vm->modules, OBJ_VAL(name), module);
            push(vm, module);
            return true;
        }
        if (vm->error[0]) return false;
        key = package_path(vm, from, name);
        if (!key) return vm_error(vm, "unknown module '%s'", name->chars);
    }
    if (map_get(vm->modules, OBJ_VAL(key), &module)) {
        if (IS_NIL(module)) return vm_error(vm, "circular import of '%s'", key->chars);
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

// All parts are already strings. A single allocation avoids quadratic copying.
static bool interpolate(VM *vm, size_t count) {
    size_t base = vm->top - count;
    size_t length = 0, characters = 0;
    for (size_t i = base; i < vm->top; i++) {
        ObjString *part = AS_STRING(vm->stack[i]);
        if (part->length > NORF_MAX_ITEMS - length)
            return vm_error(vm, "interpolated string exceeds size limit");
        length += part->length;
        characters += part->count;
    }
    ObjString *result = string_alloc(vm, length, characters);
    char *dest = result->chars;
    for (size_t i = base; i < vm->top; i++) {
        ObjString *part = AS_STRING(vm->stack[i]);
        memcpy(dest, part->chars, part->length);
        dest += part->length;
    }
    vm->top = base;
    push(vm, OBJ_VAL(result));
    return true;
}

static bool dispatch(VM *vm, ObjString **thrown) {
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
        case OP_POP:
            pop(vm);
            // Scope exit often drops several slots then takes a back edge.
            // None of these instructions allocate or raise exceptions.
            while (*f->ip == OP_POP) { f->ip++; pop(vm); }
            if (*f->ip == OP_LOOP) {
                f->ip++;
                int offset = word(f);
                f->ip -= offset;
                if (*f->ip == OP_NEXT) {
                    f->ip++;
                    goto next_item;
                }
            }
            break;
        case OP_DUP: push(vm, peek(vm, 0)); break;
        case OP_DUP2:
            push(vm, peek(vm, 1));
            push(vm, peek(vm, 1));
            break;
        case OP_GET_LOCAL: push(vm, vm->stack[f->base + word(f)]); break;
        // Assignment is a statement. Stores consume their operand.
        case OP_SET_LOCAL: vm->stack[f->base + word(f)] = pop(vm); break;
        case OP_ADD_LOCAL: case OP_ADD_CONSTANT: {
            Value *dst = &vm->stack[f->base + word(f)];
            b = op == OP_ADD_LOCAL ? vm->stack[f->base + word(f)] : constant(f);
            if (IS_INT(*dst) && IS_INT(b)) {
                int64_t next;
                if (!int_add(AS_INT(*dst), AS_INT(b), &next))
                    return vm_error(vm, "integer overflow");
                dst->as.integer = next;
            } else if (!binary_op(vm, OP_ADD, *dst, b, dst)) return false;
            // Consume the immediately following back edge. The loop test
            // always reloads both operands, including modified bounds.
            if (*f->ip != OP_LOOP) break;
            f->ip++;
            int back = word(f);
            f->ip -= back;
            op = (OpCode)*f->ip;
            if (op != OP_TEST_LT_LOCAL && op != OP_TEST_LT_CONSTANT) break;
            f->ip++;
        }
        // fall through
        case OP_TEST_LT_LOCAL: case OP_TEST_LT_CONSTANT: {
            a = vm->stack[f->base + word(f)];
            b = op == OP_TEST_LT_LOCAL ? vm->stack[f->base + word(f)] : constant(f);
            int offset = word(f);
            if (IS_INT(a) && IS_INT(b)) {
                if (AS_INT(a) >= AS_INT(b)) f->ip += offset;
                else if (*f->ip == OP_JUMP) {
                    // A three-part loop branches around the step on entry.
                    f->ip++;
                    int skip = word(f);
                    f->ip += skip;
                }
            } else {
                if (!binary_op(vm, OP_LESS, a, b, &result)) return false;
                if (!AS_BOOL(result)) f->ip += offset;
            }
            break;
        }
        case OP_GLOBAL_SLOT:
            push(vm, globals->entries[word(f)].value);
            break;
        case OP_GET_GLOBAL: {
            a = constant(f);
            uint32_t n = map_index(globals, a);
            if (n) {
                // A function always runs in the module that compiled it. Global
                // bindings can be updated or appended, never removed. Cache an
                // index, not a pointer or a value, so growth and rebinding work.
                // Builtins stay dynamic because later declarations shadow them.
                if (n - 1 <= UINT16_MAX) {
                    f->ip[-3] = OP_GLOBAL_SLOT;
                    f->ip[-2] = (uint8_t)((n - 1) >> 8);
                    f->ip[-1] = (uint8_t)(n - 1);
                }
                result = globals->entries[n - 1].value;
            } else if (!map_get(vm->builtins, a, &result))
                return vm_error(vm, "undefined variable '%s'", AS_STRING(a)->chars);
            push(vm, result);
            break;
        }
        case OP_DEFINE_GLOBAL: map_set(globals, constant(f), pop(vm)); break;
        case OP_SET_GLOBAL:
            a = constant(f);
            if (!map_update(globals, a, pop(vm)))
                return vm_error(vm, "undefined variable '%s'", AS_STRING(a)->chars);
            break;
        case OP_GET_UPVALUE: case OP_SET_UPVALUE: {
            ObjUpvalue *u = f->closure->upvalues[*f->ip++];
            Value *slot = u->slot == SIZE_MAX ? &u->closed : &vm->stack[u->slot];
            if (op == OP_GET_UPVALUE) push(vm, *slot);
            else *slot = pop(vm);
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
        case OP_GET_PROPERTY: case OP_GET_METHOD:
            a = constant(f);
            if (!property(vm, pop(vm), AS_STRING(a), op == OP_GET_METHOD, &result)) return false;
            push(vm, result);
            break;
        case OP_SET_INDEX: case OP_SET_PROPERTY:
            result = pop(vm);
            b = op == OP_SET_INDEX ? pop(vm) : constant(f);
            if (!set_index(vm, pop(vm), b, result)) return false;
            break;
        case OP_SLICE:
            b = pop(vm);
            a = pop(vm);
            if (!get_slice(vm, pop(vm), a, b, &result)) return false;
            push(vm, result);
            break;
        case OP_LIST: {
            size_t base = vm->top - word(f);
            ObjList *l = list_sized(vm, vm->top - base);
            if (l->count) memcpy(l->items, vm->stack + base, l->count * sizeof(Value));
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
#if defined(__GNUC__) || defined(__clang__)
            } else if (op == OP_MULTIPLY && IS_INT(a) && IS_INT(b)) {
                if (__builtin_mul_overflow(AS_INT(a), AS_INT(b), &vm->stack[vm->top - 1].as.integer))
                    return vm_error(vm, "integer overflow");
            } else if (op == OP_SUBTRACT && IS_INT(a) && IS_INT(b)) {
                if (__builtin_sub_overflow(AS_INT(a), AS_INT(b), &vm->stack[vm->top - 1].as.integer))
                    return vm_error(vm, "integer overflow");
#endif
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
        case OP_DEFAULT: {
            unsigned slot = *f->ip++;
            int offset = word(f);
            if (vm->top > f->base + slot) f->ip += offset;
            break;
        }
        case OP_STRINGIFY:
            a = pop(vm);
            push(vm, OBJ_VAL(value_string(vm, a, false)));
            break;
        case OP_INTERPOLATE:
            if (!interpolate(vm, word(f))) return false;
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
        case OP_NEXT:
        next_item: {
            int count = *f->ip++;
            int offset = word(f);
            ObjIterator *it = (ObjIterator *)AS_OBJ(peek(vm, 0));
            if (IS_RANGE(it->iterable)) {
                ObjRange *r = AS_RANGE(it->iterable);
                if (it->index >= r->count) { f->ip += offset; break; }
                a = range_at(r, it->index);
            } else if (IS_LIST(it->iterable)) {
                ObjList *l = AS_LIST(it->iterable);
                if (it->index >= l->count) { f->ip += offset; break; }
                a = l->items[it->index];
            } else if (!iter_next(vm, it->iterable, &it->position, &a)) {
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
        case OP_THROW:
            *thrown = value_string(vm, pop(vm), false);
            return false;
        case OP_ECHO:
            a = pop(vm);
            if (!IS_NIL(a)) puts(value_string(vm, a, true)->chars);
            break;
        }
    }
    return !vm->error[0];
}

// The failing instruction, or the call/import that entered the next frame,
// belongs to the protected range if its final byte is inside that range.
// Normal returns, break and continue never have to maintain a handler stack.
static bool recover(VM *vm, ObjString *thrown) {
    for (int i = vm->frame_count - 1; i >= 0; i--) {
        CallFrame *frame = &vm->frames[i];
        Chunk *code = &frame->closure->function->chunk;
        ptrdiff_t pos = frame->ip - code->code - 1;
        for (ExceptionHandler *h = code->handlers; h; h = h->next) {
            if (pos < h->begin || pos >= h->end) continue;
            // Keep the receiver's locals. Close escaped references before
            // reusing abandoned stack slots, including the caught error slot.
            size_t top = frame->base + (size_t)h->locals;
            close_from(vm, top);
            while (vm->frame_count > i + 1) {
                CallFrame *failed = &vm->frames[--vm->frame_count];
                if (failed->import_path)
                    map_delete(vm->modules, OBJ_VAL(failed->import_path));
            }
            vm->top = top;
            if (!thrown || vm->error[0]) {
                const char *msg = vm->error[0] ? vm->error : "runtime error";
                if (!utf8_valid(msg, strlen(msg))) msg = "invalid UTF-8 in error message";
                thrown = string_cstr(vm, msg);
            }
            vm->error[0] = 0;
            push(vm, OBJ_VAL(thrown));
            frame->ip = code->code + h->target;
            return true;
        }
    }
    return false;
}

static bool execute(VM *vm) {
    for (;;) {
        ObjString *thrown = NULL;
        if (dispatch(vm, &thrown)) return true;
        if (recover(vm, thrown)) continue;
        if (thrown) vm_error(vm, "%s", thrown->length ? thrown->chars : "empty exception");
        return false;
    }
}

static const char *runtime_hint(const char *error) {
    if (!strncmp(error, "undefined variable", 18))
        return "Check the spelling or declare a variable with := before using it.";
    if (!strncmp(error, "index out of", 12))
        return "Check the index against len(collection).";
    if (!strcmp(error, "key not found"))
        return "Use dict.get(key, fallback) when a key may be missing.";
    if (!strcmp(error, "division by zero") || !strcmp(error, "modulo by zero"))
        return "Check that the divisor is nonzero before this operation.";
    if (!strncmp(error, "unknown module", 14))
        return "Check the module name, .norf path or installed packages.";
    if (!strncmp(error, "unsupported operands", 20))
        return "Inspect operand types with type(value).";
    return NULL;
}

static void report_error(VM *vm) {
    fprintf(stderr, "%s%s\n", vm->frame_count ? "runtime error: " : "", vm->error);
    const char *hint = vm->frame_count ? runtime_hint(vm->error) : NULL;
    if (hint) fprintf(stderr, "  hint: %s\n", hint);
    for (int i = vm->frame_count - 1; i >= 0; i--) {
        CallFrame *frame = &vm->frames[i];
        ObjFunction *fn = frame->closure->function;
        ptrdiff_t pos = frame->ip - fn->chunk.code;
        if (i >= vm->frame_count - 12 || i < 3)
            fprintf(stderr, "  at %s (%s:%d)\n", fn->name->chars, fn->path->chars,
                    chunk_line(&fn->chunk, pos ? (int)pos - 1 : 0));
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
