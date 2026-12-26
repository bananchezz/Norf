#include "files.h"

// A linear scan over a bounded number of NFA states. An active state stores
// the earliest byte offset that reached it. There is no recursive backtracking.
enum { MAX_ATOMS = 256, MAX_STEPS = 16000000 };
typedef struct {
    uint32_t literal;
    unsigned char set[128];
    char kind, quant;
    bool invert;
} Atom;

static bool accepts(const Atom *a, uint32_t c) {
    switch (a->kind) {
        case '.': return c != '\n';
        case 'd': return c >= '0' && c <= '9';
        case 'w': return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                         (c >= 'A' && c <= 'Z') || c == '_';
        case 's': return c == ' ' || (c >= 9 && c <= 13);
        case '[': return ((c < 128 && a->set[c]) != a->invert);
        default: return c == a->literal;
    }
}

static const char *atom(const char *p, const char *end, Atom *a) {
    if (*p == '[') {
        p++;
        a->kind = '[';
        if (p < end && *p == '^') { a->invert=true; p++; }
        if (p == end || *p == ']') return NULL;
        while (p < end && *p != ']') {
            unsigned lo = (unsigned char)*p++, hi = lo;
            if (end-p >= 2 && *p == '-' && p[1]!=']') {
                hi=(unsigned char)p[1]; p+=2;
            }
            if (hi < lo || hi >= 128) return NULL;
            for (unsigned j=lo;j<=hi;j++) a->set[j] = 1;
        }
        if (p == end) return NULL;
        p++;
    } else if (*p == '.') {
        a->kind = *p++;
    } else {
        if (*p == '\\') {
            if (++p == end) return NULL;
            if (strchr("dws",*p)) a->kind = *p;
            else if (!strchr("^$.[]()|?+*{}\\-",*p)) return NULL;
        } else if (strchr("^$*+?()|{}",*p)) return NULL;
        p += utf8_decode(p,(size_t)(end-p),&a->literal);
    }
    if (p < end && strchr("*+?",*p)) a->quant=*p++;
    return p;
}

static void earlier(size_t *dst, size_t i) { if (i < *dst) *dst = i; }

static bool run_pattern(VM *vm, Value *args, Value *out, bool full) {
    const char *p = text_arg(args[0]);
    if (!p || !IS_STRING(args[1])) return vm_error(vm,"regex: expected pattern and text");
    const char *end=p+strlen(p);
    bool left=full, right=full;
    if (p < end && *p == '^') { left=true; p++; }
    Atom atoms[MAX_ATOMS] = {0};
    size_t n=0;
    while (p < end) {
        if (p+1 == end && *p == '$') { right=true; break; }
        if (n == MAX_ATOMS || !(p=atom(p,end,&atoms[n++])))
            return vm_error(vm,"regex: invalid or unsupported pattern (max 256 atoms)");
    }
    ObjString *s=AS_STRING(args[1]);
    if (s->count > MAX_STEPS/(n+1)) return vm_error(vm,"regex: input too large");
    size_t states[2][MAX_ATOMS+1], *current=states[0], *next=states[1];
    size_t best=SIZE_MAX, last=0;
    memset(current,0xff,(n+1)*sizeof *current);
    for (size_t pos=0;;) {
        if (!pos || !left) earlier(current,pos);
        for (size_t i=0;i<n;i++)
            if (atoms[i].quant=='*' || atoms[i].quant=='?') earlier(current+i+1,current[i]);
        if (current[n]!=SIZE_MAX && current[n]<=best && (!right || pos==s->length)) {
            best=current[n]; last=pos;
        }
        if (pos == s->length) break;
        uint32_t cp;
        size_t width=utf8_decode(s->chars+pos,s->length-pos,&cp);
        memset(next,0xff,(n+1)*sizeof *next);
        for (size_t i=0;i<n;i++) {
            if (current[i]==SIZE_MAX || !accepts(atoms+i,cp)) continue;
            earlier(next+i+1,current[i]);
            if (atoms[i].quant=='*' || atoms[i].quant=='+') earlier(next+i,current[i]);
        }
        size_t *swap=current; current=next; next=swap;
        pos+=width;
    }
    if (full) *out=BOOL_VAL(best!=SIZE_MAX);
    else *out=best==SIZE_MAX ? NIL_VAL : OBJ_VAL(string_copy(vm,s->chars+best,last-best));
    return true;
}

static NATIVE(pattern_match) {
    CHECK_ARGS("regex.match",2,2);
    return run_pattern(vm,args,out,true);
}
static NATIVE(pattern_search) {
    CHECK_ARGS("regex.search",2,2);
    return run_pattern(vm,args,out,false);
}
const Binding regex_functions[] = {{"match",pattern_match},{"search",pattern_search},{NULL,NULL}};
