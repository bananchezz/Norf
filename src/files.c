#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "files.h"
#include <errno.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define SEPARATORS "/\\"
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#define SEPARATORS "/"
#endif

char *file_join(const char *base, const char *name) {
    size_t n = strlen(base), m = strlen(name);
    char *result = xrealloc(NULL, n + m + 2);
    memcpy(result, base, n);
    if (n && !strchr(SEPARATORS, base[n-1])) result[n++] = '/';
    memcpy(result + n, name, m + 1);
    return result;
}

enum FileKind file_kind(const char *path) {
#ifdef _WIN32
    wchar_t *w = norf_wide(path);
    if (!w) return OTHER;
    DWORD attrs = GetFileAttributesW(w);
    DWORD code = GetLastError();
    free(w);
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND ? MISSING : OTHER;
    if (attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) return OTHER;
    return attrs & FILE_ATTRIBUTE_DIRECTORY ? DIRECTORY : REGULAR;
#else
    struct stat st;
    if (lstat(path, &st)) return errno == ENOENT ? MISSING : OTHER;
    return S_ISREG(st.st_mode) ? REGULAR : S_ISDIR(st.st_mode) ? DIRECTORY : OTHER;
#endif
}

bool file_mkdir(const char *path) {
#ifdef _WIN32
    wchar_t *w = norf_wide(path);
    bool ok = w && CreateDirectoryW(w, NULL);
    free(w);
    return ok;
#else
    return mkdir(path, 0700) == 0;
#endif
}

bool file_move(const char *from, const char *to) {
#ifdef _WIN32
    wchar_t *a = norf_wide(from), *b = norf_wide(to);
    bool ok = a && b && MoveFileW(a, b);
    free(a); free(b);
    return ok;
#else
    return rename(from, to) == 0;
#endif
}

bool file_remove(const char *path, bool dir) {
#ifdef _WIN32
    wchar_t *w = norf_wide(path);
    bool ok = w && (dir ? RemoveDirectoryW(w) : DeleteFileW(w));
    free(w);
    return ok;
#else
    return (dir ? rmdir(path) : unlink(path)) == 0;
#endif
}

static bool append_name(VM *vm, ObjList *items, const char *name) {
    if (!name || !utf8_valid(name, strlen(name)) || items->count >= 65536) return false;
    if (strcmp(name,".") && strcmp(name,"..")) list_push(items, OBJ_VAL(string_cstr(vm,name)));
    return true;
}

ObjList *file_list(VM *vm, const char *path) {
    ObjList *names = list_new(vm);
    bool ok = true;
#ifdef _WIN32
    char *pattern = file_join(path, "*");
    wchar_t *w = norf_wide(pattern);
    WIN32_FIND_DATAW entry;
    HANDLE h = w ? FindFirstFileW(w, &entry) : INVALID_HANDLE_VALUE;
    free(w); free(pattern);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    do {
        char *name = norf_utf8(entry.cFileName);
        ok = append_name(vm, names, name);
        free(name);
    } while (ok && FindNextFileW(h, &entry));
    ok = ok && GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(h);
#else
    DIR *dir = opendir(path);
    if (!dir) return NULL;
    while (ok) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) { ok = !errno; break; }
        ok = append_name(vm,names,entry->d_name);
    }
    closedir(dir);
#endif
    return ok ? names : NULL;
}

NATIVE(io_list) {
    CHECK_ARGS("io.list", 1, 1);
    const char *path = text_arg(args[0]);
    ObjList *names = path ? file_list(vm, path) : NULL;
    if (!names) return vm_error(vm,"io.list: cannot read directory or invalid names");
    *out = OBJ_VAL(names);
    return true;
}

NATIVE(io_mkdir) {
    CHECK_ARGS("io.mkdir", 1, 1);
    const char *path = text_arg(args[0]);
    if (!path || !file_mkdir(path)) return vm_error(vm,"io.mkdir: cannot create directory");
    *out = NIL_VAL;
    return true;
}

static NATIVE(path_join) {
    CHECK_ARGS("path.join", 2, 2);
    const char *a = text_arg(args[0]), *b = text_arg(args[1]);
    if (!a || !b || strlen(a)+strlen(b)+1 > NORF_MAX_ITEMS) return vm_error(vm, "path.join: invalid components");
    char *joined = file_join(a, b);
    *out = OBJ_VAL(string_cstr(vm,joined));
    free(joined);
    return true;
}

static NATIVE(path_base) {
    CHECK_ARGS("path.base", 1, 1);
    const char *s = text_arg(args[0]);
    if (!s) return vm_error(vm,"path.base: expected path");
    const char *end = s + strlen(s);
    while (end > s && strchr(SEPARATORS,end[-1])) end--;
    const char *p = end;
    while (p > s && !strchr(SEPARATORS,p[-1])) p--;
    *out = OBJ_VAL(string_copy(vm, p, (size_t)(end-p)));
    return true;
}

static NATIVE(path_resolve) {
    CHECK_ARGS("path.resolve", 1, 1);
    const char *s = text_arg(args[0]);
    char *path = s && norf_exists(s) ? norf_realpath(s) : NULL;
    if (!path) return vm_error(vm,"path.resolve: cannot resolve path");
    *out = OBJ_VAL(string_cstr(vm,path));
    free(path);
    return true;
}

static NATIVE(path_kind) {
    CHECK_ARGS("path.kind", 1, 1);
    const char *s = text_arg(args[0]);
    if (!s) return vm_error(vm,"path.kind: expected path");
    static const char *names[] = {"missing","file","dir","other"};
    *out = OBJ_VAL(string_cstr(vm,names[file_kind(s)]));
    return true;
}

const Binding path_functions[] = {
    {"join",path_join}, {"base",path_base}, {"resolve",path_resolve}, {"kind",path_kind}, {NULL,NULL}
};
