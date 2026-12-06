/* The linker script's expression parser (precedence climbing) and its primaries. */

#include <array>
#include "ld-internal.h"

namespace ld
{

VPRIV ld::Expression *script_expression_create(uint8_t op)
{
    auto *e =
        static_cast<ld::Expression *>(ld::region_alloc(sizeof(ld::Expression)));
    e->operation = op;
    return e;
}

static void script_symbol_reference_note(ld::Context *ctx, uint32_t g)
{
    if (ctx->script.current_provide)
        VVEC_PUSH(ctx->script.current_provide->references, g, ld::region_alloc);
    else
        VVEC_PUSH(ctx->script.referenced_symbols, g, ld::region_alloc);
}

static int script_operator_precedence(const char *op)
{
    char c = op[0], c1 = c ? op[1] : 0;
    if (c1 && op[2])
        return -1;
    switch (c) {
    case '*':
    case '/':
    case '%': {
        if (c1) {
            return -1;
        } else {
            return 11;
        }
    }
    case '+':
    case '-': {
        if (c1) {
            return -1;
        } else {
            return 10;
        }
    }
    case '<':
    case '>': {
        if (c1 == c) {
            return 9;
        } else if (!c1 || c1 == '=') {
            return 8;
        } else {
            return -1;
        }
    }
    case '=':
    case '!': {
        if (c1 == '=') {
            return 7;
        } else {
            return -1;
        }
    }
    case '&': {
        if (!c1) {
            return 6;
        } else if (c1 == '&') {
            return 3;
        } else {
            return -1;
        }
    }
    case '^': {
        if (c1) {
            return -1;
        } else {
            return 5;
        }
    }
    case '|': {
        if (!c1) {
            return 4;
        } else if (c1 == '|') {
            return 2;
        } else {
            return -1;
        }
    }
    case '?': {
        if (c1) {
            return -1;
        } else {
            return 1;
        }
    }
    default:
        return -1;
    }
}
/* peek an operator token (longest match of << >> <= >= == != && || op= and
 * the single-character operators); returns length or 0 */
VPRIV int script_operator_peek(ld::Context *ctx, char out[4])
{
    ld::script_whitespace_skip(ctx);
    auto left = static_cast<size_t>(ctx->script.end - ctx->script.cursor);
    if (!left)
        return 0;
    char c = ctx->script.cursor[0], c1 = left > 1 ? ctx->script.cursor[1] : 0,
         c2 = left > 2 ? ctx->script.cursor[2] : 0;
    int n;
    switch (c) {
    case '<':
    case '>': {
        if (c1 == c) {
            if (c2 == '=') {
                n = 3;
            } else {
                n = 2;
            }
        } else if (c1 == '=') {
            n = 2;
        } else {
            n = 1;
        }
    } break;
    case '=': {
        if (c1 == '=') {
            n = 2;
        } else {
            n = 1;
        }
    } break;
    case '!': {
        if (c1 == '=') {
            n = 2;
        } else {
            n = 0;
        }
    } break;
    case '&':
    case '|': {
        if (c1 == c || c1 == '=') {
            n = 2;
        } else {
            n = 1;
        }
    } break;
    case '+':
    case '-':
    case '*':
    case '/':
    case '^': {
        if (c1 == '=') {
            n = 2;
        } else {
            n = 1;
        }
    } break;
    case '%':
    case '?':
    case ':':
        n = 1;
        break;
    default:
        n = 0;
    }
    memcpy(out, ctx->script.cursor, static_cast<size_t>(n));
    out[n] = 0;
    return n;
}

static ld::Expression *script_expression_climb(ld::Context *ctx,
                                               ld::Expression *lhs, int minp)
{
    std::array<char, 4> op1;
    std::array<char, 4> op2;
    for (;;) {
        int n = ld::script_operator_peek(ctx, op1.data());
        if (!n || ld::script_operator_precedence(op1.data()) < minp ||
            (strchr(op1.data(), '=') && strcmp(op1.data(), "==") &&
             strcmp(op1.data(), "!=") && strcmp(op1.data(), "<=") &&
             strcmp(op1.data(), ">=")))
            break;
        if (!strcmp(op1.data(), ":"))
            break;
        ctx->script.cursor += n;
        if (!strcmp(op1.data(), "?")) {
            ld::Expression *t =
                ld::script_expression_create(ld::LD_EXPRESSION_TERNARY);
            t->first_operand = lhs;
            t->second_operand = ld::script_expression_parse(ctx);
            ld::script_character_expect(ctx, ':');
            t->third_operand = ld::script_expression_parse(ctx);
            return t;
        }
        ld::Expression *rhs = ld::script_primary_expression_parse(ctx);
        for (;;) {
            int m = ld::script_operator_peek(ctx, op2.data());
            if (!m ||
                ld::script_operator_precedence(op2.data()) <=
                    ld::script_operator_precedence(op1.data()) ||
                !strcmp(op2.data(), ":"))
                break;
            if (strchr(op2.data(), '=') && strcmp(op2.data(), "==") &&
                strcmp(op2.data(), "!=") && strcmp(op2.data(), "<=") &&
                strcmp(op2.data(), ">="))
                break;
            rhs = ld::script_expression_climb(
                ctx, rhs, ld::script_operator_precedence(op2.data()));
        }
        ld::Expression *b =
            ld::script_expression_create(ld::LD_EXPRESSION_BINARY);
        strcpy(b->binary_operator, op1.data());
        b->first_operand = lhs;
        b->second_operand = rhs;
        lhs = b;
    }
    return lhs;
}
VPRIV ld::Expression *script_expression_parse(ld::Context *ctx)
{
    return ld::script_expression_climb(
        ctx, ld::script_primary_expression_parse(ctx), 0);
}

VPRIV ld::Expression *script_parenthesized_expression_parse(ld::Context *ctx)
{
    ld::script_character_expect(ctx, '(');
    ld::Expression *e = ld::script_expression_parse(ctx);
    ld::script_character_expect(ctx, ')');
    return e;
}
static uint32_t script_parenthesized_output_section_parse(ld::Context *ctx)
{
    ld::script_character_expect(ctx, '(');
    char *n = ld::script_pattern_name_parse(ctx);
    ld::script_character_expect(ctx, ')');
    return ld::output_section_find(ctx, n);
}

VPRIV ld::Expression *script_primary_expression_parse(ld::Context *ctx)
{
    ld::script_whitespace_skip(ctx);
    if (ld::script_character_peek(ctx, '('))
        return ld::script_parenthesized_expression_parse(ctx);
    if (ld::script_character_consume(ctx, '~')) {
        ld::Expression *e =
            ld::script_expression_create(ld::LD_EXPRESSION_BITWISE_NOT);
        e->first_operand = ld::script_primary_expression_parse(ctx);
        return e;
    }
    if (ld::script_character_consume(ctx, '!')) {
        ld::Expression *e =
            ld::script_expression_create(ld::LD_EXPRESSION_LOGICAL_NOT);
        e->first_operand = ld::script_primary_expression_parse(ctx);
        return e;
    }
    if (ld::script_character_consume(ctx, '-')) {
        ld::Expression *e =
            ld::script_expression_create(ld::LD_EXPRESSION_NEGATE);
        e->first_operand = ld::script_primary_expression_parse(ctx);
        return e;
    }
    if (ld::script_character_consume(ctx, '+'))
        return ld::script_primary_expression_parse(ctx);
    ld::script_whitespace_skip(ctx);
    const char *b = ctx->script.cursor;
    if (ctx->script.cursor < ctx->script.end && *ctx->script.cursor == '"') {
        char *n = ld::script_name_parse(ctx);
        uint32_t g = ld::global_name_intern(ctx, n);
        ld::script_symbol_reference_note(ctx, g);
        ld::Expression *e =
            ld::script_expression_create(ld::LD_EXPRESSION_SYMBOL);
        e->symbol = g;
        return e;
    }
    while (ctx->script.cursor < ctx->script.end &&
           (ld::script_character_classes[static_cast<unsigned char>(
                *ctx->script.cursor)] &
            ld::LD_CHARACTER_IDENTIFIER))
        ctx->script.cursor++;
    if (ctx->script.cursor == b) {
        ld::script_error_report(ctx, "expected expression");
        ctx->script.cursor = ctx->script.end;
        return ld::script_expression_create(ld::LD_EXPRESSION_NUMBER);
    }
    char *tok = ld::script_text_duplicate(b, ctx->script.cursor);
    if (!strcmp(tok, "."))
        return ld::script_expression_create(ld::LD_EXPRESSION_DOT);
    if (isdigit(static_cast<unsigned char>(tok[0]))) {
        ld::Expression *e =
            ld::script_expression_create(ld::LD_EXPRESSION_NUMBER);
        char *end;
        uint64_t v;
        size_t n = strlen(tok);
        if (n > 1 && (tok[n - 1] == 'h' || tok[n - 1] == 'H') &&
            !(tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X'))) {
            tok[n - 1] = 0;
            v = strtoull(tok, &end, 16);
        } else {
            uint64_t mul = 1;
            if (tok[n - 1] == 'K' || tok[n - 1] == 'k') {
                mul = 1024;
                tok[n - 1] = 0;
            } else if (tok[n - 1] == 'M' || tok[n - 1] == 'm') {
                mul = 1024 * 1024;
                tok[n - 1] = 0;
            }
            v = strtoull(tok, &end, 0) * mul;
        }
        if (*end)
            ld::script_error_report(ctx, "malformed number");
        e->number = v;
        return e;
    }
    ld::Expression *e;
    if (!strcmp(tok, "ABSOLUTE")) {
        e = ld::script_expression_create(ld::LD_EXPRESSION_ABSOLUTE);
        e->first_operand = ld::script_parenthesized_expression_parse(ctx);
        return e;
    }
    if (!strcmp(tok, "ADDR")) {
        e = ld::script_expression_create(ld::LD_EXPRESSION_ADDRESS);
        e->symbol = ld::script_parenthesized_output_section_parse(ctx);
        ctx->script.sections.v[e->symbol].used_in_expression = true;
        return e;
    }
    if (!strcmp(tok, "LOADADDR")) {
        e = ld::script_expression_create(ld::LD_EXPRESSION_LOAD_ADDRESS);
        e->symbol = ld::script_parenthesized_output_section_parse(ctx);
        ctx->script.sections.v[e->symbol].used_in_expression = true;
        return e;
    }
    if (!strcmp(tok, "SIZEOF")) {
        e = ld::script_expression_create(ld::LD_EXPRESSION_SIZEOF);
        e->symbol = ld::script_parenthesized_output_section_parse(ctx);
        return e;
    }
    if (!strcmp(tok, "ALIGNOF")) {
        e = ld::script_expression_create(ld::LD_EXPRESSION_ALIGNOF);
        e->symbol = ld::script_parenthesized_output_section_parse(ctx);
        return e;
    }
    if (!strcmp(tok, "SIZEOF_HEADERS"))
        return ld::script_expression_create(ld::LD_EXPRESSION_SIZEOF_HEADERS);
    if (!strcmp(tok, "ALIGN")) {
        ld::script_character_expect(ctx, '(');
        ld::Expression *a = ld::script_expression_parse(ctx);
        if (ld::script_character_consume(ctx, ')')) {
            e = ld::script_expression_create(
                ld::LD_EXPRESSION_ALIGN_ONE_ARGUMENT);
            e->first_operand = a;
            return e;
        }
        ld::script_character_expect(ctx, ',');
        e = ld::script_expression_create(ld::LD_EXPRESSION_ALIGN_TWO_ARGUMENTS);
        e->first_operand = a;
        e->second_operand = ld::script_expression_parse(ctx);
        ld::script_character_expect(ctx, ')');
        return e;
    }
    if (!strcmp(tok, "ASSERT")) {
        ld::script_character_expect(ctx, '(');
        e = ld::script_expression_create(ld::LD_EXPRESSION_ASSERT);
        e->first_operand = ld::script_expression_parse(ctx);
        ld::script_character_expect(ctx, ',');
        e->message = ld::script_name_parse(ctx);
        ld::script_character_expect(ctx, ')');
        return e;
    }
    if (!strcmp(tok, "DEFINED")) {
        ld::script_character_expect(ctx, '(');
        e = ld::script_expression_create(ld::LD_EXPRESSION_DEFINED);
        e->symbol =
            ld::global_name_intern(ctx, ld::script_pattern_name_parse(ctx));
        ld::script_character_expect(ctx, ')');
        return e;
    }
    if (!strcmp(tok, "MAX") || !strcmp(tok, "MIN")) {
        uint8_t selected;
        if (tok[1] == 'A') {
            selected = ld::LD_EXPRESSION_MAX;
        } else {
            selected = ld::LD_EXPRESSION_MIN;
        }
        e = ld::script_expression_create(selected);
        ld::script_character_expect(ctx, '(');
        e->first_operand = ld::script_expression_parse(ctx);
        ld::script_character_expect(ctx, ',');
        e->second_operand = ld::script_expression_parse(ctx);
        ld::script_character_expect(ctx, ')');
        return e;
    }
    if (!strcmp(tok, "LOG2CEIL")) {
        e = ld::script_expression_create(ld::LD_EXPRESSION_LOG2CEIL);
        e->first_operand = ld::script_parenthesized_expression_parse(ctx);
        return e;
    }
    if (!strcmp(tok, "CONSTANT")) {
        ld::script_character_expect(ctx, '(');
        char *n = ld::script_pattern_name_parse(ctx);
        ld::script_character_expect(ctx, ')');
        e = ld::script_expression_create(ld::LD_EXPRESSION_NUMBER);
        if (!strcmp(n, "MAXPAGESIZE")) {
            e->number = ctx->options.max_page_size;
        } else {
            e->number = 4096;
        }
        return e;
    }
    uint32_t g = ld::global_name_intern(ctx, tok);
    ld::script_symbol_reference_note(ctx, g);
    e = ld::script_expression_create(ld::LD_EXPRESSION_SYMBOL);
    e->symbol = g;
    return e;
}

} // namespace ld
