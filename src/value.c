#include "norf.h"

#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

size_t utf8_decode(const char *s, size_t available, uint32_t *cp) {
    if (!available) return 0;
    unsigned char b = (unsigned char)s[0];
    if (b < 128) { *cp = b; return 1; }
    if (b < 0xc2 || b > 0xf4) return 0;
    size_t n = b < 0xe0 ? 2 : b < 0xf0 ? 3 : 4;
    if (available < n) return 0;
    uint32_t c = b & (0x7fu >> n);
    for (size_t i = 1; i < n; i++) {
        b = (unsigned char)s[i];
        if ((b & 0xc0) != 0x80) return 0;
        c = (c << 6) | (b & 0x3f);
    }
    if ((n == 3 && c < 0x800) || (n == 4 && c < 0x10000) ||
        (c >= 0xd800 && c <= 0xdfff) || c > 0x10ffff) return 0;
    *cp = c;
    return n;
}

size_t utf8_encode(uint32_t c, char *out) {
    if (c < 128) { out[0] = (char)c; return 1; }
    if ((c >= 0xd800 && c <= 0xdfff) || c > 0x10ffff) return 0;
    size_t n = c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    for (size_t i = n - 1; i; i--) {
        out[i] = (char)(0x80 | (c & 0x3f));
        c >>= 6;
    }
    out[0] = (char)((n == 2 ? 0xc0 : n == 3 ? 0xe0 : 0xf0) | c);
    return n;
}

bool utf8_valid(const char *s, size_t length) {
    for (size_t i = 0; i < length;) {
        uint32_t cp;
        size_t n = utf8_decode(s + i, length - i, &cp);
        if (!n) return false;
        i += n;
    }
    return true;
}

size_t string_offset(ObjString *s, size_t index) {
    if (index >= s->count) return s->length;
    if (s->count == s->length) return index;
    // Sequential indexing into UTF-8 no longer scans the whole prefix
    // for every code point. The cursor is invalidated on collection.
    VM *vm = s->obj.owner;
    size_t pos = 0, current = 0;
    if (vm->last_string == s) {
        pos = vm->last_offset;
        current = vm->last_index;
    }
    if (index < current && current - index > index) { pos = current = 0; }
    if (index > current && index - current > s->count - index) {
        pos = s->length;
        current = s->count;
    }
    while (current < index) {
        do { pos++; } while (pos < s->length && (s->chars[pos] & 0xc0) == 0x80);
        current++;
    }
    while (current > index) {
        do { pos--; } while ((s->chars[pos] & 0xc0) == 0x80);
        current--;
    }
    vm->last_string = s;
    vm->last_index = index;
    vm->last_offset = pos;
    return pos;
}

bool string_is(ObjString *s, const char *literal) {
    return s->length == strlen(literal) && memcmp(s->chars, literal, s->length) == 0;
}

// The caller checks the size limit and fills every byte before returning.
ObjString *string_alloc(VM *vm, size_t length, size_t count) {
    ObjString *s = obj_new(vm, sizeof *s + length + 1, OBJ_STRING);
    s->length = length;
    s->count = count;
    s->chars[length] = '\0';
    return s;
}

ObjString *string_copy(VM *vm, const char *chars, size_t length) {
    if (length > NORF_MAX_ITEMS) {
        vm_error(vm, "string is too long");
        length = 0;
    }
    // Reuse short immutable strings, including JSON keys. Compare all
    // bytes on a hit so different code points can safely share a bucket.
    ObjString **cached = NULL;
    if (length && length <= 16) {
        unsigned index = (unsigned char)chars[0];
        for (size_t i = 1; i < length; i++) index = (index * 33u) ^ (unsigned char)chars[i];
        index &= 255u;
        cached = &vm->characters[index];
        if (*cached && (*cached)->length == length && !memcmp((*cached)->chars, chars, length))
            return *cached;
    }
    size_t count = 0;
    for (size_t i = 0; i < length; i++) count += (chars[i] & 0xc0) != 0x80;
    ObjString *s = string_alloc(vm, length, count);
    if (length) memcpy(s->chars, chars, length);
    if (cached) *cached = s;
    return s;
}

