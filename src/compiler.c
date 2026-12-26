#include "norf.h"
#include "lexer.h"

#include <math.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

// The compiler emits stack instructions in one pass. Each active function
// resolves its own locals and records captures through its enclosing functions.
typedef struct {
    Token name;
    int depth;
    bool captured;
} Local;

typedef struct {
    bool local;
    int index;
} Capture;

typedef struct Break {
    int jump;
    struct Break *next;
} Break;

typedef struct Loop {
    struct Loop *parent;
    Break *breaks;
    int depth, resume;
} Loop;

typedef struct Compiler {
    struct Compiler *parent;
    ObjFunction *function;
    Loop *loop;
    Local *locals;
    int count, capacity, depth;
    Capture captures[UINT8_MAX + 1];
} Compiler;

// Parser-owned scratch storage is released even on a syntax error. Objects
// referenced by bytecode are allocated independently in the VM heap.
typedef union Temp {
    union Temp *previous;
    max_align_t alignment;
} Temp;

typedef struct {
    VM *vm;
    const char *path, *source;
    Lexer lexer;
    Token current, previous;
    int nesting;
    Compiler *compiler;
    Temp *temps;
    jmp_buf error;
} Parser;

static void *temporary(Parser *p, size_t size) {
    Temp *temp = xrealloc(NULL, sizeof(Temp) + size);
    temp->previous = p->temps;
    p->temps = temp;
    return temp + 1;
}

static void release(Parser *p, Temp *until) {
    while (p->temps != until) {
        Temp *temp = p->temps;
        p->temps = temp->previous;
        free(temp);
    }
}

static const char *suggestion(const char *error) {
    if (strstr(error, "interpolat")) return "Put an expression in { } or escape braces with {{ and }}.";
    if (strstr(error, "required parameter")) return "Place required parameters before optional ones.";
    if (strstr(error, "parameter")) return "Use func name(x, y = 0) { ... }.";
    if (strstr(error, "after statement")) return "Use a newline between statements or check for a missing operator.";
    if (strstr(error, "expected expression")) return "Provide a value, variable or function call here.";
    if (strstr(error, "string")) return "Check the closing quote and escaped characters.";
    if (strstr(error, "already declared")) return "Use = to update a variable instead of declaring it again.";
    if (strstr(error, "catch")) return "Use try { ... } catch err { ... }.";
    if (strstr(error, "outside loop")) return "Use break and continue inside a for loop.";
    return "Check the highlighted token and the preceding delimiters.";
}

static _Noreturn void fail(Parser *p, Token where, const char *message) {
    // The scanner keeps byte offsets. Count UTF-8 characters only for errors.
    const char *line = p->source;
    for (int i = 1; i < where.line; i++) {
        line += strcspn(line, "\r\n");
        if (*line == '\r') line++;
        if (*line == '\n') line++;
    }
    if (where.column < 1) where.column = 1;
    int column = where.column;
    for (int i = 0; i < where.column - 1; i++)
        if ((line[i] & 0xc0) == 0x80) column--;
    // Bound the excerpt, preserve UTF-8 boundaries and avoid terminal escapes.
    size_t at = where.column > 0 ? (size_t)where.column - 1 : 0;
    size_t start = at > 64 ? at - 64 : 0;
    while ((line[start] & 0xc0) == 0x80) start++;
    char excerpt[161], padding[161];
    size_t n = 0, indent = 0;
    while (n < sizeof excerpt - 1 && line[start+n] &&
           line[start+n] != '\n' && line[start+n] != '\r') {
        unsigned char c = (unsigned char)line[start+n];
        if (start+n < at && (c & 0xc0) != 0x80) padding[indent++] = c == '\t' ? '\t' : ' ';
        excerpt[n++] = (c < 32 && c != '\t') || c == 127 ? '?' : (char)c;
    }
    while (n && (line[start+n] & 0xc0) == 0x80) n--;
    excerpt[n] = padding[indent] = '\0';
    vm_error(p->vm, "%s:%d:%d: syntax error: %s\n  %s\n  %s^\n  hint: %s",
             p->path, where.line, column, message, excerpt, padding, suggestion(message));
    longjmp(p->error, 1);
}

static void enter(Parser *p) {
    if (++p->nesting > 128) fail(p, p->current, "nesting too deep");
}

static bool check(Parser *p, TokenKind kind) {
    return p->current.kind == kind;
}

static Token lookahead(Parser *p) {
    Lexer copy = p->lexer;
    return lexer_next(&copy);
}

static Token advance(Parser *p) {
    p->previous = p->current;
    p->current = lexer_next(&p->lexer);
    if (check(p, TK_ERROR)) fail(p, p->current, p->current.start);
    return p->previous;
}

static bool match(Parser *p, TokenKind kind) {
    if (!check(p, kind)) return false;
    advance(p);
    return true;
}

static Token consume(Parser *p, TokenKind kind, const char *message) {
    if (!check(p, kind)) fail(p, p->current, message);
    return advance(p);
}

static bool same_name(Token a, Token b) {
    return a.length == b.length && memcmp(a.start, b.start, a.length) == 0;
}

