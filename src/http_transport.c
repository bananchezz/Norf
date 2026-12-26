// One cooperative event loop per VM. No async task retains a pointer into the
// Norf heap: libcurl copies strings and we own header lists and response bytes.
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "lib.h"
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#include <errno.h>
#endif

// Stable public libcurl 7.66+ ABI, from curl/curl.h and curl/multi.h.
// Resolve it lazily so offline programs also work on machines without curl.
typedef struct {
    int msg;
    void *handle;
    union { void *reserved; int result; } data;
} CurlMessage;
typedef struct {
    int age;
    const char *version;
    unsigned number;
    const char *host;
    int features;
} CurlVersion;
typedef struct {
    int (*global_init)(long);
    void (*global_cleanup)(void);
    CurlVersion *(*version_info)(int);
    void *(*easy_init)(void);
    void (*easy_cleanup)(void *);
    int (*easy_setopt)(void *, int, ...);
    void *(*slist_append)(void *, const char *);
    void (*slist_free_all)(void *);
    void *(*multi_init)(void);
    int (*multi_cleanup)(void *);
    int (*multi_add_handle)(void *, void *);
    int (*multi_remove_handle)(void *, void *);
    int (*multi_perform)(void *, int *);
    int (*multi_poll)(void *, void *, unsigned, int, int *);
    CurlMessage *(*multi_info_read)(void *, int *);
} Curl;
enum {
    WRITEDATA = 10001, URL_OPTION = 10002, WRITEFUNCTION = 20011, TIMEOUT_SECONDS = 13,
    HTTPHEADER = 10023, HEADERDATA = 10029, CUSTOMREQUEST = 10036, NOBODY = 44,
    FOLLOWLOCATION = 52, SSL_VERIFYPEER = 64, CAINFO = 10065, HEADERFUNCTION = 20079,
    SSL_VERIFYHOST = 81, NOSIGNAL = 99, MAXFILESIZE = 114, COPYPOSTFIELDS = 10165,
    PROTOCOLS = 181, SSL_OPTIONS = 216, SUPPRESS_CONNECT_HEADERS = 265,
    DISALLOW_USERNAME_IN_URL = 278, VERSION_SSL = 4, VERSION_ASYNCHDNS = 128
};

