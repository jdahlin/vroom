/* Evaluation of linker-script expressions with lld's ExprValue rules. */
#include <bit>

#include "common/literal.h"
#include "ld-internal.h"

namespace ld
{

/* ---------------- expressions: evaluation (lld ExprValue rules) ---------------- */

static uint64_t integer_log2_ceil(uint64_t x)
{
    if (x <= 1)
        return 0;
    return static_cast<uint64_t>(
        64 - std::countl_zero(static_cast<uint64_t>(x - 1)));
}
static uint64_t alignment_check(ld::Context *ctx, uint64_t a)
{
    if (a == 0)
        a = 1;
    if (a & (a - 1)) {
        if (ctx->layout.in_layout)
            ld::error_report(ctx, "alignment must be power of 2");
        return 1;
    }
    return a;
}

static void expression_values_move_absolute_right(ld::Context *ctx,
                                                  ld::ExpressionValue *a,
                                                  ld::ExpressionValue *b)
{
    if (a->kind == ld::LD_VALUE_KIND_ABSOLUTE ||
        (a->force_absolute && !ld::expression_value_is_absolute(*b))) {
        ld::ExpressionValue t = *a;
        *a = *b;
        *b = t;
    }
    if (!ld::expression_value_is_absolute(*b) && ctx->layout.in_layout)
        ld::error_report(
            ctx, "at least one side of the expression must be absolute");
}
VPRIV ld::ExpressionValue expression_value_add(ld::Context *ctx,
                                               ld::ExpressionValue a,
                                               ld::ExpressionValue b)
{
    ld::expression_values_move_absolute_right(ctx, &a, &b);
    return ld::expression_value_in_section_make(
        a, a.force_absolute,
        ld::expression_value_section_offset(ctx, a) +
            ld::expression_value_resolve(ctx, b));
}
VPRIV ld::ExpressionValue expression_value_subtract(ld::Context *ctx,
                                                    ld::ExpressionValue a,
                                                    ld::ExpressionValue b)
{
    if (!ld::expression_value_is_absolute(a) &&
        !ld::expression_value_is_absolute(b))
        return ld::expression_value_absolute_make(
            ld::expression_value_resolve(ctx, a) -
            ld::expression_value_resolve(ctx, b));
    return ld::expression_value_in_section_make(
        a, false,
        ld::expression_value_section_offset(ctx, a) -
            ld::expression_value_resolve(ctx, b));
}
static ld::ExpressionValue expression_value_bitwise(ld::Context *ctx,
                                                    ld::ExpressionValue a,
                                                    ld::ExpressionValue b,
                                                    char op)
{
    ld::expression_values_move_absolute_right(ctx, &a, &b);
    uint64_t x = ld::expression_value_resolve(ctx, a),
             y = ld::expression_value_resolve(ctx, b);
    uint64_t r;
    if (op == '&') {
        r = x & y;
    } else if (op == '|') {
        r = x | y;
    } else {
        r = x ^ y;
    }
    return ld::expression_value_in_section_make(
        a, a.force_absolute, r - ld::expression_value_section_address(ctx, a));
}
static ld::ExpressionValue expression_binary_eval(ld::Context *ctx,
                                                  const char *op,
                                                  ld::ExpressionValue l,
                                                  ld::ExpressionValue r)
{
    uint64_t x, y;
    if (!strcmp(op, "+"))
        return ld::expression_value_add(ctx, l, r);
    if (!strcmp(op, "-"))
        return ld::expression_value_subtract(ctx, l, r);
    if (!strcmp(op, "&") || !strcmp(op, "|") || !strcmp(op, "^"))
        return ld::expression_value_bitwise(ctx, l, r, op[0]);
    x = ld::expression_value_resolve(ctx, l);
    y = ld::expression_value_resolve(ctx, r);
    if (!strcmp(op, "*"))
        return ld::expression_value_absolute_make(x * y);
    if (!strcmp(op, "/")) {
        if (!y) {
            if (ctx->layout.in_layout)
                ld::error_report(ctx, "division by zero");
            return ld::expression_value_absolute_make(0);
        }
        return ld::expression_value_absolute_make(x / y);
    }
    if (!strcmp(op, "%")) {
        if (!y) {
            if (ctx->layout.in_layout)
                ld::error_report(ctx, "modulo by zero");
            return ld::expression_value_absolute_make(0);
        }
        return ld::expression_value_absolute_make(x % y);
    }
    if (!strcmp(op, "<<"))
        return ld::expression_value_absolute_make(x << (y % 64));
    if (!strcmp(op, ">>"))
        return ld::expression_value_absolute_make(x >> (y % 64));
    if (!strcmp(op, "<"))
        return ld::expression_value_absolute_make(x < y);
    if (!strcmp(op, ">"))
        return ld::expression_value_absolute_make(x > y);
    if (!strcmp(op, "<="))
        return ld::expression_value_absolute_make(x <= y);
    if (!strcmp(op, ">="))
        return ld::expression_value_absolute_make(x >= y);
    if (!strcmp(op, "=="))
        return ld::expression_value_absolute_make(x == y);
    if (!strcmp(op, "!="))
        return ld::expression_value_absolute_make(x != y);
    if (!strcmp(op, "&&"))
        return ld::expression_value_absolute_make(x && y);
    if (!strcmp(op, "||"))
        return ld::expression_value_absolute_make(x || y);
    ld::error_report(ctx, "bad operator %s", op);
    return ld::expression_value_absolute_make(0);
}

VPRIV ld::ExpressionValue dot_expression_value(ld::Context *ctx)
{
    ld::ExpressionValue v = {
        .kind = ld::LD_VALUE_KIND_OUTPUT_SECTION,
        .index = ctx->layout.current_output_section,
        .value = ctx->layout.dot - ld::output_section_address(
                                       ctx, ctx->layout.current_output_section),
        .alignment = 1};
    return v;
}

VPRIV ld::ExpressionValue expression_eval(ld::Context *ctx, ld::Expression *e)
{
    ld::ExpressionValue v;
    switch (e->operation) {
    case ld::LD_EXPRESSION_NUMBER:
        return ld::expression_value_absolute_make(e->number);
    case ld::LD_EXPRESSION_SYMBOL:
        return ld::global_symbol_expression_value(ctx, e->symbol);
    case ld::LD_EXPRESSION_DOT:
        return ld::dot_expression_value(ctx);
    case ld::LD_EXPRESSION_ADDRESS:
        return VCC_LITERAL(ld::ExpressionValue,
                           .kind = ld::LD_VALUE_KIND_OUTPUT_SECTION,
                           .index = e->symbol, .value = 0, .alignment = 1);
    case ld::LD_EXPRESSION_LOAD_ADDRESS:
        return ld::expression_value_absolute_make(
            ctx->script.sections.v[e->symbol].address); /* LMA == VMA here */
    case ld::LD_EXPRESSION_SIZEOF:
        return ld::expression_value_absolute_make(
            ctx->script.sections.v[e->symbol].size);
    case ld::LD_EXPRESSION_ALIGNOF:
        return ld::expression_value_absolute_make(
            ctx->script.sections.v[e->symbol].address_alignment);
    case ld::LD_EXPRESSION_ALIGN_ONE_ARGUMENT:
        return ld::expression_value_absolute_make(ld::value_align_up(
            ctx->layout.dot,
            ld::alignment_check(
                ctx, ld::expression_value_resolve(
                         ctx, ld::expression_eval(ctx, e->first_operand)))));
    case ld::LD_EXPRESSION_ALIGN_TWO_ARGUMENTS:
        v = ld::expression_eval(ctx, e->first_operand);
        v.alignment = ld::alignment_check(
            ctx, ld::expression_value_resolve(
                     ctx, ld::expression_eval(ctx, e->second_operand)));
        return v;
    case ld::LD_EXPRESSION_ABSOLUTE:
        v = ld::expression_eval(ctx, e->first_operand);
        v.force_absolute = 1;
        return v;
    case ld::LD_EXPRESSION_BINARY:
        return ld::expression_binary_eval(
            ctx, e->binary_operator, ld::expression_eval(ctx, e->first_operand),
            ld::expression_eval(ctx, e->second_operand));
    case ld::LD_EXPRESSION_NEGATE:
        return ld::expression_value_absolute_make(-ld::expression_value_resolve(
            ctx, ld::expression_eval(ctx, e->first_operand)));
    case ld::LD_EXPRESSION_BITWISE_NOT:
        return ld::expression_value_absolute_make(~ld::expression_value_resolve(
            ctx, ld::expression_eval(ctx, e->first_operand)));
    case ld::LD_EXPRESSION_LOGICAL_NOT:
        return ld::expression_value_absolute_make(!ld::expression_value_resolve(
            ctx, ld::expression_eval(ctx, e->first_operand)));
    case ld::LD_EXPRESSION_TERNARY: {
        if (ld::expression_value_resolve(
                ctx, ld::expression_eval(ctx, e->first_operand))) {
            return ld::expression_eval(ctx, e->second_operand);
        } else {
            return ld::expression_eval(ctx, e->third_operand);
        }
    }
    case ld::LD_EXPRESSION_ASSERT:
        if (!ld::expression_value_resolve(
                ctx, ld::expression_eval(ctx, e->first_operand)))
            VVEC_PUSH(ctx->script.assert_failures, e->message,
                      ld::region_alloc);
        return ld::expression_value_absolute_make(ctx->layout.dot);
    case ld::LD_EXPRESSION_DEFINED: {
        ld::GlobalSymbol *s = &ctx->symbols.globals[e->symbol];
        return ld::expression_value_absolute_make(
            s->state == ld::LD_SYMBOL_STATE_OBJECT ||
            s->state == ld::LD_SYMBOL_STATE_SCRIPT);
    }
    case ld::LD_EXPRESSION_MAX:
    case ld::LD_EXPRESSION_MIN: {
        uint64_t a = ld::expression_value_resolve(
                     ctx, ld::expression_eval(ctx, e->first_operand)),
                 b = ld::expression_value_resolve(
                     ctx, ld::expression_eval(ctx, e->second_operand));
        uint64_t selected;
        if (e->operation == ld::LD_EXPRESSION_MAX) {
            if (a > b) {
                selected = a;
            } else {
                selected = b;
            }
        } else if (a < b) {
            selected = a;
        } else {
            selected = b;
        }
        return ld::expression_value_absolute_make(selected);
    }
    case ld::LD_EXPRESSION_LOG2CEIL:
        return ld::expression_value_absolute_make(
            ld::integer_log2_ceil(ld::expression_value_resolve(
                ctx, ld::expression_eval(ctx, e->first_operand))));
    case ld::LD_EXPRESSION_SIZEOF_HEADERS:
        return ld::expression_value_absolute_make(ld::headers_size(ctx));
    }
    return ld::expression_value_absolute_make(0);
}

} // namespace ld
