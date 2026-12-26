#include "files.h"
#include <errno.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#else
#include <unistd.h>
#include <dlfcn.h>
#endif

static const unsigned char package_source[] = {
#include "pkg.inc"
};

// These primitives are only bound in the package command's private VM.
static NATIVE(bytes_in) {
    CHECK_ARGS("bytesIn", 1, 1);
    if (!IS_STRING(args[0])) return vm_error(vm,"bytesIn: expected text");
    *out = INT_VAL((int64_t)AS_STRING(args[0])->length);
    return true;
}

static NATIVE(digest) {
    CHECK_ARGS("sha256", 1, 1);
    if (!IS_STRING(args[0])) return vm_error(vm,"sha256: expected text");
    ObjString *s = AS_STRING(args[0]);
    unsigned char hash[32];
    bool ok = false;
#ifdef _WIN32
    BCRYPT_ALG_HANDLE alg;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) == 0) {
        ok = BCryptHash(alg, NULL, 0, (PUCHAR)s->chars, (ULONG)s->length, hash, 32) == 0;
        BCryptCloseAlgorithmProvider(alg, 0);
    }
#elif defined(__APPLE__)
    extern unsigned char *CC_SHA256(const void *, unsigned int, unsigned char *);
    ok = CC_SHA256(s->chars, (unsigned int)s->length, hash) != NULL;
#else
    void *lib = dlopen("libcrypto.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!lib) lib = dlopen("libcrypto.so.1.1", RTLD_NOW | RTLD_LOCAL);
    if (lib) {
        unsigned char *(*sha)(const unsigned char *, size_t, unsigned char *);
        void *fn = dlsym(lib, "SHA256");
        memcpy(&sha, &fn, sizeof sha);
        ok = sha && sha((const unsigned char *)s->chars, s->length, hash);
        dlclose(lib);
    }
#endif
    if (!ok) return vm_error(vm, "norf pkg: SHA-256 provider unavailable");
    char hex[65];
    for (size_t i = 0; i < sizeof hash; i++) snprintf(hex + 2*i, 3, "%02x", hash[i]);
    *out = OBJ_VAL(string_cstr(vm, hex));
    return true;
}

static bool discard(VM *vm, const char *path, int depth) {
    if (depth > 48) return false;
    enum FileKind kind = file_kind(path);
    if (kind == MISSING) return true;
    if (kind == REGULAR) return file_remove(path, false);
    if (kind != DIRECTORY) return false;
    ObjList *items = file_list(vm, path);
    if (!items) return false;
    for (size_t i = 0; i < items->count; i++) {
        char *child = file_join(path, AS_STRING(items->items[i])->chars);
        bool ok = discard(vm, child, depth + 1);
        free(child);
        if (!ok) return false;
    }
    return file_remove(path, true);
}

static bool activate(const char *dir, bool *preserve) {
    const char *paths[] = {"norf_modules", "norf.lock", "norf.json"};
    bool saved[3] = {false}, moved[3] = {false}, success = true;
    char *newpaths[3], *backups[3];
    for (int i = 0; i < 3; i++) {
        newpaths[i] = file_join(dir, paths[i]);
        char old[10];
        snprintf(old, sizeof old, "old%d", i);
        backups[i] = file_join(dir, old);
    }
    for (int i = 0; i < 3; i++) {
        if (file_kind(newpaths[i]) == MISSING) continue;
        enum FileKind kind = file_kind(paths[i]);
        if (kind != MISSING) {
            if ((i == 0 ? kind != DIRECTORY || file_kind("norf_modules/.norf-managed") != REGULAR
                        : kind != REGULAR) || !file_move(paths[i], backups[i])) {
                success = false;
                break;
            }
            saved[i] = true;
        }
        if (!file_move(newpaths[i], paths[i])) { success = false; break; }
        moved[i] = true;
    }
    for (int i = 2; i >= 0; i--) {
        if (!success) {
            if (moved[i] && !file_move(paths[i], newpaths[i])) *preserve = true;
            if (saved[i] && !file_move(backups[i], paths[i])) *preserve = true;
        }
        free(newpaths[i]); free(backups[i]);
    }
    return success;
}

bool run_packages(VM *vm) {
    char dir[64];
#ifdef _WIN32
    unsigned long pid = GetCurrentProcessId();
#else
    unsigned long pid = (unsigned long)getpid();
#endif
    bool write = vm->argc >= 2 && (!strcmp(vm->argv[1], "init") || !strcmp(vm->argv[1],"add") ||
        !strcmp(vm->argv[1],"remove") || !strcmp(vm->argv[1],"install") || !strcmp(vm->argv[1],"update"));
    snprintf(dir, sizeof dir, ".norf-stage-%lu", pid);
    if (write && !file_mkdir(dir)) {
        fprintf(stderr, "norf pkg: cannot create staging directory %s\n", dir);
        return false;
    }
    define_native(vm, vm->globals, "bytesIn", bytes_in);
    define_native(vm, vm->globals, "sha256", digest);
    map_set(vm->globals, OBJ_VAL(string_cstr(vm, "stage")), OBJ_VAL(string_cstr(vm,dir)));
    bool ok = vm_run(vm,(const char *)package_source,sizeof(package_source)-1,"<norf pkg>", false);
    if (write) {
        bool preserve = false;
        if (ok && !activate(dir, &preserve)) {
            fputs("norf pkg: unable to replace managed project files\n", stderr);
            ok = false;
        }
        if (preserve || !discard(vm, dir, 0))
            fprintf(stderr, "norf pkg: kept staging area for recovery: %s\n", dir);
    }
    return ok;
}
