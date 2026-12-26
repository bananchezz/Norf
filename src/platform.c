#if defined(__APPLE__)
// Select Darwin's realpath variant with an allocated result for a NULL buffer.
#define _DARWIN_C_SOURCE 1
#elif !defined(_WIN32)
#define _XOPEN_SOURCE 700
#endif
#include "norf.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <errno.h>
#include <io.h>
#include <wchar.h>

// Keep all interpreter strings in UTF-8. Never pass a UTF-8 filename or
// command-line argument through the Windows ANSI code page.
wchar_t *norf_wide(const char *text) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    if (!n) { errno = EINVAL; return NULL; }
    wchar_t *s = xrealloc(NULL, (size_t)n * sizeof *s);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, s, n);
    return s;
}

char *norf_utf8(const wchar_t *s) {
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s, -1, NULL, 0, NULL, NULL);
    if (!n) { errno = EINVAL; return NULL; }
    char *text = xrealloc(NULL, (size_t)n);
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s, -1, text, n, NULL, NULL);
    return text;
}

FILE *norf_fopen(const char *path, const char *mode) {
    wchar_t *name = norf_wide(path);
    if (!name) return NULL;
    const wchar_t *flags = mode[0] == 'r' ? L"rb" : mode[0] == 'w' ? L"wb" : L"ab";
    FILE *stream = _wfopen(name, flags);
    int err = errno;
    free(name);
    errno = err;
    return stream;
}

bool norf_exists(const char *path) {
    wchar_t *name = norf_wide(path);
    if (!name) return false;
    bool exists = GetFileAttributesW(name) != INVALID_FILE_ATTRIBUTES;
    free(name);
    return exists;
}

char *norf_realpath(const char *path) {
    wchar_t *name = norf_wide(path);
    if (!name) return NULL;
    DWORD size = GetFullPathNameW(name, 0, NULL, NULL);
    wchar_t *absolute = xrealloc(NULL, (size_t)size * sizeof *absolute);
    DWORD actual = size ? GetFullPathNameW(name, size, absolute, NULL) : 0;
    char *result = actual && actual < size ? norf_utf8(absolute) : NULL;
    free(absolute);
    free(name);
    return result;
}

int main(void) {
    int argc;
    wchar_t **args = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!args) return 2;
    char **argv = xrealloc(NULL, ((size_t)argc + 1) * sizeof *argv);
    int converted = 0;
    while (converted < argc) {
        argv[converted] = norf_utf8(args[converted]);
        if (!argv[converted]) break;
        converted++;
    }
    LocalFree(args);
    argv[converted] = NULL;
    int status = 2;
    if (converted == argc) {
        UINT input = _isatty(_fileno(stdin)) ? GetConsoleCP() : 0;
        UINT output = _isatty(_fileno(stdout)) || _isatty(_fileno(stderr)) ? GetConsoleOutputCP() : 0;
        if (input) SetConsoleCP(CP_UTF8);
        if (output) SetConsoleOutputCP(CP_UTF8);
        status = norf_main(argc, argv);
        fflush(stdout);
        fflush(stderr);
        if (output) SetConsoleOutputCP(output);
        if (input) SetConsoleCP(input);
    } else fputs("norf: invalid Unicode argument\n", stderr);
    for (int i = 0; i < converted; i++) free(argv[i]);
    free(argv);
    return status;
}
#else
#include <sys/stat.h>

FILE *norf_fopen(const char *path, const char *mode) { return fopen(path, mode); }
char *norf_realpath(const char *path) { return realpath(path, NULL); }
bool norf_exists(const char *path) {
    struct stat info;
    return stat(path, &info) == 0;
}

int main(int argc, char **argv) { return norf_main(argc, argv); }
#endif
