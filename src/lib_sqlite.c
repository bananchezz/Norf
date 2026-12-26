// SQLite's documented C API is loaded on demand, so a plain Norf script
// needs neither an SQLite development kit nor a shared SQL library.
#include "files.h"
#include <ctype.h>
#include <limits.h>
#include <math.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

typedef struct sqlite3 DB;
typedef struct sqlite3_stmt Statement;
typedef void (*Destructor)(void *);
typedef struct {
    int (*open_v2)(const char *, DB **, int, const char *);
    int (*close)(DB *);
    int (*busy_timeout)(DB *, int);
    int (*limit)(DB *, int, int);
    const char *(*errmsg)(DB *);
    int (*prepare_v2)(DB *, const char *, int, Statement **, const char **);
    int (*finalize)(Statement *);
    int (*bind_parameter_count)(Statement *);
    int (*bind_int64)(Statement *, int, long long);
    int (*bind_double)(Statement *, int, double);
    int (*bind_null)(Statement *, int);
    int (*bind_text)(Statement *, int, const char *, int, Destructor);
    int (*step)(Statement *);
    int (*changes)(DB *);
    int (*column_count)(Statement *);
    const char *(*column_name)(Statement *, int);
    int (*column_type)(Statement *, int);
    long long (*column_int64)(Statement *, int);
    double (*column_double)(Statement *, int);
    const unsigned char *(*column_text)(Statement *, int);
    int (*column_bytes)(Statement *, int);
} SQLite;

