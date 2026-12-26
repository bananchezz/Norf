#include "lib.h"

#include <math.h>

static bool require_iterable(VM *vm, Value v) {
    return is_iterable(v) || vm_error(vm, "%s is not iterable", value_type(v));
}

static NATIVE(n_list) {
    CHECK_ARGS("list", 0, 1);
    ObjList *list = argc ? collect_iterable(vm, args[0]) : list_new(vm);
    if (!list) return false;
    *out = OBJ_VAL(list);
    return true;
}

static NATIVE(n_dict) {
    CHECK_ARGS("dict", 0, 1);
    ObjMap *map = map_new(vm);
    if (argc && IS_MAP(args[0]) && !AS_MAP(args[0])->module) {
        ObjMap *src = AS_MAP(args[0]);
        for (size_t i = 0; i < src->count; i++)
            map_set(map, src->entries[i].key, src->entries[i].value);
    } else if (argc) {
        if (!require_iterable(vm, args[0])) return false;
        size_t pos = 0;
        Value item;
        while (iter_next(vm, args[0], &pos, &item)) {
            if (!IS_LIST(item) || AS_LIST(item)->count != 2)
                return vm_error(vm, "dict expects [key, value] pairs");
            Value *pair = AS_LIST(item)->items;
            if (!map_set(map, pair[0], pair[1])) return vm_error(vm, "dict: invalid key");
        }
    }
    *out = OBJ_VAL(map);
    return true;
}

static NATIVE(n_sum) {
    CHECK_ARGS("sum", 1, 2);
    if (!require_iterable(vm, args[0])) return false;
    Value acc = argc == 2 ? args[1] : INT_VAL(0);
    if (!IS_NUMBER(acc)) return vm_error(vm, "sum expects a numeric start value");
    if (IS_RANGE(args[0]) && IS_INT(acc)) {
        ObjRange *r = AS_RANGE(args[0]);
        int64_t total = AS_INT(acc);
        // Keep overflow checks at every step, including for descending ranges.
        for (size_t i = 0; i < r->count; i++) {
            if (!int_add(total, AS_INT(range_at(r, i)), &total))
                return vm_error(vm, "sum: integer overflow");
        }
        *out = INT_VAL(total);
        return true;
    }
    size_t pos = 0;
    if (IS_LIST(args[0]) && IS_INT(acc)) {
        ObjList *l = AS_LIST(args[0]);
        while (pos < l->count && IS_INT(l->items[pos])) {
            if (!int_add(AS_INT(acc), AS_INT(l->items[pos]), &acc.as.integer))
                return vm_error(vm, "sum: integer overflow");
            pos++;
        }
    }
    Value item;
    while (iter_next(vm, args[0], &pos, &item)) {
        if (!IS_NUMBER(item)) return vm_error(vm, "sum expects numbers, got %s", value_type(item));
        if (IS_INT(acc) && IS_INT(item)) {
            int64_t next;
            if (!int_add(AS_INT(acc), AS_INT(item), &next))
                return vm_error(vm, "sum: integer overflow");
            acc = INT_VAL(next);
        } else {
            double next = AS_NUMBER(acc) + AS_NUMBER(item);
            if (!isfinite(next)) return vm_error(vm, "sum: result out of range");
            acc = FLOAT_VAL(next);
        }
    }
    *out = acc;
    return true;
}

static bool extreme(VM *vm, int argc, Value *args, Value *out, bool maximum) {
    const char *name = maximum ? "max" : "min";
    if (!argc) return vm_error(vm, "%s expects one or more arguments", name);
    size_t pos = 0;
    Value best, item;
    if (argc == 1) {
        if (!require_iterable(vm, args[0])) return false;
        if (IS_RANGE(args[0]) && AS_RANGE(args[0])->count) {
            ObjRange *r = AS_RANGE(args[0]);
            *out = range_at(r, maximum == (r->step > 0) ? r->count - 1 : 0);
            return true;
        }
        if (!iter_next(vm, args[0], &pos, &best)) return vm_error(vm, "%s: empty iterable", name);
    } else {
        best = args[pos++];
    }
    for (;;) {
        if (argc == 1) {
            if (!iter_next(vm, args[0], &pos, &item)) break;
        } else {
            if (pos == (size_t)argc) break;
            item = args[pos++];
        }
        int order;
        if (!value_compare(item, best, &order))
            return vm_error(vm, "%s: cannot compare %s with %s", name, value_type(item), value_type(best));
        if (maximum ? order > 0 : order < 0) best = item;
    }
    *out = best;
    return true;
}

NATIVE(lib_min) {
    (void)self;
    return extreme(vm, argc, args, out, false);
}