// Strings used only as text need no hash computation.
static uint32_t string_hash(ObjString *s) {
    if (s->hash) return s->hash;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < s->length; i++)
        hash = (hash ^ (unsigned char)s->chars[i]) * 16777619u;
    s->hash = hash ? hash : 1;
    return s->hash;
}

static bool same_string(ObjString *a, ObjString *b) {
    return a == b || (a->length == b->length &&
           (!a->hash || !b->hash || a->hash == b->hash) &&
           !memcmp(a->chars, b->chars, a->length));
}

ObjString *string_cstr(VM *vm, const char *chars) {
    return string_copy(vm, chars, strlen(chars));
}

ObjList *list_new(VM *vm) { return obj_new(vm, sizeof(ObjList), OBJ_LIST); }

static void list_reserve(ObjList *l, size_t cap) {
    if (l->items == (Value *)(l + 1)) {
        // The small inline buffer lives until the list object is collected.
        obj_grow(&l->obj, cap * sizeof(Value));
        Value *items = xrealloc(NULL, cap * sizeof(Value));
        memcpy(items, l->items, l->count * sizeof(Value));
        l->items = items;
    } else {
        obj_grow(&l->obj, (cap - l->capacity) * sizeof(Value));
        l->items = xrealloc(l->items, cap * sizeof(Value));
    }
    l->capacity = cap;
}

// Only for known and already checked sizes. As with string_alloc, the
// caller fills all items before GC can resume at an instruction boundary.
ObjList *list_sized(VM *vm, size_t count) {
    if (count && count <= 4) {
        ObjList *small = obj_new(vm, sizeof *small + count * sizeof(Value), OBJ_LIST);
        small->items = (Value *)(small + 1);
        small->count = small->capacity = count;
        return small;
    }
    ObjList *l = list_new(vm);
    if (count) list_reserve(l, count);
    l->count = count;
    return l;
}

void list_push(ObjList *l, Value value) {
    if (l->count == l->capacity) {
        if (l->count >= NORF_MAX_ITEMS) {
            vm_error(l->obj.owner, "list is too long");
            return;
        }
        size_t cap = l->capacity < 4 ? 4 : 2 * l->capacity;
        list_reserve(l, cap > NORF_MAX_ITEMS ? NORF_MAX_ITEMS : cap);
    }
    l->items[l->count++] = value;
}

// Mixed comparisons must not round 64-bit integers to double.
static int int_float_compare(int64_t i, double f) {
    if (f >= 0x1p63) return -1;
    if (f < -0x1p63) return 1;
    int64_t truncated = (int64_t)f;
    if (i != truncated) return i > truncated ? 1 : -1;
    return ((double)i > f) - ((double)i < f);
}

bool value_compare(Value a, Value b, int *out) {
    if (IS_INT(a) && IS_INT(b)) {
        *out = (AS_INT(a) > AS_INT(b)) - (AS_INT(a) < AS_INT(b));
    } else if (IS_NUMBER(a) && IS_NUMBER(b)) {
        if (isnan(AS_NUMBER(a)) || isnan(AS_NUMBER(b))) return false;
        if (IS_INT(a)) *out = int_float_compare(AS_INT(a), AS_FLOAT(b));
        else if (IS_INT(b)) *out = -int_float_compare(AS_INT(b), AS_FLOAT(a));
        else *out = (AS_FLOAT(a) > AS_FLOAT(b)) - (AS_FLOAT(a) < AS_FLOAT(b));
    } else if (IS_STRING(a) && IS_STRING(b)) {
        ObjString *x = AS_STRING(a), *y = AS_STRING(b);
        int c = memcmp(x->chars, y->chars, x->length < y->length ? x->length : y->length);
        *out = c ? (c > 0 ? 1 : -1) : (x->length > y->length) - (x->length < y->length);
    } else return false;
    return true;
}

bool value_key(Value key) {
    return IS_NIL(key) || IS_BOOL(key) || IS_INT(key) ||
           (IS_FLOAT(key) && !isnan(AS_FLOAT(key))) || IS_STRING(key);
}

