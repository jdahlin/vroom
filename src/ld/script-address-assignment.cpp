/* Script symbol assignments and the address-assignment passes over output sections. */

#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ================= script symbols and address assignment ================= */

/* op= of a symbol assignment (lld readSymbolAssignment) */
static ld::ExpressionValue assignment_operator_apply(ld::Context *ctx, char op,
                                                     ld::ExpressionValue lhs,
                                                     ld::ExpressionValue v)
{
    uint64_t x = 0, y = 0;
    switch (op) {
    case '=':
        return v;
    case '+':
        return ld::expression_value_add(ctx, lhs, v);
    case '-':
        return ld::expression_value_subtract(ctx, lhs, v);
    }
    x = ld::expression_value_resolve(ctx, lhs);
    y = ld::expression_value_resolve(ctx, v);
    switch (op) {
    case '*':
        return ld::expression_value_absolute_make(x * y);
    case '/':
        if (!y)
            ld::error_report(ctx, "division by zero");
        {
            uint64_t selected = 0;
            if (y) {
                selected = x / y;
            } else {
                selected = 0;
            }
            return ld::expression_value_absolute_make(selected);
        }
    case '<':
        return ld::expression_value_absolute_make(x << (y % 64));
    case '>':
        return ld::expression_value_absolute_make(x >> (y % 64));
    case '&':
        return ld::expression_value_absolute_make(x & y);
    case '^':
        return ld::expression_value_absolute_make(x ^ y);
    case '|':
        return ld::expression_value_absolute_make(x | y);
    }
    return v;
}

/* assignSymbol(); returns true if the symbol's (section, value) changed */
static bool script_symbol_assign(ld::Context *ctx, ld::Assignment *a,
                                 bool insec)
{
    if (a->is_assert) {
        ld::expression_eval(ctx, a->expression);
        return false;
    }
    if (a->symbol == LD_NONE) {
        ld::ExpressionValue v = ld::assignment_operator_apply(
            ctx, a->operator_character, ld::dot_expression_value(ctx),
            ld::expression_eval(ctx, a->expression));
        uint64_t val = ld::expression_value_resolve(ctx, v);
        if (insec && val < ctx->layout.dot) {
            char *m = static_cast<char *>(ld::region_alloc(160));
            snprintf(m, 160,
                     "unable to move location counter (0x%llx) backward to "
                     "0x%llx for section '%s'",
                     static_cast<unsigned long long>(ctx->layout.dot),
                     static_cast<unsigned long long>(val),
                     ctx->script.sections.v[ctx->layout.current_output_section]
                         .name);
            VVEC_PUSH(ctx->script.address_errors, m, ld::region_alloc);
        }
        ctx->layout.dot = val;
        return false;
    }
    if (!a->defined)
        return false;
    ld::GlobalSymbol *s = &ctx->symbols.globals[a->symbol];
    ld::ExpressionValue v = ld::assignment_operator_apply(
        ctx, a->operator_character,
        ld::global_symbol_expression_value(ctx, a->symbol),
        ld::expression_eval(ctx, a->expression));
    ld::ExpressionValue old = s->expression_value;
    if (ld::expression_value_is_absolute(v))
        s->expression_value = VCC_LITERAL(
            ld::ExpressionValue, .kind = ld::LdValueKindAbsolute,
            .value = ld::expression_value_resolve(ctx, v), .alignment = 1);
    else
        s->expression_value =
            VCC_LITERAL(ld::ExpressionValue, .kind = v.kind, .index = v.index,
                        .value = ld::expression_value_section_offset(ctx, v),
                        .alignment = 1);
    s->type = v.type;
    return old.kind != s->expression_value.kind ||
           old.index != s->expression_value.index ||
           old.value != s->expression_value.value;
}