static bool spelled(Token t, const char *text) {
    return t.length == strlen(text) && memcmp(t.start, text, t.length) == 0;
}

static ObjString *copy_name(Parser *p, Token name) {
    return string_copy(p->vm, name.start, name.length);
}

static Chunk *chunk(Parser *p) {
    return &p->compiler->function->chunk;
}

static void emit(Parser *p, int byte) {
    chunk_write(chunk(p), (uint8_t)byte, p->previous.line);
}

static void word(Parser *p, int n) {
    emit(p, n >> 8);
    emit(p, n & 255);
}

static void instruction(Parser *p, OpCode opcode, int operand) {
    emit(p, (int)opcode);
    word(p, operand);
}

static int constant(Parser *p, Value value) {
    int index = chunk_constant(chunk(p), value);
    if (index < 0 || index > UINT16_MAX)
        fail(p, p->previous, "too many constants in one function");
    return index;
}

static void literal(Parser *p, Value value) {
    instruction(p, OP_CONSTANT, constant(p, value));
}

static int placeholder(Parser *p) {
    word(p, 0);
    return chunk(p)->count;
}

static int jump(Parser *p, OpCode opcode) {
    emit(p, (int)opcode);
    return placeholder(p);
}

static void patch(Parser *p, int after) {
    Chunk *code = chunk(p);
    int distance = code->count - after;
    if (distance > UINT16_MAX) fail(p, p->previous, "jump too long");
    code->code[after - 2] = (uint8_t)(distance >> 8);
    code->code[after - 1] = (uint8_t)distance;
}

static void repeat(Parser *p, int target) {
    int distance = chunk(p)->count + 3 - target;
    if (distance > UINT16_MAX) fail(p, p->previous, "loop too large");
    instruction(p, OP_LOOP, distance);
}

static void add_local(Parser *p, Token name) {
    Compiler *c = p->compiler;
    for (int i = c->count - 1; i >= 0 && c->locals[i].depth == c->depth; i--) {
        if (name.length && same_name(name, c->locals[i].name))
            fail(p, name, "name already declared in this scope");
    }
    if (c->count > UINT16_MAX) fail(p, name, "too many local variables");
    if (c->count == c->capacity) {
        c->capacity = c->capacity ? c->capacity * 2 : 8;
        Local *locals = temporary(p, (size_t)c->capacity * sizeof *locals);
        if (c->count) memcpy(locals, c->locals, (size_t)c->count * sizeof *locals);
        c->locals = locals;
    }
    c->locals[c->count++] = (Local){name, c->depth, false};
}

static void bind(Parser *p, Token name) {
    if (p->compiler->depth) {
        add_local(p, name);
    } else {
        instruction(p, OP_DEFINE_GLOBAL, constant(p, OBJ_VAL(copy_name(p, name))));
    }
}

static int find_local(Compiler *c, Token name) {
    for (int i = c->count - 1; i >= 0; i--)
        if (same_name(name, c->locals[i].name)) return i;
    return -1;
}

static int capture(Parser *p, Compiler *c, Token name) {
    if (!c->parent) return -1;
    int index = find_local(c->parent, name);
    bool local = index >= 0;
    if (local) {
        c->parent->locals[index].captured = true;
    } else {
        index = capture(p, c->parent, name);
        if (index < 0) return -1;
    }
    int count = c->function->upvalue_count;
    for (int i = 0; i < count; i++) {
        if (c->captures[i].local == local && c->captures[i].index == index) return i;
    }
    if (count > UINT8_MAX) fail(p, name, "too many captured variables");
    c->captures[count] = (Capture){local, index};
    return c->function->upvalue_count++;
}

static void begin_scope(Parser *p) {
    p->compiler->depth++;
}

// A break or continue emits the same cleanup as normal block exit, but
// compilation continues inside the block with its original set of locals.
static int unwind(Parser *p, int depth) {
    Compiler *c = p->compiler;
    int i = c->count;
    while (i > 0 && c->locals[i - 1].depth > depth) {
        i--;
        emit(p, c->locals[i].captured ? OP_CLOSE_UPVALUE : OP_POP);
    }
    return i;
}

static void end_scope(Parser *p) {
    Compiler *c = p->compiler;
    c->depth--;
    c->count = unwind(p, c->depth);
}

