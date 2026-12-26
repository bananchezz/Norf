#include "norf.h"

#include <stdlib.h>
#include <string.h>

void *xrealloc(void *ptr, size_t bytes) {
    if (!bytes) { free(ptr); return NULL; }
    void *result = realloc(ptr, bytes);
    if (!result) {
        fputs("norf: out of memory\n", stderr);
        exit(EXIT_FAILURE);
    }
    return result;
}

void *obj_new(VM *vm, size_t size, ObjType type) {
    Obj *o = xrealloc(NULL, size);
    memset(o, 0, type == OBJ_STRING ? sizeof(ObjString) : size);
    o->type = type;
    o->owner = vm;
    o->size = size;
    o->next = vm->objects;
    vm->objects = o;
    vm->allocated += size;
    return o;
}

void obj_grow(Obj *o, size_t bytes) {
    o->size += bytes;
    o->owner->allocated += bytes;
}

ObjFunction *function_new(VM *vm, ObjString *name, ObjString *path) {
    ObjFunction *f = obj_new(vm, sizeof *f, OBJ_FUNCTION);
    f->name = name;
    f->path = path;
    return f;
}

void chunk_write(Chunk *c, uint8_t byte, int line) {
    if (c->count == c->capacity) {
        c->capacity = c->capacity ? c->capacity * 2 : 16;
        c->code = xrealloc(c->code, (size_t)c->capacity);
    }
    if (!c->line_count || c->lines[c->line_count - 1].line != line) {
        if (c->line_count == c->line_capacity) {
            c->line_capacity = c->line_capacity ? c->line_capacity * 2 : 4;
            c->lines = xrealloc(c->lines, sizeof *c->lines * (size_t)c->line_capacity);
        }
        c->lines[c->line_count++] = (LineRun){c->count, line};
    }
    c->code[c->count++] = byte;
}

int chunk_line(const Chunk *c, int offset) {
    int lo = 0, hi = c->line_count;
    while (lo + 1 < hi) {
        int mid = lo + (hi - lo) / 2;
        if (c->lines[mid].offset <= offset) lo = mid;
        else hi = mid;
    }
    return c->lines[lo].line;
}

int chunk_constant(Chunk *c, Value value) {
    if (c->constant_count == c->constant_capacity) {
        c->constant_capacity = c->constant_capacity ? c->constant_capacity * 2 : 8;
        c->constants = xrealloc(c->constants, sizeof(Value) * (size_t)c->constant_capacity);
    }
    c->constants[c->constant_count] = value;
    return c->constant_count++;
}

static void destroy(Obj *o) {
    switch (o->type) {
    case OBJ_FUNCTION: {
        Chunk *chunk = &((ObjFunction *)o)->chunk;
        while (chunk->handlers) {
            ExceptionHandler *handler = chunk->handlers;
            chunk->handlers = handler->next;
            free(handler);
        }
        free(chunk->code);
        free(chunk->lines);
        free(chunk->constants);
        break;
    }
    case OBJ_LIST: {
        ObjList *l = (ObjList *)o;
        if (l->items != (Value *)(l + 1)) free(l->items);
        break;
    }
    case OBJ_MAP: free(((ObjMap *)o)->entries); break;
    case OBJ_CLOSURE: free(((ObjClosure *)o)->upvalues); break;
    default: break;
    }
    free(o);
}

void vm_free(VM *vm) {
    server_shutdown(vm);
    http_shutdown(vm);
    while (vm->objects) {
        Obj *o = vm->objects;
        vm->objects = o->next;
        destroy(o);
    }
    free(vm->stack);
}

// An explicit worklist keeps deeply nested lists off the C call stack.
typedef struct {
    Obj **items;
    size_t count, capacity;
} Worklist;

static void mark(Worklist *w, Obj *o) {
    if (!o || o->marked) return;
    o->marked = true;
    // Leaf objects need no traversal, even in a list of millions of strings.
    if (o->type == OBJ_STRING || o->type == OBJ_RANGE) return;
    if (w->count == w->capacity) {
        w->capacity = w->capacity ? 2 * w->capacity : 64;
        w->items = xrealloc(w->items, w->capacity * sizeof *w->items);
    }
    w->items[w->count++] = o;
}

static void visit(Worklist *w, Value value) {
    if (IS_OBJ(value)) mark(w, AS_OBJ(value));
}

static void trace(Worklist *w, Obj *o) {
    switch (o->type) {
    case OBJ_MAP: {
        ObjMap *m = (ObjMap *)o;
        for (size_t i = 0; i < m->count; i++) {
            visit(w, m->entries[i].key);
            visit(w, m->entries[i].value);
        }
        break;
    }
    case OBJ_LIST: {
        ObjList *l = (ObjList *)o;
        for (size_t i = 0; i < l->count; i++) visit(w, l->items[i]);
        break;
    }
    case OBJ_FUNCTION: {
        ObjFunction *f = (ObjFunction *)o;
        mark(w, (Obj *)f->name);
        mark(w, (Obj *)f->path);
        for (int i = 0; i < f->chunk.constant_count; i++) visit(w, f->chunk.constants[i]);
        break;
    }
    case OBJ_CLOSURE: {
        ObjClosure *c = (ObjClosure *)o;
        mark(w, (Obj *)c->function);
        mark(w, (Obj *)c->globals);
        for (int i = 0; i < c->function->upvalue_count; i++) mark(w, (Obj *)c->upvalues[i]);
        break;
    }
    case OBJ_NATIVE: {
        ObjNative *n = (ObjNative *)o;
        mark(w, (Obj *)n->name);
        visit(w, n->receiver);
        break;
    }
    case OBJ_UPVALUE: visit(w, ((ObjUpvalue *)o)->closed); break;
    case OBJ_ITERATOR: visit(w, ((ObjIterator *)o)->iterable); break;
    default: break;
    }
}

// GC runs only at instruction boundaries. Compiler and native function
// temporaries are safe until control returns to the dispatch loop.
void gc_collect(VM *vm) {
    memset(vm->characters, 0, sizeof vm->characters);
    vm->last_string = NULL;
    Worklist w = {0};
    mark(&w, (Obj *)vm->globals);
    mark(&w, (Obj *)vm->builtins);
    mark(&w, (Obj *)vm->modules);
    for (size_t i = 0; i < vm->top; i++) visit(&w, vm->stack[i]);
    for (int i = 0; i < vm->frame_count; i++) mark(&w, (Obj *)vm->frames[i].closure);
    for (ObjUpvalue *u = vm->open; u; u = u->next_open) mark(&w, (Obj *)u);
    while (w.count) trace(&w, w.items[--w.count]);
    free(w.items);

    Obj **link = &vm->objects;
    while (*link) {
        Obj *o = *link;
        if (o->marked) {
            o->marked = false;
            link = &o->next;
        } else {
            *link = o->next;
            vm->allocated -= o->size;
            destroy(o);
        }
    }
    vm->next_gc = vm->allocated * 2 + 192 * 1024;
}