static const SQLite *driver(void) {
    static SQLite api;
    static bool ready;
    if (ready) return &api;
#ifdef _WIN32
    static HMODULE lib;
    if (!lib) lib = LoadLibraryExW(L"sqlite3.dll", NULL,
        LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    typedef FARPROC Symbol;
    #define SQLITE_SYMBOL(s) GetProcAddress(lib, s)
#else
    static void *lib;
    #ifdef __APPLE__
    const char *name = "/usr/lib/libsqlite3.dylib";
    #else
    const char *name = "libsqlite3.so.0";
    #endif
    if (!lib) lib = dlopen(name, RTLD_LOCAL | RTLD_NOW);
    typedef void *Symbol;
    #define SQLITE_SYMBOL(s) dlsym(lib, s)
#endif
    if (!lib) return NULL;
    #define LOAD(f) do { \
        Symbol sym = SQLITE_SYMBOL("sqlite3_" #f); \
        if (!sym) return NULL; \
        _Static_assert(sizeof sym == sizeof api.f, "function pointer size"); \
        memcpy(&api.f, &sym, sizeof sym); \
    } while (0)
    LOAD(open_v2); LOAD(close); LOAD(busy_timeout); LOAD(limit); LOAD(errmsg);
    LOAD(prepare_v2); LOAD(finalize); LOAD(bind_parameter_count);
    LOAD(bind_int64); LOAD(bind_double); LOAD(bind_null); LOAD(bind_text);
    LOAD(step); LOAD(changes); LOAD(column_count); LOAD(column_name);
    LOAD(column_type); LOAD(column_int64); LOAD(column_double); LOAD(column_text); LOAD(column_bytes);
    #undef LOAD
    #undef SQLITE_SYMBOL
    ready = true;
    return &api;
}

static bool bind_sql(VM *vm, const SQLite *api, Statement *stmt, ObjList *params) {
    int n = api->bind_parameter_count(stmt);
    if ((size_t)n != (params ? params->count : 0)) return vm_error(vm,"sqlite: expected %d parameters",n);
    for (int i = 1; i <= n; i++) {
        Value v = params->items[i-1];
        int rc;
        if (IS_INT(v)) rc = api->bind_int64(stmt,i,AS_INT(v));
        else if (IS_BOOL(v)) rc = api->bind_int64(stmt,i,AS_BOOL(v));
        else if (IS_FLOAT(v) && isfinite(AS_FLOAT(v))) rc = api->bind_double(stmt,i,AS_FLOAT(v));
        else if (IS_NIL(v)) rc = api->bind_null(stmt,i);
        else if (IS_STRING(v)) {
            ObjString *s = AS_STRING(v);
            // The VM keeps every argument alive through finalize.
            rc = api->bind_text(stmt,i,s->chars,(int)s->length,NULL);
        } else return vm_error(vm,"sqlite: unsupported parameter %d",i);
        if (rc) return vm_error(vm,"sqlite: could not bind parameter %d",i);
    }
    return true;
}

static bool sql_run(VM *vm, int argc, Value *args, Value *out, bool query) {
    const char *file = text_arg(args[0]), *sql = text_arg(args[1]);
    if (!file || !*file || !sql || (argc == 3 && !IS_LIST(args[2])))
        return vm_error(vm,"sqlite: expected path, SQL and optional list");
    const SQLite *api = driver();
    if (!api) return vm_error(vm, "sqlite: SQLite 3 library unavailable");
    enum { READWRITE = 2, CREATE = 4, ROW = 100, DONE = 101 };
    DB *db = NULL;
    Statement *stmt = NULL;
    const char *tail;
    bool ok = false;
    if (api->open_v2(file,&db,READWRITE | CREATE,NULL)) goto fail;
    api->busy_timeout(db,3000);
    api->limit(db,0,NORF_MAX_ITEMS);  // SQLITE_LIMIT_LENGTH
    api->limit(db,2,256);             // SQLITE_LIMIT_COLUMN
    if (api->prepare_v2(db,sql,-1,&stmt,&tail)) goto fail;
    while (*tail && isspace((unsigned char)*tail)) tail++;
    if (!stmt || *tail) { vm_error(vm,"sqlite: expected one statement"); goto done; }
    if (!bind_sql(vm,api,stmt,argc==3 ? AS_LIST(args[2]) : NULL)) goto done;
    int count = api->column_count(stmt);
    if (query != (count != 0)) {
        vm_error(vm,query ? "sqlite: use execute for statements without rows" : "sqlite: use query for rows");
        goto done;
    }
    ObjList *rows = query ? list_new(vm) : NULL;
    Value names[256];
    if (count > 256) { vm_error(vm,"sqlite: too many columns"); goto done; }
    size_t remaining = NORF_MAX_ITEMS;
    for (int i=0;i<count;i++) {
        const char *name = api->column_name(stmt,i);
        if (!name || !utf8_valid(name, strlen(name))) goto fail;
        names[i] = OBJ_VAL(string_cstr(vm,name));
        for (int j=0;j<i;j++) if (values_equal(names[j],names[i])) {
            vm_error(vm,"sqlite: duplicate column name, use AS"); goto done;
        }
    }
    int rc;
    while ((rc=api->step(stmt))==ROW) {
        if (!rows || rows->count >= 10000 || api->column_count(stmt)!=count) {
            vm_error(vm,"sqlite: result too large or schema changed"); goto done;
        }
        ObjMap *row = map_new(vm);
        for (int i=0;i<count;i++) {
            Value value;
            if (remaining < 64) { vm_error(vm,"sqlite: result exceeds limit"); goto done; }
            remaining -= 64;
            switch (api->column_type(stmt,i)) {
            case 1: value=INT_VAL(api->column_int64(stmt,i)); break;
            case 2: value=FLOAT_VAL(api->column_double(stmt,i)); break;
            case 3: {
                const char *p = (const char *)api->column_text(stmt,i);
                size_t len=(size_t)api->column_bytes(stmt,i);
                if (!p || len>remaining || !utf8_valid(p,len)) {
                    vm_error(vm,"sqlite: invalid or oversized UTF-8 result"); goto done;
                }
                remaining -= len;
                value=OBJ_VAL(string_copy(vm,p,len));
                break;
            }
            case 5: value=NIL_VAL; break;
            default: vm_error(vm,"sqlite: convert BLOB to text with hex()"); goto done;
            }
            map_set(row,names[i],value);
        }
        list_push(rows,OBJ_VAL(row));
    }
    if (rc != DONE) goto fail;
    *out = query ? OBJ_VAL(rows) : INT_VAL(api->changes(db));
    ok = true;
    goto done;
fail:
    vm_error(vm,"sqlite: %s",db ? api->errmsg(db) : "cannot open database");
done:
    if (stmt) api->finalize(stmt);
    if (db) api->close(db);
    return ok;
}

static NATIVE(sql_query) {
    CHECK_ARGS("sqlite.query",2,3);
    return sql_run(vm,argc,args,out,true);
}
static NATIVE(sql_execute) {
    CHECK_ARGS("sqlite.execute",2,3);
    return sql_run(vm,argc,args,out,false);
}
const Binding sqlite_functions[] = {{"query",sql_query},{"execute",sql_execute},{NULL,NULL}};