NATIVE(lib_max) {
    (void)self;
    return extreme(vm, argc, args, out, true);
}

static bool truth_test(VM *vm, Value source, Value *out, bool all) {
    if (!require_iterable(vm, source)) return false;
    if (IS_STRING(source)) {
        *out = BOOL_VAL(all || AS_STRING(source)->count);
        return true;
    }
    size_t pos = 0;
    Value item;
    while (iter_next(vm, source, &pos, &item)) {
        if (is_truthy(item) != all) {
            *out = BOOL_VAL(!all);
            return true;
        }
    }
    *out = BOOL_VAL(all);
    return true;
}

static NATIVE(n_any) {
    CHECK_ARGS("any", 1, 1);
    return truth_test(vm, args[0], out, false);
}

static NATIVE(n_all) {
    CHECK_ARGS("all", 1, 1);
    return truth_test(vm, args[0], out, true);
}

static Value make_pair(VM *vm, Value a, Value b) {
    ObjList *pair = list_new(vm);
    list_push(pair, a);
    list_push(pair, b);
    return OBJ_VAL(pair);
}

static NATIVE(n_enumerate) {
    CHECK_ARGS("enumerate", 1, 2);
    if (!require_iterable(vm, args[0])) return false;
    if (argc == 2 && !IS_INT(args[1])) return vm_error(vm, "enumerate expects an integer start");
    int64_t start = argc == 2 ? AS_INT(args[1]) : 0;
    size_t count = iterable_length(args[0]);
    if (count > NORF_MAX_ITEMS) return vm_error(vm, "enumerate result is too large");
    if (count && start > INT64_MAX - (int64_t)(count - 1))
        return vm_error(vm, "enumerate: integer overflow");
    ObjList *list = list_new(vm);
    Value item;
    size_t pos = 0;
    while (iter_next(vm, args[0], &pos, &item)) {
        Value index = INT_VAL(start + (int64_t)list->count);
        list_push(list, make_pair(vm, index, item));
    }
    *out = OBJ_VAL(list);
    return true;
}

static NATIVE(n_zip) {
    (void)self;
    size_t count = SIZE_MAX;
    for (int i = 0; i < argc; i++) {
        if (!require_iterable(vm, args[i])) return false;
        size_t n = iterable_length(args[i]);
        if (n < count) count = n;
    }
    ObjList *list = list_new(vm);
    *out = OBJ_VAL(list);
    if (!argc || !count) return true;
    if (count > NORF_MAX_ITEMS / (size_t)argc) return vm_error(vm, "zip result is too large");
    size_t *positions = xrealloc(NULL, (size_t)argc * sizeof *positions);
    memset(positions, 0, (size_t)argc * sizeof *positions);
    for (size_t j = 0; j < count; j++) {
        ObjList *row = list_new(vm);
        for (int i = 0; i < argc; i++) {
            Value value;
            iter_next(vm, args[i], positions + i, &value);
            list_push(row, value);
        }
        list_push(list, OBJ_VAL(row));
    }
    free(positions);
    return true;
}

static void reverse(ObjList *list) {
    for (size_t i = 0; i < list->count / 2; i++) {
        size_t j = list->count - i - 1;
        Value tmp = list->items[i];
        list->items[i] = list->items[j];
        list->items[j] = tmp;
    }
}

static NATIVE(n_reverse) {
    if (IS_NIL(self)) {
        CHECK_ARGS("reversed", 1, 1);
        if (!n_list(vm, self, argc, args, out)) return false;
        reverse(AS_LIST(*out));
    } else {
        CHECK_ARGS("reverse", 0, 0);
        reverse(AS_LIST(self));
        *out = NIL_VAL;
    }
    return true;
}

/* Validate all elements before mutation. The merge takes the earlier
   element on ties to preserve order in both sort directions. */
static void merge_sort(Value *items, size_t count, Value *tmp, bool descending) {
    if (count < 2) return;
    size_t mid = count / 2;
    merge_sort(items, mid, tmp, descending);
    merge_sort(items + mid, count - mid, tmp, descending);
    size_t left = 0, right = mid;
    for (size_t i = 0; i < count; i++) {
        int cmp = 0;
        if (left < mid && right < count) value_compare(items[left], items[right], &cmp);
        if (left < mid && (right == count || (descending ? cmp >= 0 : cmp <= 0)))
            tmp[i] = items[left++];
        else
            tmp[i] = items[right++];
    }
    memcpy(items, tmp, count * sizeof *tmp);
}

