#include "norf.h"
#include "lexer.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#define TERMINAL() _isatty(_fileno(stdin))
#else
#include <unistd.h>
#define TERMINAL() isatty(STDIN_FILENO)
#endif

static void usage(FILE *stream) {
    fputs("Norf " NORF_VERSION "\n"
          "Usage: norf [file.norf | -] [arguments...]\n"
          "       norf -e 'code' [arguments...]\n"
          "       norf check file.norf | --check file.norf\n"
          "       norf fmt file.norf     (formatted source to stdout)\n"
          "       norf pkg <init|add|install|list|update|remove> [arguments...]\n"
          "       norf --repl | --version | --help\n"
          "With no arguments, read stdin or start the interactive console.\n",
          stream);
}

static bool incomplete(const char *source) {
    Lexer lexer;
    lexer_init(&lexer, source);
    int nesting = 0;
    for (;;) {
        Token t = lexer_next(&lexer);
        switch (t.kind) {
        case TK_END: return nesting > 0;
        case TK_LPAREN: case TK_LBRACE: case TK_LBRACKET: nesting++; break;
        case TK_RPAREN: case TK_RBRACE: case TK_RBRACKET: nesting--; break;
        case TK_ERROR:
            return !strcmp(t.start, "unterminated block comment") ||
                   !strcmp(t.start, "unterminated string");
        default: break;
        }
    }
}

static int repl(VM *vm) {
    vm->repl = true;
    puts("Norf " NORF_VERSION " | :quit to exit");
    size_t n = 0, cap = 256;
    char *source = xrealloc(NULL, cap + 1);
    for (;;) {
        fputs(n ? "... " : ">>> ", stdout);
        fflush(stdout);
        int c;
        while ((c = getchar()) != EOF) {
            if (n == NORF_MAX_ITEMS) {
                fputs("input exceeds 16 MiB\n", stderr);
                free(source);
                return 1;
            }
            if (n == cap) {
                cap *= 2;
                source = xrealloc(source, cap + 1);
            }
            source[n++] = (char)c;
            if (c == '\n') break;
        }
        source[n] = '\0';
        if (!strcmp(source, ":quit\n") || !strcmp(source, ":quit") ||
            !strcmp(source, ":quit\r\n")) break;
        if (c != EOF && incomplete(source)) continue;
        if (n) {
            vm_run(vm, source, n, "<repl>", false);
            n = 0;
            if (vm->allocated > vm->next_gc) gc_collect(vm);
        }
        if (c == EOF) { putchar('\n'); break; }
    }
    free(source);
    return ferror(stdin) ? 1 : 0;
}

static int run_file(VM *vm, const char *path, bool check, bool fmt) {
    bool from_stdin = !strcmp(path, "-");
    FILE *stream = from_stdin ? stdin : norf_fopen(path, "rb");
    if (!stream) { fprintf(stderr, "norf: %s: %s\n", path, strerror(errno)); return 2; }
    if (from_stdin) path = "<stdin>";
    size_t n;
    char *src = read_source(vm, stream, path, &n);
    if (!from_stdin) fclose(stream);
    if (!src) { fprintf(stderr, "norf: %s\n", vm->error); return 2; }
    bool ok = vm_run(vm, src, n, path, check);
    if (ok && fmt) ok = format_source(src, n);
    free(src);
    return ok ? 0 : 1;
}

int norf_main(int argc, char **argv) {
    const char *arg = argc > 1 ? argv[1] : "-";
    if (!strcmp(arg, "--help") || !strcmp(arg, "-h")) { usage(stdout); return 0; }
    if (!strcmp(arg, "--version") || !strcmp(arg, "-v")) { puts("Norf " NORF_VERSION); return 0; }
    bool console = !strcmp(arg, "--repl") || (argc == 1 && TERMINAL());
    bool tool = argc > 1 && (!strcmp(arg, "pkg") || !strcmp(arg, "fmt") || !strcmp(arg, "check"));
    bool fmt = tool && !strcmp(arg, "fmt");
    bool check = !strcmp(arg, "--check") || (tool && strcmp(arg, "pkg"));
    bool eval = !strcmp(arg, "-e");
    if ((check && argc != 3) || (eval && argc < 3) || (console && argc > 2) ||
        (!console && !check && !eval && *arg == '-' && arg[1])) {
        usage(stderr);
        return 2;
    }
    char *fallback[] = {"-", NULL};
#ifdef _WIN32
    // Text mode translates CR/LF even inside raw string literals.
    if (fmt && (_setmode(_fileno(stdout), _O_BINARY) == -1 ||
                (!strcmp(argv[2], "-") && _setmode(_fileno(stdin), _O_BINARY) == -1))) {
        perror("norf fmt");
        return 2;
    }
#endif
    VM vm;
    if (tool && !strcmp(arg, "pkg")) {
        vm_init(&vm, argc - 1, argv + 1);
        bool ok = run_packages(&vm);
        vm_free(&vm);
        return ok ? 0 : 1;
    }
    if (argc == 1) vm_init(&vm, 1, fallback);
    else if (eval) {
        char *code = argv[2];
        argv[2] = "-e";
        vm_init(&vm, argc - 2, argv + 2);
        int status = vm_run(&vm, code, strlen(code), "<eval>", false) ? 0 : 1;
        argv[2] = code;
        vm_free(&vm);
        return status;
    } else vm_init(&vm, argc - 1, argv + 1);
    int status = console ? repl(&vm) : run_file(&vm, check ? argv[2] : arg, check, fmt);
    vm_free(&vm);
    return status;
}