static uint32_t hash_key(Value key) {
    if (IS_STRING(key)) return string_hash(AS_STRING(key));
    if (IS_NIL(key)) return 0;
    if (IS_BOOL(key)) return AS_BOOL(key) ? 1 : 2;
    uint64_t bits;
    if (IS_INT(key)) bits = (uint64_t)AS_INT(key);
    else {
        double f = AS_FLOAT(key);
        if (f >= -0x1p63 && f < 0x1p63 && f == (double)(int64_t)f)
            bits = (uint64_t)(int64_t)f;
        else memcpy(&bits, &f, sizeof bits);
    }
    bits ^= bits >> 33;
    bits *= UINT64_C(0xff51afd7ed558ccd);
    bits ^= bits >> 33;
    return (uint32_t)bits;
}

// Dense entries retain insertion order. Each hash slot holds index+1 or zero.
ObjMap *map_new(VM *vm) { return obj_new(vm, sizeof(ObjMap), OBJ_MAP); }

static size_t map_slot(ObjMap *m, Value key) {
    size_t mask = m->capacity * 2 - 1;
    size_t slot = hash_key(key) & mask;
    while (m->slots[slot]) {
        Value other = m->entries[m->slots[slot] - 1].key;
        if (IS_INT(key) && IS_INT(other)) {
            if (AS_INT(key) == AS_INT(other)) break;
        } else if (IS_STRING(key) && IS_STRING(other)) {
            if (same_string(AS_STRING(key), AS_STRING(other))) break;
        } else if ((key.type == other.type || (IS_NUMBER(key) && IS_NUMBER(other))) &&
                   values_equal(key, other)) break;
        slot = (slot + 1) & mask;
    }
    return slot;
}

static void reindex(ObjMap *m) {
    memset(m->slots, 0, m->capacity * 2 * sizeof *m->slots);
    for (size_t i = 0; i < m->count; i++)
        m->slots[map_slot(m, m->entries[i].key)] = (uint32_t)i + 1;
}

void map_clear(ObjMap *m) {
    m->count = 0;
    m->may_have_strings = false;
    if (m->capacity) reindex(m);
}

// One-based indices stay stable across growth, but not deletion.
uint32_t map_index(ObjMap *m, Value key) {
    return m->count && value_key(key) ? m->slots[map_slot(m, key)] : 0;
}

bool map_get(ObjMap *m, Value key, Value *out) {
    uint32_t n = map_index(m, key);
    if (!n) return false;
    if (out) *out = m->entries[n - 1].value;
    return true;
}

bool map_update(ObjMap *m, Value key, Value value) {
    if (!m->count || !value_key(key)) return false;
    uint32_t n = m->slots[map_slot(m, key)];
    if (!n) return false;
    m->entries[n - 1].value = value;
    return true;
}

bool map_set(ObjMap *m, Value key, Value value) {
    if (!value_key(key)) return false;
    size_t slot = m->count ? map_slot(m, key) : 0;
    if (m->count && m->slots[slot]) {
        m->entries[m->slots[slot] - 1].value = value;
        return true;
    }
    if (m->count == m->capacity) {
        if (m->count >= NORF_MAX_ITEMS) return vm_error(m->obj.owner, "dict is too large");
        size_t cap = m->capacity ? 2 * m->capacity : 2;
        obj_grow(&m->obj, (cap - m->capacity) * (sizeof(Entry) + sizeof(uint32_t) * 2));
        m->capacity = cap;
        // Slots are rebuilt on every grow. Keep both arrays in one block.
        m->entries = xrealloc(m->entries, cap * (sizeof(Entry) + sizeof(uint32_t) * 2));
        m->slots = (uint32_t *)(m->entries + cap);
        reindex(m);
        slot = map_slot(m, key);
    } else if (!m->count) slot = map_slot(m, key);
    if (IS_STRING(key)) m->may_have_strings = true;
    m->entries[m->count++] = (Entry){key, value};
    m->slots[slot] = (uint32_t)m->count;
    return true;
}

bool map_delete(ObjMap *m, Value key) {
    if (!m->count || !value_key(key)) return false;
    uint32_t n = m->slots[map_slot(m, key)];
    if (!n) return false;
    memmove(m->entries + n - 1, m->entries + n, (m->count - n) * sizeof(Entry));
    m->count--;
    reindex(m);
    return true;
}

