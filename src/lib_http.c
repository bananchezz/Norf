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

static bool put(VM *vm, Buffer *buf, const char *s) {
    return buffer_add(vm, buf, s, strlen(s));
}

// Only option values can come from the script. Quote them for curl's config
// grammar, including backslashes and all line terminators.
static bool escaped(VM *vm, Buffer *buf, const char *s) {
    while (*s) {
        size_t n = strcspn(s, "\r\n\t\"\\");
        if (!buffer_add(vm, buf, s, n)) return false;
        s += n;
        if (!*s) break;
        char c = *s++;
        char pair[2] = {'\\', c == '\n' ? 'n' : c == '\r' ? 'r' : c == '\t' ? 't' : c};
        if (!buffer_add(vm, buf, pair, 2)) return false;
    }
    return true;
}

static bool option(VM *vm, Buffer *b, const char *key, const char *s) {
    return put(vm, b, key) && put(vm, b, " = \"") && escaped(vm, b, s) && put(vm, b, "\"\n");
}

static bool config(VM *vm, Buffer *b, const char *method, Value url, Value options, Value body) {
    if (!plain(url) || !ascii_token(method)) return vm_error(vm, "http: invalid URL or method");
    const char *u = AS_STRING(url)->chars;
    if ((strncmp(u, "https://", 8) && strncmp(u, "http://", 7)) || strpbrk(u, "\r\n\t "))
        return vm_error(vm, "http: expected http:// or https:// URL");
    const char *authority = strstr(u, "://") + 3;
    size_t host = strcspn(authority, "/?#");
    if (!host || memchr(authority, '@', host)) return vm_error(vm, "http: invalid host or embedded credentials");
    int timeout = 15;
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
                timeout = (int)AS_INT(v);
            } else if (string_is(key, "body") && IS_NIL(body)) {
                body = v;
            } else if (string_is(key, "headers")) {
                if (!IS_MAP(v) || AS_MAP(v)->module) return vm_error(vm, "http: expected headers dict");
                ObjMap *headers = AS_MAP(v);
                for (size_t j = 0; j < headers->count; j++) {
                    Entry h = headers->entries[j];
                    if (!plain(h.key) || !ascii_token(AS_STRING(h.key)->chars) ||
                        !plain(h.value) || strpbrk(AS_STRING(h.value)->chars, "\r\n"))
                        return vm_error(vm, "http: invalid header");
                    if (!put(vm, b, "header = \"") || !put(vm, b, AS_STRING(h.key)->chars) ||
                        !put(vm, b, ": ") || !escaped(vm, b, AS_STRING(h.value)->chars) ||
                        !put(vm, b, "\"\n")) return false;
                }
            } else return vm_error(vm, "http: unknown or duplicate option");
        }
    }
    char seconds[12];
    snprintf(seconds, sizeof seconds, "%d", timeout);
    if (!option(vm, b, "max-time", seconds) || !option(vm, b, "request", method) ||
        !option(vm, b, "url", u)) return false;
    if (strcmp(method, "HEAD") == 0 && !put(vm, b, "head\n")) return false;
    if (!IS_NIL(body)) {
        if (!plain(body)) return vm_error(vm, "http: body must be text without NUL");
        if (!option(vm, b, "data-raw", AS_STRING(body)->chars)) return false;
    }
    return b->len <= 1024 * 1024 || vm_error(vm, "http: request exceeds 1 MiB");
}

static bool parse_response(VM *vm, Buffer *buf, Value *out) {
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
    if (!utf8_valid(line, (size_t)(end - line))) return vm_error(vm, "http: response is not UTF-8");
    ObjMap *result = map_new(vm);
    map_set(result, OBJ_VAL(string_cstr(vm, "status")), INT_VAL(status));
    map_set(result, OBJ_VAL(string_cstr(vm, "headers")), OBJ_VAL(headers));
    map_set(result, OBJ_VAL(string_cstr(vm, "body")), OBJ_VAL(string_copy(vm, line, (size_t)(end-line))));
    *out = OBJ_VAL(result);
    return true;
invalid:
    return vm_error(vm, "http: malformed response headers");
}

static bool send_request(VM *vm, const char *method, Value url, Value options, Value body, Value *out) {
    Buffer b = {0}, response = {0};
    bool ok = config(vm, &b, method, url, options, body) &&
              curl_transfer(vm, &b, &response) && parse_response(vm, &response, out);
    free(b.data);
    free(response.data);
    return ok;
}

static NATIVE(http_get) {
    CHECK_ARGS("http.get", 1, 2);
    return send_request(vm, "GET", args[0], argc > 1 ? args[1] : NIL_VAL, NIL_VAL, out);
}

static NATIVE(http_post) {
    CHECK_ARGS("http.post", 2, 3);
    if (!plain(args[1])) return vm_error(vm, "http.post: expected text body");
    return send_request(vm, "POST", args[0], argc > 2 ? args[2] : NIL_VAL, args[1], out);
}

static NATIVE(http_request) {
    CHECK_ARGS("http.request", 2, 3);
    if (!plain(args[0])) return vm_error(vm, "http.request: expected method");
    return send_request(vm, AS_STRING(args[0])->chars, args[1], argc > 2 ? args[2] : NIL_VAL, NIL_VAL, out);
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
    {NULL, NULL}
};