static NATIVE(n_sort) {
    ObjList *list;
    if (IS_NIL(self)) {
        CHECK_ARGS("sorted", 1, 2);
        if (!n_list(vm, self, 1, args, out)) return false;
        list = AS_LIST(*out);
        args++; argc--;
    } else {
        CHECK_ARGS("sort", 0, 1);
        list = AS_LIST(self);
        *out = NIL_VAL;
    }
    if (argc && !IS_BOOL(args[0])) return vm_error(vm, "sort reverse flag must be bool");
    if (list->count < 2) return true;
    for (size_t i = 1; i < list->count; i++) {
        int cmp;
        if (!value_compare(list->items[0], list->items[i], &cmp))
            return vm_error(vm, "sort expects numbers or strings of comparable types");
    }
    Value *tmp = xrealloc(NULL, list->count * sizeof *tmp);
    merge_sort(list->items, list->count, tmp, argc && AS_BOOL(args[0]));
    free(tmp);
    return true;
}

static NATIVE(n_append) {
    if (IS_NIL(self)) {
        CHECK_ARGS("append", 2, 2);
        if (!IS_LIST(args[0])) return vm_error(vm, "append expects a list");
        self = *args++;
        *out = self;
    } else {
        CHECK_ARGS("append", 1, 1);
        *out = NIL_VAL;
    }
    if (AS_LIST(self)->count >= NORF_MAX_ITEMS) return vm_error(vm, "list is too large");
    list_push(AS_LIST(self), args[0]);
    return true;
}

static NATIVE(n_extend) {
    CHECK_ARGS("extend", 1, 1);
    if (!require_iterable(vm, args[0])) return false;
    ObjList *list = AS_LIST(self);
    /* Capture the original length so extending a list by itself terminates. */
    size_t count = iterable_length(args[0]), pos = 0;
    if (count > NORF_MAX_ITEMS - list->count) return vm_error(vm, "list is too large");
    for (size_t i = 0; i < count; i++) {
        Value item;
        iter_next(vm, args[0], &pos, &item);
        list_push(list, item);
    }
    *out = NIL_VAL;
    return true;
}

static NATIVE(n_insert) {
    CHECK_ARGS("insert", 2, 2);
    ObjList *list = AS_LIST(self);
    if (!IS_INT(args[0])) return vm_error(vm, "insert expects an integer index");
    if (list->count >= NORF_MAX_ITEMS) return vm_error(vm, "list is too large");
    int64_t index = AS_INT(args[0]);
    size_t n = list->count;
    if (index < 0) index += (int64_t)n;
    size_t i = index < 0 ? 0 : (uint64_t)index > n ? n : (size_t)index;
    list_push(list, NIL_VAL);
    memmove(list->items + i + 1, list->items + i, (n - i) * sizeof(Value));
    list->items[i] = args[1];
    *out = NIL_VAL;
    return true;
}

static void erase(ObjList *list, size_t i) {
    list->count--;
    memmove(list->items + i, list->items + i + 1, (list->count - i) * sizeof(Value));
}

static NATIVE(n_pop) {
    if (IS_NIL(self)) {
        CHECK_ARGS("pop", 1, 2);
        if (!IS_LIST(args[0])) return vm_error(vm, "pop expects a list");
        self = *args++; argc--;
    } else {
        CHECK_ARGS("pop", 0, 1);
    }
    ObjList *list = AS_LIST(self);
    if (argc && !IS_INT(args[0])) return vm_error(vm, "pop expects an integer index");
    int64_t i = argc ? AS_INT(args[0]) : -1;
    if (i < 0) i += (int64_t)list->count;
    if (i < 0 || (uint64_t)i >= list->count) return vm_error(vm, "pop: index out of bounds");
    *out = list->items[i];
    erase(list, (size_t)i);
    return true;
}

static NATIVE(n_index) {
    CHECK_ARGS("index", 1, 1);
    ObjList *list = AS_LIST(self);
    *out = INT_VAL(-1);
    for (size_t i = 0; i < list->count; i++) {
        if (!values_equal(list->items[i], args[0])) continue;
        *out = INT_VAL((int64_t)i);
        break;
    }
    return true;
}

static NATIVE(n_remove) {
    CHECK_ARGS("remove", 1, 1);
    Value index;
    if (!n_index(vm, self, 1, args, &index)) return false;
    if (AS_INT(index) < 0) return vm_error(vm, "remove: value not in list");
    erase(AS_LIST(self), (size_t)AS_INT(index));
    *out = NIL_VAL;
    return true;
}