/* assignOffsets(); returns true if the section address changed */
VPRIV bool output_section_offsets_assign(ld::Context *ctx, uint32_t oi,
                                         bool *symchg)
{
    ld::OutputSection *os = &ctx->script.sections.v[oi];
    uint64_t saved = ctx->layout.dot;
    bool tbss = (os->flags & (ld::ShfAlloc | ld::ShfTls)) ==
                    (ld::ShfAlloc | ld::ShfTls) &&
                os->type == ld::ShtNobits;
    if (tbss)
        ctx->layout.dot += ctx->layout.tbss_offset;
    if (!(os->flags & ld::ShfAlloc))
        ctx->layout.dot = 0;
    else if (os->address_expression)
        ctx->layout.dot = ld::expression_value_resolve(
            ctx, ld::expression_eval(ctx, os->address_expression));
    ctx->layout.current_output_section = oi;
    if (ctx->dyn.deflayout && !os->address_expression &&
        ld::output_section_is_in_load_segment(os))
        ctx->layout.dot = ld::deflayout_dot(ctx, oi, ctx->layout.dot);
    if (!os->address_expression)
        ctx->layout.dot =
            ld::value_align_up(ctx->layout.dot, os->address_alignment);
    bool changed = os->address != ctx->layout.dot;
    os->address = ctx->layout.dot;
    for (auto &command : os->commands) {
        ld::Command *cm = &command;
        if (cm->kind == ld::LdCommandAssignment) {
            *symchg |= ld::script_symbol_assign(ctx, cm->assignment, true);
            continue;
        }
        ld::InputSectionDescription *d =
            &ctx->script.input_descriptions.v[cm->index];
        for (auto section : d->sections) {
            ld::InputSection *is = &ctx->inputs.sections.v[section];
            ctx->layout.dot =
                ld::value_align_up(ctx->layout.dot, is->alignment);
            is->offset = ctx->layout.dot - os->address;
            ctx->layout.dot += is->size;
        }
    }
    os->size = ctx->layout.dot - os->address;
    if (!(os->flags & ld::ShfAlloc))
        ctx->layout.dot = saved;
    else if (tbss) {
        ctx->layout.tbss_offset = ctx->layout.dot - saved;
        ctx->layout.dot = saved;
    }
    return changed;
}

VPRIV bool addresses_assign(ld::Context *ctx)
{
    bool changed = false, symchg = false;
    if (ctx->dyn.deflayout) {
        ctx->layout.dot = ctx->dyn.image_base + ld::headers_size(ctx);
    } else {
        ctx->layout.dot = 0;
    }
    ctx->dyn.dl_prev = LD_NONE;
    ctx->layout.tbss_offset = 0;
    ctx->layout.current_output_section = LD_OUTPUT_SECTION_AETHER;
    ctx->script.address_errors.n = 0;
    ctx->script.assert_failures.n = 0;
    for (uint32_t i = 0; i < ctx->script.commands.n; i++) {
        ld::Command *c = &ctx->script.commands.v[i];
        if (c->kind == ld::LdCommandAssignment) {
            symchg |= ld::script_symbol_assign(ctx, c->assignment, false);
            continue;
        }
        if (!ctx->script.sections.v[c->index].live)
            continue;
        changed |= ld::output_section_offsets_assign(ctx, c->index, &symchg);
    }
    return changed || symchg;
}

/* processSymbolAssignments(): first definition of script symbols, dot = 0
   in the aether.  A section-relative value starts at the section's start. */
static void script_symbol_add(ld::Context *ctx, ld::Assignment *a)
{
    if (a->symbol == LD_NONE || !a->defined)
        return;
    ld::GlobalSymbol *s = &ctx->symbols.globals[a->symbol];
    ld::ExpressionValue v = ld::assignment_operator_apply(
        ctx, a->operator_character,
        ld::global_symbol_expression_value(ctx, a->symbol),
        ld::expression_eval(ctx, a->expression));
    s->state = ld::LdSymbolStateScript;
    s->object = LD_NONE;
    s->binding = ld::StbGlobal;
    s->size = 0;
    s->type = v.type;
    if (a->hidden &&
        ld::visibility_rank(s->visibility) > ld::visibility_rank(ld::StvHidden))
        s->visibility = ld::StvHidden;
    if (ld::expression_value_is_absolute(v))
        s->expression_value =
            VCC_LITERAL(ld::ExpressionValue, .kind = ld::LdValueKindAbsolute,
                        .value = v.kind != ld::LdValueKindAbsolute
                                     ? 0
                                     : ld::expression_value_resolve(ctx, v),
                        .alignment = 1);
    else
        s->expression_value =
            VCC_LITERAL(ld::ExpressionValue, .kind = v.kind, .index = v.index,
                        .value = 0, .alignment = 1);
}

VPRIV void symbol_assignments_process(ld::Context *ctx)
{
    ctx->layout.dot = 0;
    ctx->layout.current_output_section = LD_OUTPUT_SECTION_AETHER;
    for (uint32_t i = 0; i < ctx->script.commands.n; i++) {
        ld::Command *c = &ctx->script.commands.v[i];
        if (c->kind == ld::LdCommandAssignment) {
            ld::script_symbol_add(ctx, c->assignment);
            continue;
        }
        ld::OutputSection *os = &ctx->script.sections.v[c->index];
        for (const auto &command : os->commands)
            if (command.kind == ld::LdCommandAssignment)
                ld::script_symbol_add(ctx, command.assignment);
    }
}

} // namespace ld
