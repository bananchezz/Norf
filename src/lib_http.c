#include "lib.h"

static bool plain(Value v) {
    return IS_STRING(v) && !memchr(AS_STRING(v)->chars, 0, AS_STRING(v)->length);
}

static bool ascii_token(const char *s) {
    if (!*s) return false;
    for (; *s; s++) {
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') ||
            (*s >= '0' && *s <= '9') || *s == '-' || *s == '_') continue;
        return false;
    }
    return true;
}

static bool header_is(const char *name, const char *lower) {
    for (; *name; name++, lower++) {
        char c = *name;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 'a' - 'A');
        if (c != *lower) return false;
    }
    return !*lower;
}

static bool send_request(VM *vm, const char *method, Value url, Value options,
                         Value body, bool async, Value *out) {
    if (!plain(url) || !ascii_token(method)) return vm_error(vm, "http: invalid URL or method");
    const char *u = AS_STRING(url)->chars;
    if ((strncmp(u, "https://", 8) && strncmp(u, "http://", 7)) || strpbrk(u, "\r\n\t "))
        return vm_error(vm, "http: expected http:// or https:// URL");
    const char *authority = strstr(u, "://") + 3;
    size_t host = strcspn(authority, "/?#");
    if (!host || memchr(authority, '@', host)) return vm_error(vm, "http: invalid host or embedded credentials");
    HttpRequest request = {.method = method, .url = u, .timeout = 15};
    size_t size = strlen(method) + AS_STRING(url)->length;
    if (!IS_NIL(options)) {
        if (!IS_MAP(options) || AS_MAP(options)->module) return vm_error(vm, "http: expected options dict");
        ObjMap *opts = AS_MAP(options);
        for (size_t i = 0; i < opts->count; i++) {
            Entry item = opts->entries[i];
            if (!plain(item.key)) return vm_error(vm, "http: expected string option");
            ObjString *key = AS_STRING(item.key);
            Value v = item.value;
            if (string_is(key, "timeout")) {
                if (!IS_INT(v) || AS_INT(v) < 1 || AS_INT(v) > 300)
                    return vm_error(vm, "http: timeout must be 1..300 seconds");
                request.timeout = (long)AS_INT(v);
            } else if (string_is(key, "body") && IS_NIL(body)) {
                body = v;
            } else if (string_is(key, "headers")) {
                if (!IS_MAP(v) || AS_MAP(v)->module) return vm_error(vm, "http: expected headers dict");
                ObjMap *headers = request.headers = AS_MAP(v);
                if (headers->count > 256) return vm_error(vm, "http: too many headers");
                for (size_t j = 0; j < headers->count; j++) {
                    Entry h = headers->entries[j];
                    if (!plain(h.key) || !ascii_token(AS_STRING(h.key)->chars) ||
                        !plain(h.value) || strpbrk(AS_STRING(h.value)->chars, "\r\n"))
                        return vm_error(vm, "http: invalid header");
                    // Framing is owned by libcurl. Conflicting lengths could
                    // desynchronize a persistent connection.
                    const char *name = AS_STRING(h.key)->chars;
                    if (header_is(name, "content-length") || header_is(name, "transfer-encoding"))
                        return vm_error(vm, "http: framing headers are managed automatically");
                    size += AS_STRING(h.key)->length + AS_STRING(h.value)->length + 4;
                }
            } else return vm_error(vm, "http: unknown or duplicate option");
        }
    }
    if (!IS_NIL(body)) {
        if (!plain(body)) return vm_error(vm, "http: body must be text without NUL");
        if (!strcmp(method, "HEAD")) return vm_error(vm, "http: HEAD cannot have a body");
        request.body = AS_STRING(body)->chars;
        size += AS_STRING(body)->length;
    }
    if (size > 1024 * 1024) return vm_error(vm, "http: request exceeds 1 MiB");
    return http_submit(vm, &request, async, out);
}

