// A small loopback-only development server. One listener and one request per VM,
// with no keep-alive, pipelining, upgrades, or chunked transfer encoding.
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#elif !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "lib.h"
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
typedef SOCKET Socket;
typedef int AddressLen;
#define INVALID INVALID_SOCKET
#define close_socket closesocket
#else
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int Socket;
typedef socklen_t AddressLen;
#define INVALID (-1)
#define close_socket close
#endif

#define HEADER_LIMIT 16384
#define BODY_LIMIT 1048576
#define IO_TIMEOUT 5000

typedef struct Server {
    Socket listener, client;
    bool head;
} Server;

static void disconnect(Server *s) {
    if (s->client != INVALID) close_socket(s->client);
    s->client = INVALID;
}

void server_shutdown(VM *vm) {
    Server *s = vm->server;
    if (!s) return;
    disconnect(s);
    if (s->listener != INVALID) close_socket(s->listener);
#ifdef _WIN32
    WSACleanup();
#endif
    free(s);
    vm->server = NULL;
}

static uint64_t ticks(void) {
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
#endif
}

static bool nonblocking(Socket fd) {
#ifdef _WIN32
    u_long value = 1;
    return ioctlsocket(fd, FIONBIO, &value) == 0;
#else
#ifdef __APPLE__
    int yes = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes)) return false;
#endif
    int flags = fcntl(fd, F_GETFL);
    return flags >= 0 && !fcntl(fd, F_SETFL, flags | O_NONBLOCK);
#endif
}

static int wait_socket(Socket fd, bool writing, int ms) {
#ifdef _WIN32
    WSAPOLLFD slot = {fd, writing ? POLLWRNORM : POLLRDNORM, 0};
    return WSAPoll(&slot, 1, ms);
#else
    struct pollfd slot = {fd, writing ? POLLOUT : POLLIN, 0};
    return poll(&slot, 1, ms);
#endif
}

static int receive(Socket fd, char *buf, int n, uint64_t end) {
    uint64_t now = ticks();
    if (now >= end || wait_socket(fd, false, (int)(end - now)) <= 0) return -1;
#ifdef _WIN32
    return recv(fd, buf, n, 0);
#else
    return (int)recv(fd, buf, (size_t)n, 0);
#endif
}

static bool send_all(Socket fd, const char *data, size_t n, uint64_t end) {
    while (n) {
        uint64_t now = ticks();
        if (now >= end || wait_socket(fd, true, (int)(end - now)) <= 0) return false;
#ifdef _WIN32
        int sent = send(fd, data, (int)n, 0);
#elif defined(__APPLE__)
        ssize_t sent = send(fd, data, n, 0);
#else
        ssize_t sent = send(fd, data, n, MSG_NOSIGNAL);
#endif
        if (sent <= 0) return false;
        data += sent;
        n -= (size_t)sent;
    }
    return true;
}

static NATIVE(listen_local) {
    CHECK_ARGS("server.listen", 1, 1);
    if (!IS_INT(args[0]) || AS_INT(args[0]) < 0 || AS_INT(args[0]) > 65535)
        return vm_error(vm, "server.listen: expected port 0..65535");
    if (vm->server) return vm_error(vm, "server.listen: already listening");
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data))
        return vm_error(vm, "server.listen: cannot initialize Winsock");
#endif
    Socket fd = socket(AF_INET, SOCK_STREAM, 0);
    vm->server = xrealloc(NULL, sizeof *vm->server);
    *vm->server = (Server){fd, INVALID, false};
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((uint16_t)AS_INT(args[0]));
    AddressLen size = sizeof addr;
#ifndef _WIN32
    int reuse = 1;
    if (fd != INVALID) setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse);
#endif
    if (fd == INVALID || !nonblocking(fd) || bind(fd, (struct sockaddr *)&addr, size) ||
        listen(fd, 16) || getsockname(fd, (struct sockaddr *)&addr, &size)) {
        server_shutdown(vm);
        return vm_error(vm, "server.listen: cannot listen on 127.0.0.1");
    }
    *out = INT_VAL(ntohs(addr.sin_port));
    return true;
}

static bool token(const char *text, size_t n) {
    if (!n) return false;
    for (size_t i = 0; i < n; i++) {
        char c = text[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            (c && strchr("!#$%&'*+-.^_`|~", c))) continue;
        return false;
    }
    return true;
}