ObjRange *range_new(VM *vm, int64_t start, int64_t stop, int64_t step) {
    if (!step) return NULL;
    uint64_t count = 0;
    if (step > 0 && start < stop)
        count = 1 + ((uint64_t)stop - (uint64_t)start - 1) / (uint64_t)step;
    if (step < 0 && start > stop)
        count = 1 + ((uint64_t)start - (uint64_t)stop - 1) / (0 - (uint64_t)step);
    if (count > INT64_MAX || count > SIZE_MAX) return NULL;
    ObjRange *r = obj_new(vm, sizeof *r, OBJ_RANGE);
    r->start = start;
    r->stop = stop;
    r->step = step;
    r->count = (size_t)count;
    return r;
}

bool is_iterable(Value v) {
    return IS_RANGE(v) || IS_STRING(v) || IS_LIST(v) || (IS_MAP(v) && !AS_MAP(v)->module);
}

bool iter_next(VM *vm, Value v, size_t *pos, Value *item) {
    if (IS_RANGE(v) && *pos < AS_RANGE(v)->count) {
        *item = range_at(AS_RANGE(v), *pos);
    } else if (IS_LIST(v) && *pos < AS_LIST(v)->count) {
        *item = AS_LIST(v)->items[*pos];
    } else if (IS_MAP(v) && *pos < AS_MAP(v)->count) {
        *item = AS_MAP(v)->entries[*pos].key;
    } else if (IS_STRING(v) && *pos < AS_STRING(v)->length) {
        ObjString *s = AS_STRING(v);
        size_t first = (*pos)++;
        while (*pos < s->length && (s->chars[*pos] & 0xc0) == 0x80) (*pos)++;
        *item = OBJ_VAL(string_copy(vm, s->chars + first, *pos - first));
        return true;
    } else return false;
    (*pos)++;
    return true;
}

ObjList *collect_iterable(VM *vm, Value v) {
    if (!is_iterable(v)) {
        vm_error(vm, "%s is not iterable", value_type(v));
        return NULL;
    }
    if (IS_RANGE(v) && AS_RANGE(v)->count > NORF_MAX_ITEMS) {
        vm_error(vm, "too many items to materialize range");
        return NULL;
    }
    if (IS_LIST(v)) {
        ObjList *src = AS_LIST(v), *l = list_sized(vm, src->count);
        if (src->count) memcpy(l->items, src->items, src->count * sizeof(Value));
        return l;
    }
    if (IS_RANGE(v)) {
        ObjRange *r = AS_RANGE(v);
        ObjList *l = list_sized(vm, r->count);
        for (size_t i = 0; i < r->count; i++) l->items[i] = range_at(r, i);
        return l;
    }
    size_t n = IS_MAP(v) ? AS_MAP(v)->count : AS_STRING(v)->count;
    ObjList *l = list_sized(vm, n);
    size_t pos = 0;
    for (size_t i = 0; i < n; i++) iter_next(vm, v, &pos, l->items + i);
    return l;
}

const char *value_type(Value v) {
    if (IS_NIL(v)) return "nil";
    if (IS_INT(v)) return "int";
    if (IS_FLOAT(v)) return "float";
    if (IS_BOOL(v)) return "bool";
    if (IS_LIST(v)) return "list";
    if (IS_MAP(v)) return AS_MAP(v)->module ? "module" : "dict";
    if (IS_RANGE(v)) return "range";
    if (IS_STRING(v)) return "string";
    return "func";
}

bool is_truthy(Value v) {
    if (IS_NIL(v)) return false;
    if (IS_BOOL(v)) return AS_BOOL(v);
    if (IS_INT(v)) return AS_INT(v) != 0;
    if (IS_FLOAT(v)) return AS_FLOAT(v) != 0;
    if (IS_LIST(v)) return AS_LIST(v)->count != 0;
    if (IS_MAP(v)) return AS_MAP(v)->module || AS_MAP(v)->count;
    if (IS_RANGE(v)) return AS_RANGE(v)->count != 0;
    if (IS_STRING(v)) return AS_STRING(v)->length != 0;
    return true;
}