static NATIVE(n_count) {
    CHECK_ARGS("count", 1, 1);
    ObjList *list = AS_LIST(self);
    int64_t count = 0;
    if (IS_STRING(args[0])) {
        ObjString *needle = AS_STRING(args[0]);
        for (size_t i = 0; i < list->count; i++) {
            Value v = list->items[i];
            if (!IS_STRING(v)) continue;
            ObjString *s = AS_STRING(v);
            if (s == needle || (s->length == needle->length &&
                !memcmp(s->chars, needle->chars, needle->length))) count++;
        }
    } else {
        for (size_t i = 0; i < list->count; i++)
            if (values_equal(list->items[i], args[0])) count++;
    }
    *out = INT_VAL(count);
    return true;
}

static NATIVE(n_copy) {
    CHECK_ARGS("copy", 0, 0);
    if (IS_MAP(self)) return n_dict(vm, NIL_VAL, 1, &self, out);
    return n_list(vm, NIL_VAL, 1, &self, out);
}

static NATIVE(n_clear) {
    CHECK_ARGS("clear", 0, 0);
    if (IS_MAP(self)) map_clear(AS_MAP(self));
    else AS_LIST(self)->count = 0;
    *out = NIL_VAL;
    return true;
}

static NATIVE(n_get) {
    CHECK_ARGS("get", 1, 2);
    if (!value_key(args[0])) return vm_error(vm, "get: invalid dictionary key");
    if (!map_get(AS_MAP(self), args[0], out))
        *out = argc == 2 ? args[1] : NIL_VAL;
    return true;
}

static NATIVE(n_map_pop) {
    CHECK_ARGS("pop", 1, 2);
    if (!value_key(args[0])) return vm_error(vm, "pop: invalid dictionary key");
    if (map_get(AS_MAP(self), args[0], out)) {
        map_delete(AS_MAP(self), args[0]);
    } else if (argc == 2) *out = args[1];
    else return vm_error(vm, "pop: missing dictionary key");
    return true;
}

static NATIVE(n_update) {
    CHECK_ARGS("update", 1, 1);
    if (!IS_MAP(args[0]) || AS_MAP(args[0])->module)
        return vm_error(vm, "update expects a dictionary");
    ObjMap *dst = AS_MAP(self), *src = AS_MAP(args[0]);
    for (size_t i = 0; i < src->count; i++)
        if (!map_set(dst, src->entries[i].key, src->entries[i].value))
            return vm_error(vm, "dictionary is too large");
    *out = NIL_VAL;
    return true;
}

static NATIVE(n_keys) {
    CHECK_ARGS("keys", 0, 0);
    return n_list(vm, NIL_VAL, 1, &self, out);
}

static NATIVE(n_values) {
    CHECK_ARGS("values", 0, 0);
    ObjMap *map = AS_MAP(self);
    ObjList *list = list_new(vm);
    for (size_t i = 0; i < map->count; i++) list_push(list, map->entries[i].value);
    *out = OBJ_VAL(list);
    return true;
}

static NATIVE(n_items) {
    CHECK_ARGS("items", 0, 0);
    ObjMap *map = AS_MAP(self);
    ObjList *list = list_new(vm);
    for (size_t i = 0; i < map->count; i++)
        list_push(list, make_pair(vm, map->entries[i].key, map->entries[i].value));
    *out = OBJ_VAL(list);
    return true;
}

void bind_collections(VM *vm, ObjMap *map) {
    static const Binding globals[] = {
        {"list", n_list}, {"dict", n_dict}, {"sum", n_sum}, {"min", lib_min},
        {"max", lib_max}, {"any", n_any}, {"all", n_all}, {"zip", n_zip},
        {"enumerate", n_enumerate}, {"sorted", n_sort}, {"reversed", n_reverse},
        {"append", n_append}, {"pop", n_pop}, {NULL, NULL}
    };
    bind_all(vm, map, globals);
}

NativeFn stdlib_method(Value receiver, ObjString *name) {
    static const Binding lists[] = {
        {"append", n_append}, {"extend", n_extend}, {"insert", n_insert},
        {"pop", n_pop}, {"remove", n_remove}, {"clear", n_clear},
        {"reverse", n_reverse}, {"sort", n_sort}, {"copy", n_copy},
        {"count", n_count}, {"index", n_index}, {NULL, NULL}
    };
    static const Binding dicts[] = {
        {"get", n_get}, {"keys", n_keys}, {"values", n_values},
        {"items", n_items}, {"pop", n_map_pop}, {"clear", n_clear},
        {"copy", n_copy}, {"update", n_update}, {NULL, NULL}
    };
    const Binding *methods;
    if (IS_LIST(receiver)) methods = lists;
    else if (IS_MAP(receiver) && !AS_MAP(receiver)->module) methods = dicts;
    else if (IS_STRING(receiver)) methods = string_methods;
    else return NULL;
    for (; methods->name; methods++)
        if (string_is(name, methods->name)) return methods->fn;
    return NULL;
}
