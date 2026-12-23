#include "lib.h"

#include <wctype.h>

/* String methods are also callable as strings.name(text, ...). */
#define STRING_ARGS(name, lo, hi) do { \
    if (IS_NIL(self) && argc) { self = *args++; argc--; } \
    if (!IS_STRING(self)) return vm_error(vm, "%s expects a string", name); \
    CHECK_ARGS(name, lo, hi); \
} while (0)

static bool space(uint32_t cp) {
    return (cp >= 9 && cp <= 13) || (cp >= 28 && cp <= 32) || cp == 0x85 || cp == 0xa0 ||
           cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200a) || cp == 0x2028 ||
           cp == 0x2029 || cp == 0x202f || cp == 0x205f || cp == 0x3000;
}

static uint32_t case_of(uint32_t cp, bool upper) {
    /* Keep basic ASCII and Cyrillic predictable even with the C locale. */
    if ((cp >= 'a' && cp <= 'z') || (cp >= 0x430 && cp <= 0x44f))
        return upper ? cp - 32 : cp;
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 0x410 && cp <= 0x42f))
        return upper ? cp : cp + 32;
    if (cp >= 0x450 && cp <= 0x45f) return upper ? cp - 80 : cp;
    if (cp >= 0x400 && cp <= 0x40f) return upper ? cp : cp + 80;
#if WINT_MAX < UINT32_MAX
    if (cp > WINT_MAX) return cp;
#endif
    wint_t v = upper ? towupper((wint_t)cp) : towlower((wint_t)cp);
    return v == WEOF ? cp : (uint32_t)v;
}

static bool change_case(VM *vm, ObjString *s, bool upper, Value *out) {
    Buffer buf = {0};
    for (size_t i = 0; i < s->length;) {
        uint32_t cp;
        size_t n = utf8_decode(s->chars + i, s->length - i, &cp);
        char bytes[4];
        size_t length = n ? utf8_encode(case_of(cp, upper), bytes) : 0;
        if (!length) {
            free(buf.data);
            return vm_error(vm, "invalid Unicode character");
        }
        i += n;
        if (!buffer_add(vm, &buf, bytes, length)) {
            free(buf.data);
            return false;
        }
    }
    return buffer_finish(vm, &buf, out);
}

static NATIVE(s_upper) {
    STRING_ARGS("upper", 0, 0);
    return change_case(vm, AS_STRING(self), true, out);
}

static NATIVE(s_lower) {
    STRING_ARGS("lower", 0, 0);
    return change_case(vm, AS_STRING(self), false, out);
}

static NATIVE(s_strip) {
    STRING_ARGS("strip", 0, 0);
    ObjString *s = AS_STRING(self);
    size_t start = 0, end = 0;
    for (size_t i = 0; i < s->length;) {
        uint32_t cp;
        size_t n = utf8_decode(s->chars + i, s->length - i, &cp);
        if (!n) return vm_error(vm, "invalid UTF-8");
        if (!space(cp)) {
            if (!end) start = i;
            end = i + n;
        }
        i += n;
    }
    *out = OBJ_VAL(string_copy(vm, s->chars + start, end - start));
    return true;
}

/* Substrings can contain NUL. UTF-8 continuation bytes cannot start
   a match, so scanning bytes is sufficient for nonempty patterns. */
static size_t locate(ObjString *s, ObjString *part, size_t pos) {
    if (!part->length) return pos;
    while (s->length - pos >= part->length) {
        const char *hit = memchr(s->chars + pos, part->chars[0], s->length - pos - part->length + 1);
        if (!hit) break;
        if (!memcmp(hit, part->chars, part->length)) return (size_t)(hit - s->chars);
        pos = (size_t)(hit - s->chars) + 1;
    }
    return SIZE_MAX;
}

static NATIVE(s_find) {
    STRING_ARGS("find", 1, 1);
    if (!IS_STRING(args[0])) return vm_error(vm, "find expects a substring");
    ObjString *s = AS_STRING(self);
    size_t pos = locate(s, AS_STRING(args[0]), 0);
    int64_t index = -1;
    if (pos != SIZE_MAX) {
        index = 0;
        for (size_t i = 0; i < pos; i++) index += (s->chars[i] & 0xc0) != 0x80;
    }
    *out = INT_VAL(index);
    return true;
}

static NATIVE(s_count) {
    STRING_ARGS("count", 1, 1);
    if (!IS_STRING(args[0])) return vm_error(vm, "count expects a substring");
    ObjString *s = AS_STRING(self), *part = AS_STRING(args[0]);
    int64_t count = 0;
    if (!part->length) count = (int64_t)s->count + 1;
    else {
        size_t pos = 0;
        while ((pos = locate(s, part, pos)) != SIZE_MAX) {
            count++;
            pos += part->length;
        }
    }
    *out = INT_VAL(count);
    return true;
}

static NATIVE(s_contains) {
    STRING_ARGS("contains", 1, 1);
    if (!IS_STRING(args[0])) return vm_error(vm, "contains expects a substring");
    *out = BOOL_VAL(locate(AS_STRING(self), AS_STRING(args[0]), 0) != SIZE_MAX);
    return true;
}

