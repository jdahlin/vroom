/* The address-assignment state and the functions that turn a section or symbol into an address (lld's ExprValue). */

#include "common/literal.h"
#include "ld-internal.h"

namespace ld
{

/* ---------------- address-assignment state ---------------- */

VPRIV uint64_t output_section_address(ld::Context *ctx, uint32_t o)
{
    if (o == LD_OUTPUT_SECTION_AETHER) {
        return 0;
    } else {
        return ctx->script.sections.v[o].address;
    }
}
VPRIV uint32_t output_section_header_index(ld::Context *ctx, uint32_t o)
{
    if (o == LD_OUTPUT_SECTION_AETHER) {
        return 1;
    } else {
        return ctx->script.sections.v[o].section_header_index;
    }
}

/* ---------------- merge pieces ---------------- */

static uint32_t merge_piece_find(const ld::MergeInput *m, uint64_t off)
{
    uint32_t lo = 0, hi = m->piece_count;
    while (hi - lo > 1) {
        uint32_t mid = (lo + hi) / 2;
        if (m->input_offsets[mid] <= off)
            lo = mid;
        else
            hi = mid;
    }
    return lo;
}

/* offset of input offset `off` of section s within its output section */
static uint64_t input_section_output_offset(ld::Context *ctx, uint32_t s,
                                            uint64_t off)
{
    ld::InputSection *is = &ctx->inputs.sections.v[s];
    if (is->kind == ld::LD_SECTION_KIND_MERGE_INPUT) {
        ld::MergeInput *m = &ctx->inputs.merge_inputs.v[is->auxiliary_index];
        uint32_t p = ld::merge_piece_find(m, off);
        return ctx->inputs.sections.v[m->synthetic_section].offset +
               m->output_offsets[p] + (off - m->input_offsets[p]);
    }
    return is->offset + off;
}
VPRIV uint32_t input_section_output_section(ld::Context *ctx, uint32_t s)
{
    ld::InputSection *is = &ctx->inputs.sections.v[s];
    if (is->kind == ld::LD_SECTION_KIND_MERGE_INPUT &&
        is->output_section !=
            LD_OUTPUT_SECTION_DISCARD) /* a discarded one has no MergeIn */
        return ctx->inputs.sections
            .v[ctx->inputs.merge_inputs.v[is->auxiliary_index]
                   .synthetic_section]
            .output_section;
    return is->output_section;
}
VPRIV uint64_t input_section_address(ld::Context *ctx, uint32_t s, uint64_t off)
{
    uint32_t o = ld::input_section_output_section(ctx, s);
    if (o == LD_NONE || o == LD_OUTPUT_SECTION_DISCARD)
        return 0;
    return ctx->script.sections.v[o].address +
           ld::input_section_output_offset(ctx, s, off);
}

VPRIV uint64_t expression_value_section_address(ld::Context *ctx,
                                                ld::ExpressionValue v)
{
    switch (v.kind) {
    case ld::LD_VALUE_KIND_OUTPUT_SECTION:
        return ld::output_section_address(ctx, v.index);
    case ld::LD_VALUE_KIND_INPUT_SECTION:
        return ld::input_section_address(ctx, v.index, 0);
    default:
        return 0;
    }
}
VPRIV uint64_t expression_value_resolve(ld::Context *ctx, ld::ExpressionValue v)
{
    uint64_t x;
    switch (v.kind) {
    case ld::LD_VALUE_KIND_OUTPUT_SECTION:
        x = ld::output_section_address(ctx, v.index) + v.value;
        break;
    case ld::LD_VALUE_KIND_INPUT_SECTION:
        x = ld::input_section_address(ctx, v.index, v.value);
        break;
    default:
        x = v.value;
    }
    return ld::value_align_up(x, v.alignment);
}
VPRIV uint64_t expression_value_section_offset(ld::Context *ctx,
                                               ld::ExpressionValue v)
{
    return ld::expression_value_resolve(ctx, v) -
           ld::expression_value_section_address(ctx, v);
}
VPRIV bool expression_value_is_absolute(ld::ExpressionValue v)
{
    return v.force_absolute || v.kind == ld::LD_VALUE_KIND_ABSOLUTE;
}
VPRIV ld::ExpressionValue expression_value_absolute_make(uint64_t x)
{
    return VCC_LITERAL(ld::ExpressionValue, .kind = ld::LD_VALUE_KIND_ABSOLUTE,
                       .value = x, .alignment = 1);
}
VPRIV ld::ExpressionValue
expression_value_in_section_make(ld::ExpressionValue a, bool fabs, uint64_t off)
{
    return VCC_LITERAL(ld::ExpressionValue, .kind = a.kind,
                       .force_absolute = fabs, .index = a.index, .value = off,
                       .alignment = 1);
}

/* value of a global symbol as an expression value (getSymbolValue) */
VPRIV ld::ExpressionValue global_symbol_expression_value(ld::Context *ctx,
                                                         uint32_t g)
{
    ld::GlobalSymbol *s = &ctx->symbols.globals[g];
    ld::ExpressionValue v = {.type = s->type, .alignment = 1};
    if (s->state == ld::LD_SYMBOL_STATE_SCRIPT) {
        v.kind = s->expression_value.kind;
        v.index = s->expression_value.index;
        v.value = s->expression_value.value;
        return v;
    }
    if (s->state == ld::LD_SYMBOL_STATE_OBJECT && !s->demoted) {
        if (s->input_section == LD_NONE) {
            v.kind = ld::LD_VALUE_KIND_ABSOLUTE;
            v.value = s->value;
        } else {
            v.kind = ld::LD_VALUE_KIND_INPUT_SECTION;
            v.index = s->input_section;
            v.value = s->value;
        }
        return v;
    }
    if (ctx->layout.in_layout)
        ld::error_report(ctx, "symbol not found: %s", ld::global_name(ctx, g));
    return ld::expression_value_absolute_make(0);
}

VPRIV uint64_t global_symbol_address(ld::Context *ctx, uint32_t g)
{
    ld::GlobalSymbol *s = &ctx->symbols.globals[g];
    if (s->thunk != LD_NONE && false)
        return 0;
    if (s->state == ld::LD_SYMBOL_STATE_SCRIPT) {
        if (s->expression_value.kind == ld::LD_VALUE_KIND_ABSOLUTE) {
            return s->expression_value.value;
        } else if (s->expression_value.kind ==
                   ld::LD_VALUE_KIND_OUTPUT_SECTION) {
            return ld::output_section_address(ctx, s->expression_value.index) +
                   s->expression_value.value;
        } else {
            return ld::input_section_address(ctx, s->expression_value.index,
                                             s->expression_value.value);
        }
    }
    if (s->state == ld::LD_SYMBOL_STATE_OBJECT && !s->demoted) {
        if (s->input_section == LD_NONE) {
            return s->value;
        } else {
            return ld::input_section_address(ctx, s->input_section, s->value);
        }
    }
    return 0;
}
VPRIV bool global_symbol_is_absolute(ld::Context *ctx, uint32_t g)
{
    ld::GlobalSymbol *s = &ctx->symbols.globals[g];
    if (s->state == ld::LD_SYMBOL_STATE_SCRIPT)
        return s->expression_value.kind == ld::LD_VALUE_KIND_ABSOLUTE;
    if (s->state == ld::LD_SYMBOL_STATE_OBJECT && !s->demoted)
        return s->input_section == LD_NONE;
    return true;
}

} // namespace ld
