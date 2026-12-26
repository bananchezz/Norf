#include "lib.h"

#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>

enum { MAX_DEPTH = 128 };

typedef struct {
    VM *vm;
    const char *start, *p, *end;
} Reader;

static bool json_error(Reader *r, const char *msg) {
    return vm_error(r->vm, "json.loads at byte %zu: %s", (size_t)(r->p - r->start), msg);
}

static bool take(Reader *r, char ch) {
    if (r->p == r->end || *r->p != ch) return false;
    r->p++;
    return true;
}

static void whitespace(Reader *r) {
    while (take(r, ' ') || take(r, '\n') || take(r, '\r') || take(r, '\t')) {}
}

static bool hex4(Reader *r, uint32_t *unit) {
    *unit = 0;
    for (int i = 0; i < 4; i++) {
        if (r->p == r->end) return json_error(r, "truncated Unicode escape");
        char c = *r->p++;
        *unit *= 16;
        if (c >= '0' && c <= '9') *unit += (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') *unit += (uint32_t)(10 + c - 'a');
        else if (c >= 'A' && c <= 'F') *unit += (uint32_t)(10 + c - 'A');
        else return json_error(r, "invalid Unicode escape");
    }
    return true;
}

static bool escape(Reader *r, Buffer *buf) {
    if (r->p == r->end) return json_error(r, "truncated escape");
    char c = *r->p++;
    switch (c) {
        case '"': case '\\': case '/': break;
        case 'b': c = '\b'; break;
        case 'f': c = '\f'; break;
        case 't': c = '\t'; break;
        case 'r': c = '\r'; break;
        case 'n': c = '\n'; break;
        case 'u': {
            uint32_t cp, low;
            if (!hex4(r, &cp)) return false;
            if (cp >= 0xd800 && cp <= 0xdbff) {
                if (!take(r, '\\') || !take(r, 'u'))
                    return json_error(r, "expected a low surrogate");
                if (!hex4(r, &low)) return false;
                if (low < 0xdc00 || low > 0xdfff)
                    return json_error(r, "invalid low surrogate");
                cp = 0x10000 + (cp - 0xd800) * 1024 + (low - 0xdc00);
            } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                return json_error(r, "unexpected low surrogate");
            }
            char bytes[4];
            size_t n = utf8_encode(cp, bytes);
            return buffer_add(r->vm, buf, bytes, n);
        }
        default: return json_error(r, "unknown escape");
    }
    return buffer_add(r->vm, buf, &c, 1);
}

static bool read_string(Reader *r, Value *out) {
    if (!take(r, '"')) return json_error(r, "expected string");
    Buffer buf = {0};
    while (r->p < r->end) {
        const char *start = r->p;
        while (r->p < r->end && (unsigned char)*r->p >= ' ' && *r->p != '\\' && *r->p != '"')
            r->p++;
        if (!buf.data && r->p < r->end && *r->p == '"') {
            *out = OBJ_VAL(string_copy(r->vm, start, (size_t)(r->p - start)));
            r->p++;
            return true;
        }
        if (!buffer_add(r->vm, &buf, start, (size_t)(r->p - start))) goto fail;
        if (take(r, '"')) return buffer_finish(r->vm, &buf, out);
        if (!take(r, '\\')) break;
        if (!escape(r, &buf)) goto fail;
    }
    json_error(r, "unterminated string or unescaped control character");
fail:
    free(buf.data);
    return false;
}

static bool digits(Reader *r) {
    const char *start = r->p;
    while (r->p < r->end && *r->p >= '0' && *r->p <= '9') r->p++;
    return r->p > start;
}

static bool read_number(Reader *r, Value *out) {
    const char *start = r->p;
    bool real = false;
    take(r, '-');
    if (!take(r, '0') && !digits(r)) return json_error(r, "expected a value");
    if (take(r, '.')) {
        real = true;
        if (!digits(r)) return json_error(r, "expected a fractional part");
    }
    if (take(r, 'e') || take(r, 'E')) {
        real = true;
        if (!take(r, '-')) take(r, '+');
        if (!digits(r)) return json_error(r, "expected an exponent");
    }
    /* The source string is NUL terminated. Verify that libc consumed
       exactly the token accepted by the JSON grammar. */
    char *end;
    errno = 0;
    if (real) {
        double f = strtod(start, &end);
        if (!isfinite(f)) return json_error(r, "number out of range");
        *out = FLOAT_VAL(f);
    } else {
        // The grammar above already verified every digit. Up to 18 digits
        // fit in int64_t irrespective of sign, so no libc range check is needed.
        const char *p = start + (*start == '-');
        if (r->p - p <= 18) {
            int64_t n = 0;
            while (p < r->p) n = n * 10 + (*p++ - '0');
            *out = INT_VAL(*start == '-' ? -n : n);
            return true;
        }
        intmax_t n = strtoimax(start, &end, 10);
        if (errno == ERANGE || n > INT64_MAX || n < INT64_MIN)
            return json_error(r, "integer out of range");
        *out = INT_VAL((int64_t)n);
    }
    return end == r->p || json_error(r, "invalid number");
}