// Compare aggregate values iteratively. A visited pair can recur through
// cycles or through many references to the same sublist.
typedef struct { Obj *left, *right; } Pair;
typedef struct { Pair *pairs; size_t *slots, count, capacity; } Pairs;

static size_t pair_slot(Pairs *seen, Obj *a, Obj *b) {
    size_t mask = seen->capacity * 2 - 1;
    size_t i = (((uintptr_t)a >> 3) * 31 + ((uintptr_t)b >> 4)) & mask;
    while (seen->slots[i]) {
        Pair p = seen->pairs[seen->slots[i] - 1];
        if (p.left == a && p.right == b) break;
        i = (i + 1) & mask;
    }
    return i;
}

static bool compare_pair(Pairs *seen, Value a, Value b) {
    if (IS_INT(a) && IS_INT(b)) return AS_INT(a) == AS_INT(b);
    if (IS_NUMBER(a) && IS_NUMBER(b)) {
        int cmp;
        return value_compare(a, b, &cmp) && cmp == 0;
    }
    if (a.type != b.type) return false;
    if (IS_NIL(a)) return true;
    if (IS_BOOL(a)) return AS_BOOL(a) == AS_BOOL(b);
    if (AS_OBJ(a) == AS_OBJ(b)) return true;
    if (AS_OBJ(a)->type != AS_OBJ(b)->type) return false;
    if (IS_STRING(a)) {
        ObjString *x = AS_STRING(a), *y = AS_STRING(b);
        return same_string(x, y);
    }
    if (IS_RANGE(a)) {
        ObjRange *x = AS_RANGE(a), *y = AS_RANGE(b);
        return x->count == y->count && (!x->count ||
            (x->start == y->start && (x->count < 2 || x->step == y->step)));
    }
    if (IS_LIST(a)) {
        if (AS_LIST(a)->count != AS_LIST(b)->count) return false;
    } else if (IS_MAP(a)) {
        if (AS_MAP(a)->module || AS_MAP(b)->module || AS_MAP(a)->count != AS_MAP(b)->count)
            return false;
    } else return false;
    if (seen->count == seen->capacity) {
        seen->capacity = seen->capacity ? 2 * seen->capacity : 8;
        seen->pairs = xrealloc(seen->pairs, seen->capacity * sizeof(Pair));
        size_t bytes = 2 * seen->capacity * sizeof(size_t);
        seen->slots = xrealloc(seen->slots, bytes);
        memset(seen->slots, 0, bytes);
        for (size_t i = 0; i < seen->count; i++) {
            Pair p = seen->pairs[i];
            seen->slots[pair_slot(seen, p.left, p.right)] = i + 1;
        }
    }
    size_t slot = pair_slot(seen, AS_OBJ(a), AS_OBJ(b));
    if (!seen->slots[slot]) {
        seen->pairs[seen->count++] = (Pair){AS_OBJ(a), AS_OBJ(b)};
        seen->slots[slot] = seen->count;
    }
    return true;
}

bool values_equal(Value a, Value b) {
    Pairs seen = {0};
    bool equal = compare_pair(&seen, a, b);
    if (!seen.count) return equal;
    for (size_t i = 0; equal && i < seen.count; i++) {
        Pair p = seen.pairs[i];
        if (p.left->type == OBJ_LIST) {
            ObjList *x = (ObjList *)p.left, *y = (ObjList *)p.right;
            for (size_t j = 0; equal && j < x->count; j++)
                equal = compare_pair(&seen, x->items[j], y->items[j]);
        } else {
            ObjMap *x = (ObjMap *)p.left, *y = (ObjMap *)p.right;
            for (size_t j = 0; equal && j < x->count; j++) {
                Value other;
                equal = map_get(y, x->entries[j].key, &other) &&
                        compare_pair(&seen, x->entries[j].value, other);
            }
        }
    }
    free(seen.pairs);
    free(seen.slots);
    return equal;
}

typedef struct {
    char *data;
    size_t count, capacity;
    Obj *path[64];
    bool overflow;
} Text;

