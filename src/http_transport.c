// Feed a single transfer to curl over private pipes. Only fixed options appear
// in the process command line; the URL, headers and body never enter a shell.
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "lib.h"
#include <errno.h>

static bool transfer_status(VM *vm, unsigned code) {
    switch (code) {
        case 0: return true;
        case 28: return vm_error(vm, "http: timeout");
        case 60: return vm_error(vm, "http: TLS certificate verification failed");
        case 63: return vm_error(vm, "http: response too large");
        case 127: return vm_error(vm, "http: install curl to enable networking");
        default: return vm_error(vm, "http: transfer failed (curl error %u)", code);
    }
}

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

bool curl_transfer(VM *vm, const Buffer *config, Buffer *response) {
    wchar_t path[MAX_PATH + 12];
    UINT len = GetSystemDirectoryW(path, MAX_PATH);
    if (!len || len >= MAX_PATH) return vm_error(vm, "http: system directory unavailable");
    wcscpy(path + len, L"\\curl.exe");
    wchar_t cmd[] = L"curl.exe -q -s -g -i --suppress-connect-headers --proto =http,https --config -";
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE in = NULL, out = NULL, writer = NULL, reader = NULL;
    HANDLE err = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ,
                             &sa, OPEN_EXISTING, 0, NULL);
    PROCESS_INFORMATION process = {0};
    STARTUPINFOW startup = {0};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    bool ok = false;
    if (err == INVALID_HANDLE_VALUE || !CreatePipe(&in, &writer, &sa, 0) ||
        !CreatePipe(&reader, &out, &sa, 0) ||
        !SetHandleInformation(reader, HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(writer, HANDLE_FLAG_INHERIT, 0)) goto done;
    startup.hStdInput = in;
    startup.hStdOutput = out;
    startup.hStdError = err;
    if (!CreateProcessW(path, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &startup, &process)) {
        transfer_status(vm, 127);
        goto done;
    }
    CloseHandle(process.hThread);
    CloseHandle(in); in = NULL;
    CloseHandle(out); out = NULL;
    DWORD count = 0;
    bool sent = WriteFile(writer, config->data, (DWORD)config->len, &count, NULL) && count == config->len;
    CloseHandle(writer); writer = NULL;
    char data[8192];
    bool complete = false;
    for (;;) {
        if (!ReadFile(reader, data, sizeof data, &count, NULL)) {
            complete = GetLastError() == ERROR_BROKEN_PIPE;
            break;
        }
        if (!count) { complete = true; break; }
        if (!buffer_add(vm, response, data, count)) break;
    }
    CloseHandle(reader); reader = NULL;
    DWORD status = 0;
    WaitForSingleObject(process.hProcess, INFINITE);
    ok = GetExitCodeProcess(process.hProcess, &status) && transfer_status(vm, (unsigned)status)
         && sent && complete;
    CloseHandle(process.hProcess);
done:
    if (in) CloseHandle(in);
    if (out) CloseHandle(out);
    if (reader) CloseHandle(reader);
    if (writer) CloseHandle(writer);
    if (err != INVALID_HANDLE_VALUE) CloseHandle(err);
    return ok || vm_error(vm, "http: curl pipe failed");
}
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

bool curl_transfer(VM *vm, const Buffer *config, Buffer *response) {
    int in[2], out[2];
    if (pipe(in)) return vm_error(vm, "http: cannot create input pipe");
    if (pipe(out)) {
        close(in[0]); close(in[1]);
        return vm_error(vm, "http: cannot create output pipe");
    }
    pid_t pid = fork();
    if (pid == 0) {
        close(in[1]);
        close(out[0]);
        if (dup2(in[0], STDIN_FILENO) < 0 || dup2(out[1], STDOUT_FILENO) < 0) _exit(126);
        if (in[0] > STDERR_FILENO) close(in[0]);
        if (out[1] > STDERR_FILENO) close(out[1]);
        close(STDERR_FILENO);
        execlp("curl", "curl", "-q", "-s", "-g", "-i", "--suppress-connect-headers",
               "--proto", "=http,https", "--config", "-", (char *)NULL);
        _exit(127);
    }
    close(in[0]); close(out[1]);
    if (pid < 0) {
        close(in[1]); close(out[0]);
        return vm_error(vm, "http: cannot start curl");
    }
    // A missing curl or configuration error can close stdin early.
    struct sigaction ignore = {0}, previous;
    ignore.sa_handler = SIG_IGN;
    sigemptyset(&ignore.sa_mask);
    size_t sent = 0;
    if (sigaction(SIGPIPE, &ignore, &previous) == 0) {
        while (sent < config->len) {
            ssize_t n = write(in[1], config->data + sent, config->len - sent);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            sent += (size_t)n;
        }
        sigaction(SIGPIPE, &previous, NULL);
    }
    close(in[1]);
    char block[8192];
    bool complete = false;
    for (;;) {
        ssize_t n = read(out[0], block, sizeof block);
        if (n < 0 && errno == EINTR) continue;
        if (n == 0) { complete = true; break; }
        if (n < 0 || !buffer_add(vm, response, block, (size_t)n)) break;
    }
    close(out[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return vm_error(vm, "http: wait failed");
    }
    if (!WIFEXITED(status)) return vm_error(vm, "http: curl terminated");
    if (!transfer_status(vm, (unsigned)WEXITSTATUS(status))) return false;
    return (sent == config->len && complete) || vm_error(vm, "http: incomplete transfer");
}
#endif