static bool field_value(const char *text, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)text[i];
        if ((c < 32 && c != '\t') || c == 127) return false;
    }
    return true;
}

static void lower(char *text) {
    for (; *text; text++) if (*text >= 'A' && *text <= 'Z') *text = (char)(*text + 'a' - 'A');
}

static void put(ObjMap *map, const char *key, Value value) {
    map_set(map, OBJ_VAL(string_cstr(map->obj.owner, key)), value);
}

static bool local_host(const char *value) {
    const char *colon = strchr(value, ':');
    size_t n = colon ? (size_t)(colon - value) : strlen(value);
    if (n != 9 || (memcmp(value, "localhost", n) && memcmp(value, "127.0.0.1", n))) return false;
    return !colon || (colon[1] && strspn(colon + 1, "0123456789") == strlen(colon + 1));
}

// Returns an HTTP error status for rejected input, 0 on success. A single
// absolute deadline applies even if the peer sends only a byte at a time.
static int read_request(VM *vm, Value *out) {
    Server *s = vm->server;
    uint64_t end = ticks() + IO_TIMEOUT;
    char data[HEADER_LIMIT + 1], *mark = NULL;
    int used = 0;
    while (!mark) {
        if (used == HEADER_LIMIT) return 431;
        int n = receive(s->client, data + used, HEADER_LIMIT - used, end);
        if (n <= 0) return 408;
        int from = used > 3 ? used - 3 : 0;
        used += n;
        data[used] = 0;
        mark = strstr(data + from, "\r\n\r\n");
    }
    size_t start = (size_t)(mark + 4 - data);
    if (!utf8_valid(data, start) || memchr(data, 0, start)) return 400;
    char *next = strstr(data, "\r\n");
    *next = 0;
    next += 2;
    char *path = strchr(data, ' ');
    if (!path || !token(data, (size_t)(path - data))) return 400;
    *path++ = 0;
    char *version = strchr(path, ' ');
    if (!version || strcmp(version, " HTTP/1.1") || path[0] != '/') return 400;
    *version = 0;
    if (!field_value(path, strlen(path)) || strpbrk(path, "\t#")) return 400;

    size_t length = 0;
    bool host = false;
    ObjMap *headers = map_new(vm);
    while (next < mark) {
        char *key = next;
        next = strstr(key, "\r\n");
        if (!next) return 400;
        *next = 0;
        next += 2;
        char *value = strchr(key, ':');
        if (!value || !token(key, (size_t)(value - key))) return 400;
        *value++ = 0;
        lower(key);
        while (*value == ' ' || *value == '\t') value++;
        size_t n = strlen(value);
        while (n && (value[n - 1] == ' ' || value[n - 1] == '\t')) value[--n] = 0;
        if (!field_value(value, n)) return 400;
        if (!strcmp(key, "transfer-encoding") || !strcmp(key, "upgrade")) return 400;
        if (!strcmp(key, "expect")) return 417;
        if (!strcmp(key, "host")) host = local_host(value);
        if (!strcmp(key, "content-length")) {
            if (!n) return 400;
            for (size_t i = 0; i < n; i++) {
                if (value[i] < '0' || value[i] > '9') return 400;
                length = length * 10 + (size_t)(value[i] - '0');
                if (length > BODY_LIMIT) return 413;
            }
        }
        if (headers->count >= 128) return 431;
        Value old, k = OBJ_VAL(string_cstr(vm, key));
        if (map_get(headers, k, &old)) return 400;
        map_set(headers, k, OBJ_VAL(string_cstr(vm, value)));
    }
    size_t got = (size_t)used - start;
    if (!host || got > length) return 400;
    char *body = xrealloc(NULL, length + 1);
    memcpy(body, data + start, got);
    while (got < length) {
        int n = receive(s->client, body + got, (int)(length - got), end);
        if (n <= 0) { free(body); return 408; }
        got += (size_t)n;
    }
    if (!utf8_valid(body, length)) { free(body); return 400; }
    ObjMap *request = map_new(vm);
    put(request, "method", OBJ_VAL(string_cstr(vm, data)));
    put(request, "path", OBJ_VAL(string_cstr(vm, path)));
    put(request, "headers", OBJ_VAL(headers));
    put(request, "body", OBJ_VAL(string_copy(vm, body, length)));
    free(body);
    s->head = !strcmp(data, "HEAD");
    *out = OBJ_VAL(request);
    return 0;
}