static bool load_curl(VM *vm, Curl *c) {
    // Keep the module loaded through process exit. Even after global_cleanup
    // resolver threads may be finishing (see curl_global_cleanup documentation).
#ifdef _WIN32
    static HMODULE lib;
    if (!lib) lib = LoadLibraryExW(L"libcurl-x64.dll", NULL,
        LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    typedef FARPROC Symbol;
    #define SYMBOL(s) GetProcAddress(lib, s)
#else
    static void *lib;
    #ifdef __APPLE__
    const char *name = "/usr/lib/libcurl.4.dylib";
    #else
    const char *name = "libcurl.so.4";
    #endif
    if (!lib) lib = dlopen(name, RTLD_LOCAL | RTLD_NOW);
    typedef void *Symbol;
    #define SYMBOL(s) dlsym(lib, s)
#endif
    if (!lib) return vm_error(vm, "http: libcurl is unavailable");
    #define LOAD(field) do { \
        Symbol sym = SYMBOL("curl_" #field); \
        if (!sym) return vm_error(vm, "http: need libcurl 7.66 or newer"); \
        _Static_assert(sizeof sym == sizeof c->field, "unsupported function pointer size"); \
        memcpy(&c->field, &sym, sizeof sym); \
    } while (0)
    LOAD(global_init); LOAD(global_cleanup); LOAD(version_info);
    LOAD(easy_init); LOAD(easy_cleanup); LOAD(easy_setopt);
    LOAD(slist_append); LOAD(slist_free_all);
    LOAD(multi_init); LOAD(multi_cleanup); LOAD(multi_add_handle);
    LOAD(multi_remove_handle); LOAD(multi_perform); LOAD(multi_poll); LOAD(multi_info_read);
    #undef LOAD
    #undef SYMBOL
    return true;
}

#define MAX_TASKS 32
#define MAX_BUFFERED (32u * 1024u * 1024u)
typedef struct {
    int64_t id;
    uint64_t deadline;
    void *handle, *headers;
    bool attached, done;
    int result;
    const char *failure;
    Buffer head, body;
    size_t *reserved;
} Task;
typedef struct HttpState {
    Curl curl;
    void *multi;
    int64_t last_id;
    size_t reserved;
    Task tasks[MAX_TASKS];
} HttpState;

static bool init_network(VM *vm, HttpState *state) {
    if (state->multi) return true;
    Curl *c = &state->curl;
    if (!load_curl(vm, c)) return false;
    if (c->global_init(3L)) return vm_error(vm, "http: cannot initialize libcurl");
    CurlVersion *v = c->version_info(0);
    if (!v || !(v->features & VERSION_SSL) || !(v->features & VERSION_ASYNCHDNS)) {
        c->global_cleanup();
        return vm_error(vm, "http: need libcurl with TLS and asynchronous DNS");
    }
    state->multi = c->multi_init();
    if (!state->multi) {
        c->global_cleanup();
        return vm_error(vm, "http: cannot initialize connection pool");
    }
    return true;
}

static Task *create_task(VM *vm) {
    if (!vm->http) {
        vm->http = xrealloc(NULL, sizeof *vm->http);
        *vm->http = (HttpState){0};
    }
    HttpState *s = vm->http;
    for (size_t i = 0; i < MAX_TASKS; i++) {
        if (!s->tasks[i].id && s->last_id < INT64_MAX) {
            Task *job = &s->tasks[i];
            job->id = ++s->last_id;
            job->reserved = &s->reserved;
            return job;
        }
    }
    vm_error(vm, "http: limit of 32 pending tasks; await or cancel a task");
    return NULL;
}

static Task *lookup(VM *vm, Value id) {
    if (vm->http && IS_INT(id) && AS_INT(id) > 0) {
        for (size_t i = 0; i < MAX_TASKS; i++)
            if (vm->http->tasks[i].id == AS_INT(id)) return &vm->http->tasks[i];
    }
    return NULL;
}

static void detach(HttpState *s, Task *job) {
    if (job->attached) s->curl.multi_remove_handle(s->multi, job->handle);
    if (job->handle) s->curl.easy_cleanup(job->handle);
    if (job->headers) s->curl.slist_free_all(job->headers);
    job->handle = job->headers = NULL;
    job->attached = false;
}

static void release(HttpState *s, Task *job) {
    detach(s, job);
    s->reserved -= job->head.capacity + job->body.capacity;
    free(job->head.data);
    free(job->body.data);
    *job = (Task){0};
}

void http_shutdown(VM *vm) {
    HttpState *s = vm->http;
    if (!s) return;
    for (size_t i = 0; i < MAX_TASKS; i++) release(s, &s->tasks[i]);
    if (s->multi) {
        s->curl.multi_cleanup(s->multi);
        s->curl.global_cleanup();
    }
    free(s);
    vm->http = NULL;
}

// A callback may run while awaiting a different transfer. Keep errors on the
// task until its own await. Count allocated capacity, not just received bytes.
static size_t receive(Task *job, Buffer *buf, const char *data, size_t n) {
    if (n > NORF_MAX_ITEMS - job->head.len - job->body.len ||
        (buf == &job->head && n > 65536 - job->head.len)) {
        job->failure = "response too large";
        return 0;
    }
    if (buf->len + n > buf->capacity) {
        size_t capacity = buf->capacity ? buf->capacity : 512;
        while (capacity < buf->len + n) capacity *= 2;
        if (capacity - buf->capacity > MAX_BUFFERED - *job->reserved) {
            job->failure = "buffered responses exceed 32 MiB";
            return 0;
        }
        *job->reserved += capacity - buf->capacity;
        buf->data = xrealloc(buf->data, capacity);
        buf->capacity = capacity;
    }
    if (n) memcpy(buf->data + buf->len, data, n);
    buf->len += n;
    return n;
}

static size_t receive_header(char *data, size_t size, size_t count, void *ctx) {
    Task *job = ctx;
    return receive(job, &job->head, data, size * count);
}

static size_t receive_body(char *data, size_t size, size_t count, void *ctx) {
    Task *job = ctx;
    return receive(job, &job->body, data, size * count);
}

static bool configure(VM *vm, Task *job, const HttpRequest *request) {
    HttpState *s = vm->http;
    if (!init_network(vm, s)) return false;
    Curl *c = &s->curl;
    job->handle = c->easy_init();
    if (!job->handle) return vm_error(vm, "http: cannot create request");
    if (request->headers) {
        for (size_t i = 0; i < request->headers->count; i++) {
            Entry item = request->headers->entries[i];
            ObjString *key = AS_STRING(item.key), *value = AS_STRING(item.value);
            size_t n = key->length + value->length + 3;
            char *line = xrealloc(NULL, n);
            snprintf(line, n, "%s: %s", key->chars, value->chars);
            void *list = c->slist_append(job->headers, line);
            free(line);
            if (!list) return vm_error(vm, "http: cannot allocate headers");
            job->headers = list;
        }
    }
    #define SET(option, value) do { \
        if (c->easy_setopt(job->handle, option, value)) \
            return vm_error(vm, "http: cannot set " #option); \
    } while (0)
    SET(PROTOCOLS, 3L); // HTTP and HTTPS only
    SET(FOLLOWLOCATION, 0L);
    SET(DISALLOW_USERNAME_IN_URL, 1L);
    SET(SSL_VERIFYPEER, 1L);
    SET(SSL_VERIFYHOST, 2L);
    const char *ca = getenv("CURL_CA_BUNDLE");
    if (!ca || !*ca) ca = getenv("SSL_CERT_FILE");
    if (ca && *ca) SET(CAINFO, ca);
#ifdef _WIN32
    else SET(SSL_OPTIONS, 16L); // CURLSSLOPT_NATIVE_CA for OpenSSL
#endif
    SET(NOSIGNAL, 1L);
    SET(TIMEOUT_SECONDS, request->timeout);
    SET(MAXFILESIZE, (long)NORF_MAX_ITEMS);
    SET(SUPPRESS_CONNECT_HEADERS, 1L);
    SET(URL_OPTION, request->url);
    SET(CUSTOMREQUEST, request->method);
    if (request->body) SET(COPYPOSTFIELDS, request->body);
    if (!strcmp(request->method, "HEAD")) SET(NOBODY, 1L);
    if (job->headers) SET(HTTPHEADER, job->headers);
    SET(WRITEFUNCTION, receive_body);
    SET(WRITEDATA, (void *)job);
    SET(HEADERFUNCTION, receive_header);
    SET(HEADERDATA, (void *)job);
    #undef SET
    if (c->multi_add_handle(s->multi, job->handle))
        return vm_error(vm, "http: cannot queue request");
    job->attached = true;
    return true;
}

static uint64_t now_ms(void) {
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
#endif
}

static bool advance_loop(VM *vm) {
    HttpState *s = vm->http;
    int running, pending;
    if (s->multi) {
        if (s->curl.multi_perform(s->multi, &running))
            return vm_error(vm, "http: cannot drive connection pool");
        CurlMessage *msg;
        while ((msg = s->curl.multi_info_read(s->multi, &pending))) {
            if (msg->msg != 1) continue;  // CURLMSG_DONE
            for (size_t i = 0; i < MAX_TASKS; i++) {
                Task *job = &s->tasks[i];
                if (job->handle == msg->handle) {
                    job->result = msg->data.result;
                    job->done = true;
                    // Removing the easy handle keeps connections in the multi pool.
                    detach(s, job);
                    break;
                }
            }
        }
    }
    uint64_t now = now_ms();
    for (size_t i = 0; i < MAX_TASKS; i++) {
        Task *job = &s->tasks[i];
        if (job->id && !job->handle && now >= job->deadline) job->done = true;
    }
    return true;
}

// Poll waits for any completion, await for one specific task. Both progress
// every outstanding request and wake in time for the closest monotonic timer.
static bool wait_for(VM *vm, Task *target, int timeout, Value *out) {
    HttpState *s = vm->http;
    if (!s) { *out = INT_VAL(0); return true; }
    uint64_t stop = now_ms() + (uint64_t)timeout;
    for (;;) {
        if (!advance_loop(vm)) return false;
        uint64_t now = now_ms(), wake = target ? now + 300000 : stop;
        int done = 0, pending = 0;
        for (size_t i = 0; i < MAX_TASKS; i++) {
            Task *job = &s->tasks[i];
            if (job->done) done++;
            else if (job->id) {
                pending++;
                if (job->deadline && job->deadline < wake) wake = job->deadline;
            }
        }
        if (target ? target->done : (done || !pending || now >= stop)) {
            *out = INT_VAL(done);
            return true;
        }
        if (wake <= now) continue;
        int ms = (int)(wake - now);
        if (s->multi) {
            int active;
            if (s->curl.multi_poll(s->multi, NULL, 0, ms, &active))
                return vm_error(vm, "http: cannot poll connection pool");
        } else {
#ifdef _WIN32
            Sleep((DWORD)ms);
#else
            struct timespec pause = {ms / 1000, (ms % 1000) * 1000000L};
            if (nanosleep(&pause, NULL) && errno != EINTR)
                return vm_error(vm, "http: timer failed");
#endif
        }
    }
}

static bool finish_task(VM *vm, Task *job, Value *out) {
    bool ok = wait_for(vm, job, 0, out);
    if (ok) {
        if (job->failure) ok = vm_error(vm, "http: %s", job->failure);
        else if (job->result == 28) ok = vm_error(vm, "http: timeout");
        else if (job->result == 60) ok = vm_error(vm, "http: TLS certificate verification failed");
        else if (job->result == 63) ok = vm_error(vm, "http: response too large");
        else if (job->result) ok = vm_error(vm, "http: transfer failed (libcurl error %d)", job->result);
        else if (job->deadline) *out = NIL_VAL;
        else ok = http_response(vm, &job->head, &job->body, out);
    }
    release(vm->http, job);
    return ok;
}

bool http_submit(VM *vm, const HttpRequest *request, bool async, Value *out) {
    Task *job = create_task(vm);
    if (!job) return false;
    if (!configure(vm, job, request) || !advance_loop(vm)) {
        release(vm->http, job);
        return false;
    }
    if (!async) return finish_task(vm, job, out);
    *out = INT_VAL(job->id);
    return true;
}

NATIVE(http_timer) {
    CHECK_ARGS("http.timer", 1, 1);
    if (!IS_INT(args[0]) || AS_INT(args[0]) < 0 || AS_INT(args[0]) > 86400000)
        return vm_error(vm, "http.timer: expected 0..86400000 milliseconds");
    Task *job = create_task(vm);
    if (!job) return false;
    job->deadline = now_ms() + (uint64_t)AS_INT(args[0]);
    *out = INT_VAL(job->id);
    return true;
}

NATIVE(http_poll) {
    CHECK_ARGS("http.poll", 0, 1);
    if (argc && (!IS_INT(args[0]) || AS_INT(args[0]) < 0 || AS_INT(args[0]) > 300000))
        return vm_error(vm, "http.poll: expected 0..300000 milliseconds");
    return wait_for(vm, NULL, argc ? (int)AS_INT(args[0]) : 0, out);
}

NATIVE(http_ready) {
    CHECK_ARGS("http.ready", 1, 1);
    Task *job = lookup(vm, args[0]);
    if (!job) return vm_error(vm, "http.ready: unknown task");
    if (!advance_loop(vm)) return false;
    *out = BOOL_VAL(job->done);
    return true;
}

NATIVE(http_await) {
    CHECK_ARGS("http.await", 1, 1);
    Task *job = lookup(vm, args[0]);
    if (!job) return vm_error(vm, "http.await: unknown task");
    return finish_task(vm, job, out);
}

NATIVE(http_cancel) {
    CHECK_ARGS("http.cancel", 1, 1);
    if (!IS_INT(args[0])) return vm_error(vm, "http.cancel: expected task id");
    Task *job = lookup(vm, args[0]);
    *out = BOOL_VAL(job != NULL);
    if (job) release(vm->http, job);
    return true;
}
