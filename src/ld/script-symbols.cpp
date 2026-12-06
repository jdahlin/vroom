/* Declaring the symbols a script defines or references (lld's addScriptReferencedSymbolsToSymTable and declareSymbols). */

#include "common/literal.h"
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

VPRIV void script_assignments_for_each(ld::Context *ctx,
                                       void (*fn)(ld::Context *,
                                                  ld::Assignment *))
{
    for (uint32_t c = 0; c < ctx->script.commands.n; c++) {
        ld::Command *cm = &ctx->script.commands.v[c];
        if (cm->kind == ld::LD_COMMAND_ASSIGNMENT) {
            fn(ctx, cm->assignment);
            continue;
        }
        ld::OutputSection *os = &ctx->script.sections.v[cm->index];
        for (const auto &command : os->commands)
            if (command.kind == ld::LD_COMMAND_ASSIGNMENT)
                fn(ctx, command.assignment);
    }
}

VPRIV bool global_symbol_is_referenced(ld::Context *ctx, uint32_t g)
{
    return ld::key_load(&ctx->symbols.globals[g].first_occurrence) !=
           UINT64_MAX;
}
VPRIV bool global_symbol_is_defined_by_object(ld::Context *ctx, uint32_t g)
{
    return ld::key_load(&ctx->symbols.globals[g].definition) != UINT64_MAX;
}

static void script_symbol_insert(ld::Context *ctx, uint32_t g)
{
    if (!ld::global_symbol_is_referenced(ctx, g))
        VVEC_PUSH(ctx->symbols.script_inserted, g, ld::region_alloc);
    ld::atomic_u64_min(&ctx->symbols.globals[g].first_occurrence,
                       ctx->symbols.script_order++);
}

static void script_symbol_define_decide(ld::Context *ctx, ld::Assignment *a)
{
    if (a->symbol == LD_NONE)
        return;
    a->defined = !a->provide ||
                 (ld::global_symbol_is_referenced(ctx, a->symbol) &&
                  !ld::global_symbol_is_defined_by_object(ctx, a->symbol));
}
static void script_symbol_declare(ld::Context *ctx, ld::Assignment *a)
{
    if (a->symbol == LD_NONE || !a->defined)
        return;
    ld::script_symbol_insert(ctx, a->symbol);
    ld::GlobalSymbol *s = &ctx->symbols.globals[a->symbol];
    s->state = ld::LD_SYMBOL_STATE_SCRIPT;
    s->defined_by_script = 1;
    s->expression_value =
        VCC_LITERAL(ld::ExpressionValue, .kind = ld::LD_VALUE_KIND_ABSOLUTE,
                    .alignment = 1);
}

/* addScriptReferencedSymbolsToSymTable() + declareSymbols() */
VPRIV void script_symbols_declare(ld::Context *ctx)
{
    ctx->symbols.script_order = static_cast<uint64_t>(ctx->inputs.objects.n + 1)
                                << 32;
    for (uint32_t i = 0; i < ctx->script.referenced_symbols.n; i++)
        ld::script_symbol_insert(ctx, ctx->script.referenced_symbols.v[i]);
    auto *added =
        static_cast<uint8_t *>(ld::region_alloc(ctx->script.provides.n + 1));
    VVEC(uint32_t) stack = {.v = nullptr};
    for (uint32_t i = 0; i < ctx->script.provides.n; i++) {
        uint32_t g = ctx->script.provides.v[i].symbol;
        bool dup = false;
        for (uint32_t k = 0; k < i && !dup; k++)
            dup = ctx->script.provides.v[k].symbol == g;
        if (!dup && ld::global_symbol_is_referenced(ctx, g) &&
            !ld::global_symbol_is_defined_by_object(ctx, g)) {
            added[i] = 1;
            VVEC_PUSH(stack, i, ld::region_alloc);
        }
    }
    while (stack.n) {
        ld::Provide *p = &ctx->script.provides.v[stack.v[--stack.n]];
        for (auto reference : p->references) {
            uint32_t g = reference;
            ld::script_symbol_insert(ctx, g);
            for (uint32_t j = 0; j < ctx->script.provides.n; j++) {
                if (ctx->script.provides.v[j].symbol != g)
                    continue;
                bool seen = false;
                for (uint32_t q = 0; q < ctx->script.provides.n && !seen; q++)
                    seen = ctx->script.provides.v[q].symbol == g && added[q];
                if (!seen && !ld::global_symbol_is_defined_by_object(ctx, g)) {
                    added[j] = 1;
                    VVEC_PUSH(stack, j, ld::region_alloc);
                }
                break;
            }
        }
    }
    ld::script_assignments_for_each(ctx, ld::script_symbol_define_decide);
    ld::script_assignments_for_each(ctx, ld::script_symbol_declare);
}

} // namespace ld