static NATIVE(accept_local) {
    CHECK_ARGS("server.accept", 0, 1);
    Server *s = vm->server;
    if (!s) return vm_error(vm, "server.accept: call server.listen first");
    if (s->client != INVALID) return vm_error(vm, "server.accept: respond to the previous request first");
    if (argc && (!IS_INT(args[0]) || AS_INT(args[0]) < 0 || AS_INT(args[0]) > 300000))
        return vm_error(vm, "server.accept: expected 0..300000 milliseconds");
    *out = NIL_VAL;
    fflush(stdout);
    int status = wait_socket(s->listener, false, argc ? (int)AS_INT(args[0]) : -1);
    if (!status) return true;
    if (status < 0) return vm_error(vm, "server.accept: wait failed");
    s->client = accept(s->listener, NULL, NULL);
    if (s->client == INVALID) return true;
    if (!nonblocking(s->client)) { disconnect(s); return true; }
    int error = read_request(vm, out);
    if (error) {
        char message[128];
        int n = snprintf(message, sizeof message,
            "HTTP/1.1 %d Rejected\r\nConnection: close\r\nContent-Length: 0\r\n\r\n", error);
        send_all(s->client, message, (size_t)n, ticks() + IO_TIMEOUT);
        disconnect(s);
    }
    return true;
}

static bool write_response(VM *vm, int code, ObjString *body, ObjMap *headers) {
    Server *s = vm->server;
    char head[HEADER_LIMIT + 1];
    size_t n = (size_t)snprintf(head, sizeof head, "HTTP/1.1 %d \r\nConnection: close\r\n", code);
    if (code != 204 && code != 304)
        n += (size_t)snprintf(head + n, sizeof head - n, "Content-Length: %zu\r\n", body->length);
    else if (body->length) return vm_error(vm, "server.respond: expected empty body for this status");
    if (headers && headers->count > 128) return vm_error(vm, "server.respond: too many headers");
    for (size_t i = 0; headers && i < headers->count; i++) {
        Entry pair = headers->entries[i];
        if (!IS_STRING(pair.key) || !IS_STRING(pair.value))
            return vm_error(vm, "server.respond: expected string header names and values");
        ObjString *key = AS_STRING(pair.key), *value = AS_STRING(pair.value);
        if (n + key->length + value->length + 6 > HEADER_LIMIT ||
            !token(key->chars, key->length) || !field_value(value->chars, value->length))
            return vm_error(vm, "server.respond: invalid or oversized header");
        memcpy(head + n, key->chars, key->length + 1);
        lower(head + n);
        if (!strcmp(head + n, "content-length") || !strcmp(head + n, "transfer-encoding") ||
            !strcmp(head + n, "connection") || !strcmp(head + n, "upgrade"))
            return vm_error(vm, "server.respond: reserved header");
        n += (size_t)snprintf(head + n, sizeof head - n, "%s: %s\r\n", key->chars, value->chars);
    }
    memcpy(head + n, "\r\n", 2);
    uint64_t end = ticks() + IO_TIMEOUT;
    bool ok = send_all(s->client, head, n + 2, end) &&
              (s->head || send_all(s->client, body->chars, body->length, end));
    disconnect(s);
    return ok || vm_error(vm, "server.respond: client disconnected or timed out");
}

static NATIVE(respond_local) {
    CHECK_ARGS("server.respond", 2, 3);
    if (!vm->server || vm->server->client == INVALID)
        return vm_error(vm, "server.respond: no current request");
    if (!IS_INT(args[0]) || AS_INT(args[0]) < 200 || AS_INT(args[0]) > 599 ||
        !IS_STRING(args[1]) || AS_STRING(args[1])->length > BODY_LIMIT ||
        (argc > 2 && (!IS_MAP(args[2]) || AS_MAP(args[2])->module)))
        return vm_error(vm, "server.respond: expected status 200..599, text up to 1 MiB and optional headers");
    *out = NIL_VAL;
    return write_response(vm, (int)AS_INT(args[0]), AS_STRING(args[1]),
                          argc > 2 ? AS_MAP(args[2]) : NULL);
}

static NATIVE(close_local) {
    CHECK_ARGS("server.close", 0, 0);
    server_shutdown(vm);
    *out = NIL_VAL;
    return true;
}

const Binding server_functions[] = {
    {"listen", listen_local}, {"accept", accept_local},
    {"respond", respond_local}, {"close", close_local}, {NULL, NULL}
};