static void add(Text *t, const char *s, size_t n) {
    if (n > NORF_MAX_ITEMS - t->count) { t->overflow = true; return; }
    if (t->count + n > t->capacity) {
        t->capacity = (t->count + n) * 2 + 32;
        t->data = xrealloc(t->data, t->capacity);
    }
    if (n) memcpy(t->data + t->count, s, n);
    t->count += n;
}

static void put(Text *t, const char *s) { add(t, s, strlen(s)); }

static void quoted(Text *t, ObjString *s) {
    put(t, "\"");
    for (size_t i = 0; i < s->length && !t->overflow; i++) {
        unsigned char c = (unsigned char)s->chars[i];
        switch (c) {
        case '\n': put(t, "\\n"); break;
        case '\t': put(t, "\\t"); break;
        case '\r': put(t, "\\r"); break;
        case '"': put(t, "\\\""); break;
        case '\\': put(t, "\\\\"); break;
        default:
            if (c < 32) {
                char hex[8];
                snprintf(hex, sizeof hex, "\\u%04x", (unsigned)c);
                put(t, hex);
            } else add(t, s->chars + i, 1);
        }
    }
    put(t, "\"");
}

static void format_value(Text *t, Value v, size_t depth) {
    char buf[128];
    if (IS_NIL(v)) put(t, "nil");
    else if (IS_BOOL(v)) put(t, AS_BOOL(v) ? "true" : "false");
    else if (IS_INT(v)) {
        snprintf(buf, sizeof buf, "%" PRId64, AS_INT(v));
        put(t, buf);
    } else if (IS_FLOAT(v)) {
        double f = AS_FLOAT(v);
        snprintf(buf, sizeof buf, "%.15g", f);
        if (isfinite(f) && strtod(buf, NULL) != f) {
            snprintf(buf, sizeof buf, "%.16g", f);
            if (strtod(buf, NULL) != f) snprintf(buf, sizeof buf, "%.17g", f);
        }
        put(t, buf);
        if (isfinite(f) && !strpbrk(buf, ".eE")) put(t, ".0");
    } else if (IS_STRING(v)) quoted(t, AS_STRING(v));
    else if (IS_MAP(v) && AS_MAP(v)->module) put(t, "<module>");
    else if (IS_LIST(v) || IS_MAP(v)) {
        bool list = IS_LIST(v);
        for (size_t i = 0; i < depth; i++) {
            if (t->path[i] == AS_OBJ(v)) { put(t, list ? "[...]" : "{...}"); return; }
        }
        if (depth == 64) { put(t, "..."); return; }
        t->path[depth] = AS_OBJ(v);
        put(t, list ? "[" : "{");
        size_t n = list ? AS_LIST(v)->count : AS_MAP(v)->count;
        for (size_t i = 0; i < n && !t->overflow; i++) {
            if (i) put(t, ", ");
            if (list) format_value(t, AS_LIST(v)->items[i], depth + 1);
            else {
                Entry e = AS_MAP(v)->entries[i];
                format_value(t, e.key, depth + 1);
                put(t, ": ");
                format_value(t, e.value, depth + 1);
            }
        }
        put(t, list ? "]" : "}");
    } else if (IS_RANGE(v)) {
        ObjRange *r = AS_RANGE(v);
        snprintf(buf, sizeof buf, "range(%" PRId64 ", %" PRId64 ", %" PRId64 ")",
                 r->start, r->stop, r->step);
        put(t, buf);
    } else {
        ObjString *name = NULL;
        if (OBJ_IS(v, OBJ_CLOSURE)) name = ((ObjClosure *)AS_OBJ(v))->function->name;
        if (OBJ_IS(v, OBJ_NATIVE)) name = ((ObjNative *)AS_OBJ(v))->name;
        put(t, "<func ");
        put(t, name ? name->chars : "?");
        put(t, ">");
    }
}

ObjString *value_string(VM *vm, Value v, bool repr) {
    if (IS_STRING(v) && !repr) return AS_STRING(v);
    Text t = {0};
    format_value(&t, v, 0);
    if (t.overflow) vm_error(vm, "string representation is too long");
    ObjString *result = string_copy(vm, t.overflow ? "" : t.data, t.overflow ? 0 : t.count);
    free(t.data);
    return result;
}
