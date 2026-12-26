#include "lexer.h"

#include <string.h>

void lexer_init(Lexer *lexer, const char *source) {
    if (strncmp(source, "\xef\xbb\xbf", 3) == 0) source += 3;
    *lexer = (Lexer){source, source, 1, 0};
}

static bool take(Lexer *lexer, char c) {
    if (*lexer->cursor != c) return false;
    lexer->cursor++;
    return true;
}

static bool newline(Lexer *lexer) {
    if (take(lexer, '\r')) {
        take(lexer, '\n');
    } else if (!take(lexer, '\n')) {
        return false;
    }
    lexer->line++;
    lexer->column_bias = 0;
    lexer->line_start = lexer->cursor;
    return true;
}

static Token token_at(Lexer *lexer, int previous_line) {
    return (Token){TK_END, lexer->cursor, 0, lexer->line,
                   (int)(lexer->cursor - lexer->line_start) + lexer->column_bias + 1,
                   lexer->line != previous_line};
}

static Token invalid(Token token, const char *message) {
    token.kind = TK_ERROR;
    token.start = message;
    token.length = strlen(message);
    return token;
}

static int digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 16;
}

static bool name_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           c == '_' || (unsigned char)c >= 0x80;
}

static TokenKind identifier(const char *text, size_t length) {
    static const struct {
        const char *text;
        TokenKind kind;
    } words[] = {
        {"package", TK_PACKAGE}, {"import", TK_IMPORT}, {"var", TK_VAR},
        {"func", TK_FUNC}, {"return", TK_RETURN}, {"if", TK_IF}, {"else", TK_ELSE},
        {"for", TK_FOR}, {"break", TK_BREAK}, {"continue", TK_CONTINUE},
        {"or", TK_OR}, {"and", TK_AND}, {"not", TK_NOT}, {"in", TK_IN},
        {"nil", TK_NIL}, {"true", TK_TRUE}, {"false", TK_FALSE}
    };
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++) {
        if (strlen(words[i].text) == length && !memcmp(text, words[i].text, length))
            return words[i].kind;
    }
    return TK_IDENTIFIER;
}

static bool digits(Lexer *lexer, int base) {
    if (digit(*lexer->cursor) >= base) return false;
    while (digit(*lexer->cursor) < base) {
        lexer->cursor++;
        if (take(lexer, '_') && digit(*lexer->cursor) >= base) return false;
    }
    return true;
}

static Token number(Lexer *lexer, Token token) {
    token.kind = TK_INTEGER;
    int base = 10;
    if (*lexer->cursor == '0') {
        switch (lexer->cursor[1]) {
            case 'x': case 'X': base = 16; break;
            case 'b': case 'B': base = 2; break;
            case 'o': case 'O': base = 8; break;
        }
    }
    if (base != 10) lexer->cursor += 2;
    if ((base != 10 || *lexer->cursor != '.') && !digits(lexer, base))
        return invalid(token, "expected digits in number");
    if (base == 10) {
        if (*lexer->cursor == '.' && digit(lexer->cursor[1]) < 10) {
            lexer->cursor++;
            if (!digits(lexer, 10)) return invalid(token, "invalid fraction");
            token.kind = TK_FLOAT;
        }
        if (take(lexer, 'e') || take(lexer, 'E')) {
            if (!take(lexer, '-')) take(lexer, '+');
            if (!digits(lexer, 10)) return invalid(token, "invalid exponent");
            token.kind = TK_FLOAT;
        }
    }
    if (digit(*lexer->cursor) < 10 || name_start(*lexer->cursor))
        return invalid(token, "invalid character in number");
    token.length = (size_t)(lexer->cursor - token.start);
    return token;
}

static Token quoted(Lexer *lexer, Token token, char quote) {
    while (*lexer->cursor && *lexer->cursor != quote) {
        if (newline(lexer)) {
            if (quote != '`') return invalid(token, "newline in quoted string");
            continue;
        }
        if (quote != '`' && take(lexer, '\\')) {
            if (!*lexer->cursor || newline(lexer))
                return invalid(token, "unfinished string escape");
        }
        lexer->cursor++;
    }
    if (!take(lexer, quote)) return invalid(token, "unterminated string");
    token.kind = TK_STRING;
    token.length = (size_t)(lexer->cursor - token.start);
    return token;
}

