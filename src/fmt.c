#include "norf.h"
#include "lexer.h"
#include <stdlib.h>
#include <string.h>

// Reindent complete lines without rewriting strings or the interior of a block
// comment. The formatter only writes stdout, so failed checks cannot truncate a file.
static int change(TokenKind k) {
    if (k == TK_LBRACE || k == TK_LBRACKET || k == TK_LPAREN) return 1;
    if (k == TK_RBRACE || k == TK_RBRACKET || k == TK_RPAREN) return -1;
    return 0;
}

bool format_source(const char *src, size_t size) {
    const char *end = src + size;
    if (size >= 3 && !memcmp(src,"\xef\xbb\xbf",3)) src += 3;
    Lexer scanner;
    lexer_init(&scanner, src);
    Token next = lexer_next(&scanner);
    int depth = 0;
    for (const char *p = src; p < end; ) {
        const char *eol = memchr(p, '\n', (size_t)(end - p));
        if (!eol) eol = end;
        const char *q = p;
        while (q < eol && (*q == ' ' || *q == '\t')) q++;
        bool inside = scanner.cursor > p && next.start < p;
        if (!inside && q < eol && *q != '\r') {
            int indent = depth - (q == next.start && change(next.kind) < 0);
            for (int i = 0; i < indent; i++) fputs("    ", stdout);
        }
        while (next.kind != TK_END && next.start < eol) {
            depth += change(next.kind);
            if (scanner.cursor > eol) break;
            next = lexer_next(&scanner);
        }
        const char *stop = eol;
        if (scanner.cursor <= eol || next.start >= eol) {
            while (stop > q && (stop[-1] == ' ' || stop[-1] == '\t' || stop[-1] == '\r')) stop--;
        }
        if (inside) q = p;
        fwrite(q, 1, (size_t)(stop - q), stdout);
        fputc('\n', stdout);
        p = eol < end ? eol + 1 : end;
    }
    return !ferror(stdout);
}