static void begin_function(Parser *p, ObjString *name, ObjString *path) {
    Compiler *c = temporary(p, sizeof *c);
    *c = (Compiler){.parent = p->compiler, .function = function_new(p->vm, name, path)};
    p->compiler = c;
    add_local(p, (Token){0});  // Slot zero holds the calling closure.
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static uint64_t magnitude(Parser *p, Token token) {
    const char *s = token.start;
    const char *end = s + token.length;
    unsigned base = 10;
    if (token.length > 2 && s[0] == '0') {
        switch (s[1]) {
            case 'x': case 'X': base = 16; break;
            case 'b': case 'B': base = 2; break;
            case 'o': case 'O': base = 8; break;
        }
    }
    if (base != 10) s += 2;
    uint64_t n = 0;
    const uint64_t limit = (uint64_t)INT64_MAX + 1;
    for (; s < end; s++) {
        if (*s == '_') continue;
        unsigned d = (unsigned)hex_digit(*s);
        if (n > (limit - d) / base) fail(p, token, "integer literal out of range");
        n = n * base + d;
    }
    return n;
}

static void floating(Parser *p, Token token) {
    char *text = xrealloc(NULL, token.length + 1);
    size_t n = 0;
    for (size_t i = 0; i < token.length; i++)
        if (token.start[i] != '_') text[n++] = token.start[i];
    text[n] = '\0';
    char *end;
    double number = strtod(text, &end);
    bool ok = end == text + n && isfinite(number);
    free(text);
    if (!ok) fail(p, token, "invalid or out-of-range float literal");
    literal(p, FLOAT_VAL(number));
}

static ObjString *decode_string(Parser *p, Token token) {
    const char *s = token.start + 1;
    const char *end = token.start + token.length - 1;
    if (*token.start == '`' || !memchr(s, '\\', (size_t)(end - s)))
        return string_copy(p->vm, s, (size_t)(end - s));

    Temp *before = p->temps;
    char *text = temporary(p, token.length);
    size_t length = 0;
    while (s < end) {
        char c = *s++;
        if (c != '\\') {
            text[length++] = c;
            continue;
        }
        c = *s++;
        switch (c) {
            case '\\': case '"': case '\'': text[length++] = c; break;
            case 'n': text[length++] = '\n'; break;
            case 'r': text[length++] = '\r'; break;
            case 't': text[length++] = '\t'; break;
            case '0': text[length++] = '\0'; break;
            case 'b': text[length++] = '\b'; break;
            case 'f': text[length++] = '\f'; break;
            case 'x': case 'u': case 'U': {
                int width = c == 'x' ? 2 : c == 'u' ? 4 : 8;
                uint32_t cp = 0;
                for (int i = 0; i < width; i++) {
                    if (s == end || hex_digit(*s) < 0)
                        fail(p, token, "invalid hexadecimal escape");
                    cp = (cp << 4) | (uint32_t)hex_digit(*s++);
                }
                size_t bytes = utf8_encode(cp, text + length);
                if (!bytes) fail(p, token, "invalid Unicode code point");
                length += bytes;
                break;
            }
            default: fail(p, token, "unknown string escape");
        }
    }
    ObjString *result = string_copy(p->vm, text, length);
    release(p, before);
    return result;
}

typedef enum {
    PREC_NONE, PREC_ASSIGN, PREC_OR, PREC_AND, PREC_EQUALITY, PREC_COMPARE,
    PREC_SUM, PREC_PRODUCT, PREC_UNARY, PREC_POWER, PREC_ACCESS
} Precedence;

static Precedence precedence(Token token) {
    switch (token.kind) {
        case TK_OR: return PREC_OR;
        case TK_AND: return PREC_AND;
        case TK_EQUAL: case TK_NOT_EQUAL: return PREC_EQUALITY;
        case TK_GREATER: case TK_GREATER_EQUAL: case TK_LESS: case TK_LESS_EQUAL:
        case TK_IN: return PREC_COMPARE;
        case TK_NOT: return token.length == 3 ? PREC_COMPARE : PREC_NONE;
        case TK_PLUS: case TK_MINUS: return PREC_SUM;
        case TK_STAR: case TK_SLASH: case TK_PERCENT: return PREC_PRODUCT;
        case TK_POWER: return PREC_POWER;
        case TK_LPAREN: case TK_LBRACKET: case TK_DOT: return PREC_ACCESS;
        default: return PREC_NONE;
    }
}

static OpCode arithmetic(Parser *p, Token op) {
    switch (op.kind) {
        case TK_PLUS: case TK_PLUS_ASSIGN: case TK_INCREMENT: return OP_ADD;
        case TK_MINUS: case TK_MINUS_ASSIGN: case TK_DECREMENT: return OP_SUBTRACT;
        case TK_STAR: case TK_STAR_ASSIGN: return OP_MULTIPLY;
        case TK_SLASH: case TK_SLASH_ASSIGN: return OP_DIVIDE;
        case TK_PERCENT: case TK_PERCENT_ASSIGN: return OP_MODULO;
        case TK_POWER: case TK_POWER_ASSIGN: return OP_POWER;
        case TK_EQUAL: return OP_EQUAL;
        case TK_NOT_EQUAL: return OP_NOT_EQUAL;
        case TK_GREATER: return OP_GREATER;
        case TK_GREATER_EQUAL: return OP_GREATER_EQUAL;
        case TK_LESS: return OP_LESS;
        case TK_LESS_EQUAL: return OP_LESS_EQUAL;
        case TK_IN: case TK_NOT: return OP_IN;
        default: fail(p, op, "invalid operator");
    }
}

static void function(Parser *p, ObjString *name);
static bool parse(Parser *p, Precedence minimum);

static void expression(Parser *p) {
    parse(p, PREC_OR);
}

static void access_op(Parser *p, OpCode opcode, int operand) {
    emit(p, (int)opcode);
    if (opcode == OP_GET_UPVALUE || opcode == OP_SET_UPVALUE) {
        emit(p, operand);
    } else if (opcode != OP_GET_INDEX && opcode != OP_SET_INDEX) {
        word(p, operand);
    }
}

// Only rewind whole instructions from a known expression boundary. No
// branches or closure metadata are allowed in the patterns fused below.
static void rewind_code(Chunk *c, int start) {
    c->count = start;
    while (c->line_count && c->lines[c->line_count - 1].offset >= start)
        c->line_count--;
}

static int operand_at(const uint8_t *code) {
    return (code[1] << 8) | code[2];
}

// Read, write or update a target. A compound update must evaluate both
// the receiver and any index expression exactly once.
static bool access_target(Parser *p, bool writable, OpCode get, OpCode set, int operand) {
    if (!writable || p->current.newline ||
        p->current.kind < TK_ASSIGN || p->current.kind > TK_DECREMENT) {
        access_op(p, get, operand);
        return false;
    }
    Token op = advance(p);
    int start = chunk(p)->count;
    if (op.kind != TK_ASSIGN) {
        if (get == OP_GET_INDEX) emit(p, OP_DUP2);
        if (get == OP_GET_PROPERTY) emit(p, OP_DUP);
        access_op(p, get, operand);
    }
    if (op.kind == TK_INCREMENT || op.kind == TK_DECREMENT)
        literal(p, INT_VAL(1));
    else
        expression(p);
    Chunk *c = chunk(p);
    if (get == OP_GET_LOCAL && (op.kind == TK_INCREMENT || op.kind == TK_PLUS_ASSIGN) &&
        c->count == start + 6) {
        const uint8_t *rhs = c->code + start + 3;
        if (*rhs == OP_GET_LOCAL || *rhs == OP_CONSTANT) {
            int index = operand_at(rhs);
            OpCode add = *rhs == OP_GET_LOCAL ? OP_ADD_LOCAL : OP_ADD_CONSTANT;
            rewind_code(c, start);
            instruction(p, add, operand);
            word(p, index);
            return true;
        }
    }
    if (op.kind != TK_ASSIGN) emit(p, (int)arithmetic(p, op));
    access_op(p, set, operand);
    return true;
}

static bool variable(Parser *p, Token name, bool writable) {
    int index = find_local(p->compiler, name);
    if (index >= 0) return access_target(p, writable, OP_GET_LOCAL, OP_SET_LOCAL, index);
    index = capture(p, p->compiler, name);
    if (index >= 0) return access_target(p, writable, OP_GET_UPVALUE, OP_SET_UPVALUE, index);
    index = constant(p, OBJ_VAL(copy_name(p, name)));
    return access_target(p, writable, OP_GET_GLOBAL, OP_SET_GLOBAL, index);
}

static bool subscript(Parser *p, bool writable) {
    if (check(p, TK_COLON)) emit(p, OP_NIL);
    else expression(p);
    if (match(p, TK_COLON)) {
        if (check(p, TK_RBRACKET)) emit(p, OP_NIL);
        else expression(p);
        consume(p, TK_RBRACKET, "expected ']' after slice");
        emit(p, OP_SLICE);
        return false;
    }
    consume(p, TK_RBRACKET, "expected ']' after index");
    return access_target(p, writable, OP_GET_INDEX, OP_SET_INDEX, 0);
}

static int arguments(Parser *p, TokenKind close) {
    int count = 0;
    while (!check(p, close)) {
        if (close == TK_RPAREN && count == UINT8_MAX)
            fail(p, p->current, "too many function arguments");
        if (count == UINT16_MAX) fail(p, p->current, "too many items in literal");
        expression(p);
        if (close == TK_RBRACE) {
            consume(p, TK_COLON, "expected ':' after map key");
            expression(p);
        }
        count++;
        if (!match(p, TK_COMMA)) break;
    }
    const char *message = close == TK_RPAREN ? "expected ')' after arguments" :
                          close == TK_RBRACKET ? "expected ']' after list" :
                          "expected '}' after map";
    consume(p, close, message);
    return count;
}

// Use the regular expression parser on the quoted text, bounded by a private
// terminator. Nested maps and function literals keep their normal grammar.
static void formatted(Parser *p, Token token) {
    Lexer outer = p->lexer;
    Token following = p->current;
    Temp *before = p->temps;
    char *text = temporary(p, token.length);
    memcpy(text, token.start, token.length - 1);
    char *end = text + token.length - 1;
    *end = '\0';
    char *s = text + 1;
    int count = 0;
    while (s < end) {
        char *start = s;
        char *dest = start;
        while (s < end) {
            if (*s == '{' || *s == '}') {
                if (*s != s[1]) break;
                s++;  // Doubled braces contribute one literal character.
            }
            *dest++ = *s++;
        }
        if (dest > start) {
            Token part = token;
            part.start = start - 1;
            part.column += (int)(start - text) - 1;
            part.length = (size_t)(dest - start) + 2;
            literal(p, OBJ_VAL(decode_string(p, part)));
            count++;
        }
        if (s == end) break;
        if (*s == '}') {
            token.column += (int)(s - text);
            fail(p, token, "unmatched '}' in interpolation");
        }
        p->lexer = (Lexer){s + 1, text, token.line, token.column - 1};
        advance(p);
        if (check(p, TK_RBRACE) || check(p, TK_END))
            fail(p, p->current, "expected an interpolated expression");
        expression(p);
        if (!check(p, TK_RBRACE)) fail(p, p->current, "expected '}' after interpolated expression");
        emit(p, OP_STRINGIFY);
        count++;
        s = text + (p->lexer.cursor - text);
        if (count > UINT16_MAX) fail(p, token, "too many interpolation parts");
    }
    p->lexer = outer;
    p->current = following;
    p->previous = token;
    if (count > UINT16_MAX) fail(p, token, "too many interpolation parts");
    if (count == 0) literal(p, OBJ_VAL(string_cstr(p->vm, "")));
    if (count > 1) instruction(p, OP_INTERPOLATE, count);
    release(p, before);
}

static bool prefix(Parser *p, bool writable) {
    Token first = advance(p);
    switch (first.kind) {
        case TK_NIL: emit(p, OP_NIL); break;
        case TK_TRUE: emit(p, OP_TRUE); break;
        case TK_FALSE: emit(p, OP_FALSE); break;
        case TK_INTEGER: {
            uint64_t n = magnitude(p, first);
            if (n > INT64_MAX) fail(p, first, "integer literal out of range");
            literal(p, INT_VAL((int64_t)n));
            break;
        }
        case TK_FLOAT: floating(p, first); break;
        case TK_STRING: literal(p, OBJ_VAL(decode_string(p, first))); break;
        case TK_IDENTIFIER:
            if (check(p, TK_STRING) && *p->current.start != '`' && spelled(first, "f") &&
                first.start + first.length == p->current.start) {
                formatted(p, advance(p));
                break;
            }
            return variable(p, first, writable);
        case TK_FUNC: function(p, string_cstr(p->vm, "<anonymous>")); break;
        case TK_LPAREN:
            expression(p);
            consume(p, TK_RPAREN, "expected ')' after expression");
            break;
        case TK_LBRACKET: instruction(p, OP_LIST, arguments(p, TK_RBRACKET)); break;
        case TK_LBRACE: instruction(p, OP_MAP, arguments(p, TK_RBRACE)); break;
        case TK_MINUS:
            if (check(p, TK_INTEGER) && magnitude(p, p->current) > INT64_MAX) {
                advance(p);
                literal(p, INT_VAL(INT64_MIN));
            } else {
                parse(p, PREC_UNARY);
                emit(p, OP_NEGATE);
            }
            break;
        case TK_PLUS:
            literal(p, INT_VAL(0));
            parse(p, PREC_UNARY);
            emit(p, OP_ADD);
            break;
        case TK_NOT:
            parse(p, first.length == 3 ? PREC_EQUALITY : PREC_UNARY);
            emit(p, OP_NOT);
            break;
        default: fail(p, first, "expected expression");
    }
    return false;
}

static bool infix(Parser *p, Precedence level, bool writable) {
    Token op = advance(p);
    switch (op.kind) {
        case TK_LPAREN: {
            int count = arguments(p, TK_RPAREN);
            emit(p, OP_CALL);
            emit(p, count);
            break;
        }
        case TK_DOT: {
            Token name = consume(p, TK_IDENTIFIER, "expected property name after '.'");
            int key = constant(p, OBJ_VAL(copy_name(p, name)));
            if (check(p, TK_LPAREN) && !p->current.newline) {
                instruction(p, OP_GET_METHOD, key);
                break;
            }
            return access_target(p, writable, OP_GET_PROPERTY, OP_SET_PROPERTY, key);
        }
        case TK_LBRACKET: return subscript(p, writable);
        case TK_AND: case TK_OR: {
            int skip = jump(p, op.kind == TK_AND ? OP_JUMP_IF_FALSE : OP_JUMP_IF_TRUE);
            emit(p, OP_POP);
            parse(p, (Precedence)(level + 1));
            patch(p, skip);
            break;
        }
        default:
            if (op.kind == TK_NOT) consume(p, TK_IN, "expected 'in' after 'not'");
            parse(p, op.kind == TK_POWER ? level : (Precedence)(level + 1));
            emit(p, (int)arithmetic(p, op));
            if (op.kind == TK_NOT) emit(p, OP_NOT);
            break;
    }
    return false;
}

// Only the outermost expression of a simple statement may assign.
static bool parse(Parser *p, Precedence minimum) {
    enter(p);
    bool writable = minimum == PREC_ASSIGN;
    bool assigned = prefix(p, writable);
    while (!assigned && !p->current.newline) {
        Precedence level = precedence(p->current);
        if (level < minimum) break;
        assigned = infix(p, level, writable);
    }
    p->nesting--;
    return assigned;
}

static void declaration(Parser *p);

static void body(Parser *p) {
    consume(p, TK_LBRACE, "expected '{' to start block");
    while (!check(p, TK_RBRACE)) {
        if (check(p, TK_END)) fail(p, p->current, "expected '}' to end block");
        declaration(p);
    }
    advance(p);
}

static void block(Parser *p) {
    begin_scope(p);
    body(p);
    end_scope(p);
}

static void finish_function(Parser *p) {
    emit(p, OP_NIL);
    emit(p, OP_RETURN);
    Chunk *code = chunk(p);
    obj_grow(&p->compiler->function->obj,
             (size_t)code->capacity * sizeof *code->code +
             (size_t)code->line_capacity * sizeof *code->lines +
             (size_t)code->constant_capacity * sizeof *code->constants);
}

static void function(Parser *p, ObjString *name) {
    Temp *before = p->temps;
    begin_function(p, name, p->compiler->function->path);
    Compiler *nested = p->compiler;
    ObjFunction *fn = nested->function;
    begin_scope(p);
    consume(p, TK_LPAREN, "expected '(' before parameters");
    while (!check(p, TK_RPAREN)) {
        if (fn->arity == UINT8_MAX) fail(p, p->current, "too many function parameters");
        Token param = consume(p, TK_IDENTIFIER, "expected parameter name");
        // Omitted arguments are evaluated once per call, left to right.
        // Previously supplied values (including nil) occupy their slots already.
        if (match(p, TK_ASSIGN)) {
            emit(p, OP_DEFAULT);
            emit(p, fn->arity + 1);
            int skip = placeholder(p);
            expression(p);
            patch(p, skip);
        } else {
            if (fn->required != fn->arity)
                fail(p, param, "required parameter after a default value");
            fn->required++;
        }
        add_local(p, param);
        fn->arity++;
        if (!match(p, TK_COMMA)) break;
    }
    consume(p, TK_RPAREN, "expected ')' after parameters");
    body(p);
    finish_function(p);
    p->compiler = nested->parent;
    instruction(p, OP_CLOSURE, constant(p, OBJ_VAL(fn)));
    for (int i = 0; i < fn->upvalue_count; i++) {
        emit(p, nested->captures[i].local);
        word(p, nested->captures[i].index);
    }
    release(p, before);
}

static void named_function(Parser *p) {
    advance(p);
    Token name = consume(p, TK_IDENTIFIER, "expected function name");
    bool local = p->compiler->depth > 0;
    // A nested named function can refer to its own closure.
    if (local) add_local(p, name);
    function(p, copy_name(p, name));
    if (!local) bind(p, name);
}

typedef enum { SIMPLE_BINDING, SIMPLE_ASSIGNMENT, SIMPLE_VALUE } Simple;

static bool short_declaration(Parser *p) {
    if (!check(p, TK_IDENTIFIER)) return false;
    Token next = lookahead(p);
    return !next.newline && next.kind == TK_DECLARE;
}

static Simple simple(Parser *p) {
    if (match(p, TK_VAR)) {
        Token name = consume(p, TK_IDENTIFIER, "expected variable name");
        if (match(p, TK_ASSIGN)) expression(p);
        else emit(p, OP_NIL);
        bind(p, name);
        return SIMPLE_BINDING;
    }
    if (short_declaration(p)) {
        Token name = advance(p);
        advance(p);
        expression(p);
        bind(p, name);
        return SIMPLE_BINDING;
    }
    return parse(p, PREC_ASSIGN) ? SIMPLE_ASSIGNMENT : SIMPLE_VALUE;
}

static void if_statement(Parser *p) {
    enter(p);
    begin_scope(p);
    Simple init = simple(p);
    if (match(p, TK_SEMICOLON)) {
        if (init == SIMPLE_VALUE) emit(p, OP_POP);
        expression(p);
    } else if (init != SIMPLE_VALUE) {
        fail(p, p->current, "expected ';' and condition after if initializer");
    }
    int otherwise = jump(p, OP_JUMP_IF_FALSE);
    emit(p, OP_POP);
    block(p);
    int done = jump(p, OP_JUMP);
    patch(p, otherwise);
    emit(p, OP_POP);
    if (match(p, TK_ELSE)) {
        if (match(p, TK_IF)) if_statement(p);
        else block(p);
    }
    patch(p, done);
    end_scope(p);
    p->nesting--;
}

static bool iterator_header(Parser *p) {
    if (!check(p, TK_IDENTIFIER)) return false;
    Lexer copy = p->lexer;
    Token next = lexer_next(&copy);
    if (next.newline) return false;
    if (next.kind == TK_COMMA || next.kind == TK_IN) return true;
    if (next.kind != TK_DECLARE) return false;
    Token keyword = lexer_next(&copy);
    return keyword.kind == TK_IDENTIFIER && spelled(keyword, "range");
}

static void iteration(Parser *p, Loop *loop) {
    Token first = advance(p);
    Token second = {0};
    if (match(p, TK_COMMA)) second = consume(p, TK_IDENTIFIER, "expected value name");
    if (!match(p, TK_IN)) {
        consume(p, TK_DECLARE, "expected 'in' or ':= range' before iterable");
        if (!check(p, TK_IDENTIFIER) || !spelled(p->current, "range"))
            fail(p, p->current, "expected 'range' before iterable");
        // "range(xs)" is the range builtin, while "range xs" iterates xs.
        if (p->current.start[p->current.length] != '(') advance(p);
    }
    expression(p);
    emit(p, OP_ITER);
    add_local(p, (Token){0});
    loop->resume = chunk(p)->count;
    emit(p, OP_NEXT);
    emit(p, second.length ? 2 : 1);
    int done = placeholder(p);

    // Per-iteration bindings are closed before advancing the iterator,
    // so closures created in separate iterations see different values.
    begin_scope(p);
    add_local(p, first);
    if (second.length) add_local(p, second);
    body(p);
    end_scope(p);
    repeat(p, loop->resume);
    patch(p, done);
}

// Both "for condition" and "for init; condition; step" arrive here.
// With a step expression we jump over it on entry, then execute it on
// every back edge (including continue).
static void conditional_loop(Parser *p, Loop *loop) {
    int test = chunk(p)->count;
    bool has_test = false, three_parts = false;
    if (!check(p, TK_LBRACE)) {
        if (match(p, TK_SEMICOLON)) {
            three_parts = true;
        } else {
            Simple kind = simple(p);
            if (match(p, TK_SEMICOLON)) {
                if (kind == SIMPLE_VALUE) emit(p, OP_POP);
                three_parts = true;
            } else {
                if (kind != SIMPLE_VALUE)
                    fail(p, p->current, "expected ';' after loop initializer");
                has_test = true;
            }
        }
        if (three_parts) {
            test = chunk(p)->count;
            if (!check(p, TK_SEMICOLON)) {
                expression(p);
                has_test = true;
            }
            consume(p, TK_SEMICOLON, "expected ';' after loop condition");
        }
    }

    int done = 0;
    Chunk *c = chunk(p);
    bool fused = has_test && c->count == test + 7 &&
                 c->code[test] == OP_GET_LOCAL &&
                 (c->code[test + 3] == OP_GET_LOCAL || c->code[test + 3] == OP_CONSTANT) &&
                 c->code[test + 6] == OP_LESS;
    if (fused) {
        int a = operand_at(c->code + test);
        int b = operand_at(c->code + test + 3);
        OpCode op = c->code[test + 3] == OP_GET_LOCAL ? OP_TEST_LT_LOCAL : OP_TEST_LT_CONSTANT;
        rewind_code(c, test);
        instruction(p, op, a);
        word(p, b);
        done = placeholder(p);
    } else if (has_test) {
        done = jump(p, OP_JUMP_IF_FALSE);
        emit(p, OP_POP);
    }
    loop->resume = test;
    if (three_parts && !check(p, TK_LBRACE)) {
        int start = jump(p, OP_JUMP);
        loop->resume = chunk(p)->count;
        Simple step = simple(p);
        if (step == SIMPLE_BINDING)
            fail(p, p->previous, "cannot declare variables in loop step");
        if (step == SIMPLE_VALUE) emit(p, OP_POP);
        repeat(p, test);
        patch(p, start);
    }
    block(p);
    repeat(p, loop->resume);
    if (has_test) {
        patch(p, done);
        if (!fused) emit(p, OP_POP);
    }
}

static void for_statement(Parser *p) {
    begin_scope(p);
    Compiler *c = p->compiler;
    Loop loop = {.parent = c->loop, .depth = c->depth};
    c->loop = &loop;
    if (iterator_header(p)) iteration(p, &loop);
    else conditional_loop(p, &loop);
    for (Break *b = loop.breaks; b; b = b->next) patch(p, b->jump);
    c->loop = loop.parent;
    end_scope(p);
}

static void loop_control(Parser *p) {
    Token keyword = advance(p);
    Loop *loop = p->compiler->loop;
    if (!loop) fail(p, keyword, "break or continue outside loop");
    unwind(p, loop->depth);
    if (keyword.kind == TK_CONTINUE) {
        repeat(p, loop->resume);
    } else {
        Break *b = temporary(p, sizeof *b);
        *b = (Break){jump(p, OP_JUMP), loop->breaks};
        loop->breaks = b;
    }
}

static bool terminator(Parser *p) {
    return p->current.newline || check(p, TK_SEMICOLON) ||
           check(p, TK_END) || check(p, TK_RBRACE);
}

static void return_statement(Parser *p) {
    if (!p->compiler->parent) fail(p, p->previous, "return outside function");
    if (terminator(p)) emit(p, OP_NIL);
    else expression(p);
    emit(p, OP_RETURN);
}

static void try_statement(Parser *p) {
    advance(p);
    Chunk *code = chunk(p);
    ExceptionHandler *handler = xrealloc(NULL, sizeof *handler);
    *handler = (ExceptionHandler){
        .begin = code->count, .locals = p->compiler->count, .next = code->handlers
    };
    code->handlers = handler;
    obj_grow(&p->compiler->function->obj, sizeof *handler);
    block(p);
    handler->end = code->count;
    int done = jump(p, OP_JUMP);

    if (!check(p, TK_IDENTIFIER) || !spelled(p->current, "catch"))
        fail(p, p->current, "expected 'catch' after try block");
    advance(p);
    Token name = consume(p, TK_IDENTIFIER, "expected error name after 'catch'");
    handler->target = code->count;
    begin_scope(p);
    add_local(p, name);  // VM pushes the error message when transferring control.
    body(p);
    end_scope(p);
    patch(p, done);
}

// Treat these words contextually, so existing variable and property names
// remain usable. A throw statement always has an operand on the same line.
static bool starts_throw(Parser *p) {
    if (!check(p, TK_IDENTIFIER) || !spelled(p->current, "throw")) return false;
    Lexer scan = p->lexer;
    Token next = lexer_next(&scan);
    if (next.newline) return false;
    // Infix-only operators follow an identifier, e.g. throw && report().
    // Calls, indexing and signs without a gap keep their old meaning.
    switch (next.kind) {
        case TK_LPAREN: case TK_LBRACKET: case TK_PLUS: case TK_MINUS:
            return next.start != p->current.start + p->current.length;
        case TK_NOT:
            return next.length == 1 || lexer_next(&scan).kind != TK_IN;
        case TK_IDENTIFIER: case TK_STRING: case TK_INTEGER: case TK_FLOAT:
        case TK_LBRACE: case TK_NIL: case TK_TRUE: case TK_FALSE: case TK_FUNC:
            return true;
        default: return false;
    }
}

static Token inferred_name(Parser *p, Token path, ObjString *module) {
    const char *base = module->chars;
    for (const char *s = base; *s; s++)
        if (*s == '/' || *s == '\\') base = s + 1;
    size_t length = strlen(base);
    if (length >= 5 && !strcmp(base + length - 5, ".norf")) length -= 5;

    Lexer lexer;
    lexer_init(&lexer, base);
    Token name = lexer_next(&lexer);
    if (name.kind != TK_IDENTIFIER || name.start != base || name.length != length)
        fail(p, path, "invalid module name, specify an import alias");
    name.line = path.line;
    name.column = path.column;
    return name;
}

static void one_import(Parser *p) {
    Token name = {0};
    if (check(p, TK_IDENTIFIER)) name = advance(p);
    Token path = consume(p, TK_STRING, "expected quoted module name");
    ObjString *module = decode_string(p, path);
    if (!module->length || memchr(module->chars, '\0', module->length))
        fail(p, path, "invalid module path");
    if (!name.length) name = inferred_name(p, path, module);
    instruction(p, OP_IMPORT, constant(p, OBJ_VAL(module)));
    bind(p, name);
}

static void imports(Parser *p) {
    if (!match(p, TK_LPAREN)) {
        one_import(p);
        return;
    }
    while (!check(p, TK_RPAREN)) {
        one_import(p);
        if (!match(p, TK_SEMICOLON) && !match(p, TK_COMMA) &&
            !p->current.newline && !check(p, TK_RPAREN))
            fail(p, p->current, "expected newline or ')' after import");
    }
    advance(p);
}

static void declaration(Parser *p) {
    if (match(p, TK_SEMICOLON)) return;
    enter(p);
    if (match(p, TK_IMPORT)) {
        imports(p);
    } else if (check(p, TK_FUNC) && lookahead(p).kind == TK_IDENTIFIER) {
        named_function(p);
    } else if (match(p, TK_IF)) {
        if_statement(p);
    } else if (match(p, TK_FOR)) {
        for_statement(p);
    } else if (check(p, TK_BREAK) || check(p, TK_CONTINUE)) {
        loop_control(p);
    } else if (match(p, TK_RETURN)) {
        return_statement(p);
    } else if (check(p, TK_IDENTIFIER) && spelled(p->current, "try") &&
               lookahead(p).kind == TK_LBRACE) {
        try_statement(p);
    } else if (starts_throw(p)) {
        advance(p);
        expression(p);
        emit(p, OP_THROW);
    } else {
        Simple kind = simple(p);
        bool echo = p->vm->repl && p->vm->frame_count == 0 &&
                    !p->compiler->parent && p->compiler->depth == 0;
        if (kind == SIMPLE_VALUE) emit(p, echo ? OP_ECHO : OP_POP);
    }
    if (!terminator(p)) fail(p, p->current, "expected newline or ';' after statement");
    p->nesting--;
}

static ObjFunction *program(Parser *p) {
    if (setjmp(p->error)) return NULL;
    advance(p);
    begin_function(p, string_cstr(p->vm, "<script>"), string_cstr(p->vm, p->path));
    if (match(p, TK_PACKAGE)) {
        consume(p, TK_IDENTIFIER, "expected package name");
        if (!terminator(p)) fail(p, p->current, "expected newline or ';' after package name");
    }
    while (!check(p, TK_END)) declaration(p);
    p->previous = p->current;
    finish_function(p);
    return p->compiler->function;
}

ObjFunction *compile(VM *vm, const char *source, const char *path) {
    Parser parser = {.vm = vm, .path = path};
    lexer_init(&parser.lexer, source);
    parser.source = parser.lexer.cursor;
    ObjFunction *script = program(&parser);
    release(&parser, NULL);
    return script;
}