static bool read_value(Reader *r, int depth, Value *out) {
    whitespace(r);
    if (r->p == r->end) return json_error(r, "expected a value");
    if (*r->p == '"') return read_string(r, out);
    if (*r->p == '{' || *r->p == '[') {
        if (depth >= MAX_DEPTH) return json_error(r, "too deeply nested");
        bool object = *r->p++ == '{';
        char closing = object ? '}' : ']';
        ObjMap *map = object ? map_new(r->vm) : NULL;
        ObjList *list = object ? NULL : list_new(r->vm);
        *out = object ? OBJ_VAL(map) : OBJ_VAL(list);
        whitespace(r);
        if (take(r, closing)) return true;
        do {
            Value key = NIL_VAL, item = NIL_VAL;
            if (object) {
                whitespace(r);
                if (!read_string(r, &key)) return false;
                whitespace(r);
                if (!take(r, ':')) return json_error(r, "expected ':'");
            }
            if (!read_value(r, depth + 1, &item)) return false;
            if (object) {
                if (!map_set(map, key, item)) return json_error(r, "invalid key");
            } else {
                list_push(list, item);
            }
            whitespace(r);
            if (take(r, closing)) return true;
        } while (take(r, ','));
        return json_error(r, "expected ',' or closing delimiter");
    }
    if (*r->p == 'n' || *r->p == 'f' || *r->p == 't') {
        char c = *r->p;
        const char *literal = c == 'n' ? "null" : c == 'f' ? "false" : "true";
        while (*literal)
            if (!take(r, *literal++)) return json_error(r, "invalid literal");
        *out = c == 'n' ? NIL_VAL : BOOL_VAL(c == 't');
        return true;
    }
    return read_number(r, out);
}

NATIVE(json_loads) {
    CHECK_ARGS("json.loads", 1, 1);
    if (!IS_STRING(args[0])) return vm_error(vm, "json.loads expects a string");
    ObjString *s = AS_STRING(args[0]);
    Reader r = {vm, s->chars, s->chars, s->chars + s->length};
    if (!read_value(&r, 0, out)) return false;
    whitespace(&r);
    return r.p == r.end || json_error(&r, "trailing data");
}

typedef struct {
    VM *vm;
    Buffer buf;
    Obj *ancestors[MAX_DEPTH];
} Writer;

static bool put(Writer *w, const char *text) {
    return buffer_add(w->vm, &w->buf, text, strlen(text));
}

static bool write_string(Writer *w, ObjString *s) {
    if (!put(w, "\"")) return false;
    size_t start = 0;
    for (size_t i = 0; i < s->length; i++) {
        unsigned char c = (unsigned char)s->chars[i];
        if (c >= ' ' && c != '"' && c != '\\') continue;
        if (!buffer_add(w->vm, &w->buf, s->chars + start, i - start)) return false;
        start = i + 1;
        char esc[7];
        switch (c) {
            case '"': case '\\':
                esc[0] = '\\'; esc[1] = (char)c; esc[2] = '\0'; break;
            case '\n': strcpy(esc, "\\n"); break;
            case '\t': strcpy(esc, "\\t"); break;
            case '\r': strcpy(esc, "\\r"); break;
            default: snprintf(esc, sizeof esc, "\\u%04x", (unsigned)c); break;
        }
        if (!put(w, esc)) return false;
    }
    return buffer_add(w->vm, &w->buf, s->chars + start, s->length - start) && put(w, "\"");
}

static bool write_value(Writer *w, Value v, int depth) {
    if (IS_NIL(v)) return put(w, "null");
    if (IS_BOOL(v)) return put(w, AS_BOOL(v) ? "true" : "false");
    char number[64];
    if (IS_INT(v)) {
        // Unsigned magnitude handles INT64_MIN without signed overflow.
        uint64_t n = (uint64_t)AS_INT(v);
        if (AS_INT(v) < 0) n = 0 - n;
        char *end = number + sizeof number;
        char *next = end;
        do {
            *--next = (char)('0' + n % 10);
            n /= 10;
        } while (n);
        if (AS_INT(v) < 0) *--next = '-';
        return buffer_add(w->vm, &w->buf, next, (size_t)(end - next));
    }
    if (IS_FLOAT(v)) {
        double n = AS_FLOAT(v);
        if (!isfinite(n)) return vm_error(w->vm, "json.dumps requires finite numbers");
        snprintf(number, sizeof number, "%.17g", n);
        if (!strpbrk(number, ".eE")) strcat(number, ".0");
        return put(w, number);
    }
    if (IS_STRING(v)) return write_string(w, AS_STRING(v));
    bool object = IS_MAP(v) && !AS_MAP(v)->module;
    if (!object && !IS_LIST(v))
        return vm_error(w->vm, "cannot encode %s as JSON", value_type(v));
    if (depth >= MAX_DEPTH) return vm_error(w->vm, "json.dumps: too deeply nested");
    for (int i = 0; i < depth; i++)
        if (w->ancestors[i] == AS_OBJ(v)) return vm_error(w->vm, "json.dumps: cycle detected");
    w->ancestors[depth] = AS_OBJ(v);
    if (!put(w, object ? "{" : "[")) return false;
    size_t count = object ? AS_MAP(v)->count : AS_LIST(v)->count;
    for (size_t i = 0; i < count; i++) {
        if (i && !put(w, ",")) return false;
        Value item;
        if (object) {
            Entry entry = AS_MAP(v)->entries[i];
            if (!IS_STRING(entry.key)) return vm_error(w->vm, "JSON object keys must be strings");
            if (!write_string(w, AS_STRING(entry.key)) || !put(w, ":")) return false;
            item = entry.value;
        } else {
            item = AS_LIST(v)->items[i];
        }
        if (!write_value(w, item, depth + 1)) return false;
    }
    return put(w, object ? "}" : "]");
}

NATIVE(json_dumps) {
    CHECK_ARGS("json.dumps", 1, 1);
    Writer w = {.vm = vm};
    if (write_value(&w, args[0], 0)) return buffer_finish(vm, &w.buf, out);
    free(w.buf.data);
    return false;
}