Token lexer_next(Lexer *lexer) {
    int previous_line = lexer->line;
    for (;;) {
        char c = *lexer->cursor;
        if (c == ' ' || c == '\t' || c == '\v' || c == '\f') {
            lexer->cursor++;
        } else if (c == '#' || (c == '/' && lexer->cursor[1] == '/')) {
            while (*lexer->cursor && *lexer->cursor != '\r' && *lexer->cursor != '\n')
                lexer->cursor++;
        } else if (c == '/' && lexer->cursor[1] == '*') {
            Token comment = token_at(lexer, previous_line);
            lexer->cursor += 2;
            int depth = 1;
            while (depth) {
                if (!*lexer->cursor) return invalid(comment, "unterminated block comment");
                if (*lexer->cursor == '*' && lexer->cursor[1] == '/') {
                    depth--;
                    lexer->cursor += 2;
                } else if (*lexer->cursor == '/' && lexer->cursor[1] == '*') {
                    depth++;
                    lexer->cursor += 2;
                } else if (!newline(lexer)) {
                    lexer->cursor++;
                }
            }
        } else if (!newline(lexer)) {
            break;
        }
    }
    Token token = token_at(lexer, previous_line);
    char c = *lexer->cursor;
    if (!c) return token;
    if (name_start(c)) {
        lexer->cursor++;
        while (name_start(*lexer->cursor) || digit(*lexer->cursor) < 10)
            lexer->cursor++;
        token.length = (size_t)(lexer->cursor - token.start);
        token.kind = identifier(token.start, token.length);
        return token;
    }
    if (digit(c) < 10 || (c == '.' && digit(lexer->cursor[1]) < 10))
        return number(lexer, token);

    lexer->cursor++;
    switch (c) {
        case '\'': case '"': case '`': return quoted(lexer, token, c);
        case '(': token.kind = TK_LPAREN; break;
        case ')': token.kind = TK_RPAREN; break;
        case '[': token.kind = TK_LBRACKET; break;
        case ']': token.kind = TK_RBRACKET; break;
        case '{': token.kind = TK_LBRACE; break;
        case '}': token.kind = TK_RBRACE; break;
        case '.': token.kind = TK_DOT; break;
        case ',': token.kind = TK_COMMA; break;
        case ';': token.kind = TK_SEMICOLON; break;
        case ':': token.kind = take(lexer, '=') ? TK_DECLARE : TK_COLON; break;
        case '=': token.kind = take(lexer, '=') ? TK_EQUAL : TK_ASSIGN; break;
        case '!': token.kind = take(lexer, '=') ? TK_NOT_EQUAL : TK_NOT; break;
        case '<': token.kind = take(lexer, '=') ? TK_LESS_EQUAL : TK_LESS; break;
        case '>': token.kind = take(lexer, '=') ? TK_GREATER_EQUAL : TK_GREATER; break;
        case '/': token.kind = take(lexer, '=') ? TK_SLASH_ASSIGN : TK_SLASH; break;
        case '%': token.kind = take(lexer, '=') ? TK_PERCENT_ASSIGN : TK_PERCENT; break;
        case '+':
            token.kind = take(lexer, '+') ? TK_INCREMENT :
                         take(lexer, '=') ? TK_PLUS_ASSIGN : TK_PLUS;
            break;
        case '-':
            token.kind = take(lexer, '-') ? TK_DECREMENT :
                         take(lexer, '=') ? TK_MINUS_ASSIGN : TK_MINUS;
            break;
        case '*':
            if (take(lexer, '*'))
                token.kind = take(lexer, '=') ? TK_POWER_ASSIGN : TK_POWER;
            else
                token.kind = take(lexer, '=') ? TK_STAR_ASSIGN : TK_STAR;
            break;
        case '&':
            if (!take(lexer, '&')) return invalid(token, "expected '&&'");
            token.kind = TK_AND;
            break;
        case '|':
            if (!take(lexer, '|')) return invalid(token, "expected '||'");
            token.kind = TK_OR;
            break;
        default: return invalid(token, "unexpected character");
    }
    token.length = (size_t)(lexer->cursor - token.start);
    return token;
}