static NATIVE(s_startswith) {
    STRING_ARGS("startswith", 1, 1);
    if (!IS_STRING(args[0])) return vm_error(vm, "startswith expects a prefix");
    ObjString *s = AS_STRING(self), *part = AS_STRING(args[0]);
    *out = BOOL_VAL(s->length >= part->length && !memcmp(s->chars, part->chars, part->length));
    return true;
}

static NATIVE(s_endswith) {
    STRING_ARGS("endswith", 1, 1);
    if (!IS_STRING(args[0])) return vm_error(vm, "endswith expects a suffix");
    ObjString *s = AS_STRING(self), *part = AS_STRING(args[0]);
    *out = BOOL_VAL(s->length >= part->length &&
                    !memcmp(s->chars + (s->length - part->length), part->chars, part->length));
    return true;
}

static NATIVE(s_split) {
    STRING_ARGS("split", 0, 1);
    ObjString *s = AS_STRING(self);
    ObjList *parts = list_new(vm);
    size_t start = 0;
    if (argc && !IS_NIL(args[0])) {
        if (!IS_STRING(args[0]) || !AS_STRING(args[0])->length)
            return vm_error(vm, "split separator must be a nonempty string");
        ObjString *sep = AS_STRING(args[0]);
        size_t pos;
        while ((pos = locate(s, sep, start)) != SIZE_MAX) {
            list_push(parts, OBJ_VAL(string_copy(vm, s->chars + start, pos - start)));
            start = pos + sep->length;
        }
        if (parts->count >= NORF_MAX_ITEMS) return vm_error(vm, "split result is too large");
    } else {
        for (size_t i = 0; i < s->length;) {
            uint32_t cp;
            size_t n = utf8_decode(s->chars + i, s->length - i, &cp);
            if (!n) return vm_error(vm, "invalid UTF-8");
            if (space(cp)) {
                if (start < i)
                    list_push(parts, OBJ_VAL(string_copy(vm, s->chars + start, i - start)));
                start = i + n;
            }
            i += n;
        }
    }
    if (start < s->length || (argc && !IS_NIL(args[0])))
        list_push(parts, OBJ_VAL(string_copy(vm, s->chars + start, s->length - start)));
    *out = OBJ_VAL(parts);
    return true;
}

static NATIVE(s_join) {
    STRING_ARGS("join", 1, 1);
    if (!is_iterable(args[0])) return vm_error(vm, "join expects an iterable of strings");
    ObjString *sep = AS_STRING(self);
    Buffer buf = {0};
    size_t pos = 0;
    /* A string iterates by code point. Avoid allocating one ObjString
       per character, since native calls hold the collector. */
    if (IS_STRING(args[0])) {
        ObjString *s = AS_STRING(args[0]);
        if (!sep->length || s->count < 2) {
            *out = args[0];
            return true;
        }
        if ((s->count - 1) > (NORF_MAX_ITEMS - s->length) / sep->length)
            return vm_error(vm, "join result is too large");
        while (pos < s->length) {
            size_t start = pos++;
            while (pos < s->length && (s->chars[pos] & 0xc0) == 0x80) pos++;
            if ((start && !buffer_add(vm, &buf, sep->chars, sep->length)) ||
                !buffer_add(vm, &buf, s->chars + start, pos - start)) {
                free(buf.data);
                return false;
            }
        }
        return buffer_finish(vm, &buf, out);
    }
    bool first = true;
    Value item;
    while (iter_next(vm, args[0], &pos, &item)) {
        if (!IS_STRING(item)) {
            free(buf.data);
            return vm_error(vm, "join: expected string, got %s", value_type(item));
        }
        if ((!first && !buffer_add(vm, &buf, sep->chars, sep->length)) ||
            !buffer_add(vm, &buf, AS_STRING(item)->chars, AS_STRING(item)->length)) {
            free(buf.data);
            return false;
        }
        first = false;
    }
    return buffer_finish(vm, &buf, out);
}

static NATIVE(s_replace) {
    STRING_ARGS("replace", 2, 2);
    if (!IS_STRING(args[0]) || !IS_STRING(args[1]))
        return vm_error(vm, "replace expects two strings");
    ObjString *s = AS_STRING(self), *old = AS_STRING(args[0]), *replacement = AS_STRING(args[1]);
    Buffer buf = {0};
    size_t start = 0, search = 0, pos;
    while ((pos = locate(s, old, search)) != SIZE_MAX) {
        if (!buffer_add(vm, &buf, s->chars + start, pos - start) ||
            !buffer_add(vm, &buf, replacement->chars, replacement->length)) goto fail;
        start = search = pos + old->length;
        if (!old->length) {
            if (pos == s->length) break;
            do { search++; } while (search < s->length && (s->chars[search] & 0xc0) == 0x80);
        }
    }
    if (!buffer_add(vm, &buf, s->chars + start, s->length - start)) goto fail;
    return buffer_finish(vm, &buf, out);
fail:
    free(buf.data);
    return false;
}

const Binding string_methods[] = {
    {"upper", s_upper}, {"lower", s_lower}, {"strip", s_strip}, {"split", s_split},
    {"join", s_join}, {"find", s_find}, {"replace", s_replace}, {"count", s_count},
    {"startswith", s_startswith}, {"endswith", s_endswith}, {"contains", s_contains},
    {NULL, NULL}
};