bool http_response(VM *vm, Buffer *buf, Buffer *body, Value *out) {
    if (!buf->len) return vm_error(vm, "http: empty response");
    char *line = buf->data, *end = line + buf->len;
    int status;
    ObjMap *headers;
    do {
        char *nl = memchr(line, '\n', (size_t)(end - line));
        if (!nl || nl - line < 10 || memcmp(line, "HTTP/", 5)) goto invalid;
        char *space = memchr(line, ' ', (size_t)(nl - line));
        if (!space || nl - space < 4 || strspn(space + 1, "0123456789") != 3) goto invalid;
        status = (space[1] - '0') * 100 + (space[2] - '0') * 10 + (space[3] - '0');
        line = nl + 1;
        headers = map_new(vm);
        for (;;) {
            nl = memchr(line, '\n', (size_t)(end - line));
            if (!nl || nl - buf->data >= 65536) goto invalid;
            char *last = nl > line && nl[-1] == '\r' ? nl - 1 : nl;
            if (line == last) { line = nl + 1; break; }
            char *colon = memchr(line, ':', (size_t)(last - line));
            if (!colon || !utf8_valid(line, (size_t)(last - line))) goto invalid;
            for (char *p = line; p < colon; p++)
                if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 'a' - 'A');
            char *value = colon + 1;
            while (value < last && (*value == ' ' || *value == '\t')) value++;
            ObjString *name = string_copy(vm, line, (size_t)(colon - line));
            map_set(headers, OBJ_VAL(name), OBJ_VAL(string_copy(vm, value, (size_t)(last - value))));
            line = nl + 1;
        }
    } while (status < 200);
    if (!utf8_valid(body->data, body->len)) return vm_error(vm, "http: response is not UTF-8");
    ObjMap *result = map_new(vm);
    map_set(result, OBJ_VAL(string_cstr(vm, "status")), INT_VAL(status));
    map_set(result, OBJ_VAL(string_cstr(vm, "headers")), OBJ_VAL(headers));
    map_set(result, OBJ_VAL(string_cstr(vm, "body")), OBJ_VAL(string_copy(vm, body->len ? body->data : "", body->len)));
    *out = OBJ_VAL(result);
    return true;
invalid:
    return vm_error(vm, "http: malformed response headers");
}

static NATIVE(http_get) {
    CHECK_ARGS("http.get", 1, 2);
    return send_request(vm, "GET", args[0], argc > 1 ? args[1] : NIL_VAL, NIL_VAL, false, out);
}

static NATIVE(http_post) {
    CHECK_ARGS("http.post", 2, 3);
    if (!plain(args[1])) return vm_error(vm, "http.post: expected text body");
    return send_request(vm, "POST", args[0], argc > 2 ? args[2] : NIL_VAL, args[1], false, out);
}

static NATIVE(http_request) {
    CHECK_ARGS("http.request", 2, 3);
    if (!plain(args[0])) return vm_error(vm, "http.request: expected method");
    return send_request(vm, AS_STRING(args[0])->chars, args[1], argc > 2 ? args[2] : NIL_VAL, NIL_VAL, false, out);
}

static NATIVE(http_start) {
    CHECK_ARGS("http.start", 2, 3);
    if (!plain(args[0])) return vm_error(vm, "http.start: expected method");
    return send_request(vm, AS_STRING(args[0])->chars, args[1], argc > 2 ? args[2] : NIL_VAL,
                        NIL_VAL, true, out);
}

static NATIVE(http_encode) {
    CHECK_ARGS("http.encode", 1, 1);
    if (!IS_STRING(args[0])) return vm_error(vm, "http.encode: expected string");
    const char hex[] = "0123456789ABCDEF";
    ObjString *s = AS_STRING(args[0]);
    Buffer b = {0};
    for (size_t i = 0; i < s->length; i++) {
        unsigned char c = (unsigned char)s->chars[i];
        bool safe = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                    (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == '.' || c == '~';
        char bytes[3] = {'%', hex[c >> 4], hex[c & 15]};
        if (!buffer_add(vm, &b, safe ? s->chars + i : bytes, safe ? 1 : 3)) {
            free(b.data);
            return false;
        }
    }
    return buffer_finish(vm, &b, out);
}

const Binding http_functions[] = {
    {"get", http_get}, {"post", http_post}, {"request", http_request}, {"encode", http_encode},
    {"start", http_start}, {"timer", http_timer}, {"ready", http_ready},
    {"poll", http_poll}, {"await", http_await}, {"cancel", http_cancel},
    {NULL, NULL}
};
