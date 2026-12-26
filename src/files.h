#ifndef NORF_FILES_H
#define NORF_FILES_H
#include "lib.h"
enum FileKind { MISSING, REGULAR, DIRECTORY, OTHER };
enum FileKind file_kind(const char *path);
bool file_mkdir(const char *path);
bool file_move(const char *from, const char *to);
bool file_remove(const char *path, bool dir);
ObjList *file_list(VM *vm, const char *path);
char *file_join(const char *base, const char *name);
#ifdef _WIN32
wchar_t *norf_wide(const char *text);
char *norf_utf8(const wchar_t *s);
#endif
static inline const char *text_arg(Value v) {
    return IS_STRING(v) && !memchr(AS_STRING(v)->chars, 0, AS_STRING(v)->length) ? AS_STRING(v)->chars : NULL;
}
#endif
