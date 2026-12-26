#ifndef NORF_LEXER_H
#define NORF_LEXER_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    TK_END, TK_ERROR, TK_IDENTIFIER, TK_STRING, TK_INTEGER, TK_FLOAT,
    TK_LPAREN, TK_RPAREN, TK_LBRACKET, TK_RBRACKET, TK_LBRACE, TK_RBRACE,
    TK_COMMA, TK_DOT, TK_SEMICOLON, TK_COLON, TK_DECLARE,
    TK_ASSIGN, TK_PLUS_ASSIGN, TK_MINUS_ASSIGN, TK_STAR_ASSIGN, TK_SLASH_ASSIGN,
    TK_PERCENT_ASSIGN, TK_POWER_ASSIGN, TK_INCREMENT, TK_DECREMENT,
    TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_PERCENT, TK_POWER,
    TK_NOT, TK_EQUAL, TK_NOT_EQUAL, TK_GREATER, TK_GREATER_EQUAL, TK_LESS, TK_LESS_EQUAL,
    TK_OR, TK_AND, TK_IN, TK_NIL, TK_TRUE, TK_FALSE,
    TK_PACKAGE, TK_IMPORT, TK_VAR, TK_FUNC, TK_RETURN, TK_IF, TK_ELSE, TK_FOR,
    TK_BREAK, TK_CONTINUE
} TokenKind;

typedef struct {
    TokenKind kind;
    const char *start;
    size_t length;
    int line, column;
    bool newline;  // A line break occurred in whitespace before this token.
} Token;

typedef struct {
    const char *cursor, *line_start;
    int line, column_bias;  // Initial byte offset of an interpolated expression.
} Lexer;

void lexer_init(Lexer *lexer, const char *source);
Token lexer_next(Lexer *lexer);

#endif
