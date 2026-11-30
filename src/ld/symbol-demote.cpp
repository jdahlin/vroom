/* Demoting symbols to local, and the __start_X/__stop_X symbols. */

#include "common/literal.h"
#include "ld-internal.h"

namespace ld
{

VPRIV void symbols_demote(void *arg, size_t i)
{
    ld::Context *ctx = static_cast<ld::Context *>(arg);
    ld::GlobalSymbol *s = &ctx->symbols.globals[ctx->symbols.order.v[i]];
    if (s->state == ld::LD_SYMBOL_STATE_OBJECT && s->input_section != LD_NONE) {
        uint32_t os = ld::input_section_output_section(ctx, s->input_section);
        if (ctx->inputs.sections.v[s->input_section].kind ==
                ld::LD_SECTION_KIND_NONE ||
            os == LD_NONE || os == LD_OUTPUT_SECTION_DISCARD)
            s->demoted = 1;
    }
}

VPRIV void global_symbol_finish_task(void *arg, size_t i)
{
    ld::global_symbol_finish(arg, i);
}

/* lld addStartStopSymbols: a referenced, undefined __start_X/__stop_X is the
 * start/end of output section X (X a C identifier), protected, global */
VPRIV void start_stop_symbols_define(ld::Context *ctx)
{
    for (uint32_t i = 0; i < ctx->symbols.order.n; i++) {
        ld::GlobalSymbol *s = &ctx->symbols.globals[ctx->symbols.order.v[i]];
        const char *n = ld::global_name(ctx, ctx->symbols.order.v[i]), *x;

        if (s->state != ld::LD_SYMBOL_STATE_UNDEFINED ||
            !(x = ld::start_stop_section_name(n)))
            continue;
        for (uint32_t k = 0; k < ctx->script.commands.n; k++) {
            if (ctx->script.commands.v[k].kind !=
                    ld::LD_COMMAND_OUTPUT_SECTION ||
                strcmp(ctx->script.sections.v[ctx->script.commands.v[k].index]
                           .name,
                       x) ||
                ctx->script.sections.v[ctx->script.commands.v[k].index].discard)
                continue;
            s->state = ld::LD_SYMBOL_STATE_SCRIPT;
            s->expression_value = VCC_LITERAL(
                ld::ExpressionValue, .kind = ld::LD_VALUE_KIND_OUTPUT_SECTION,
                .index = ctx->script.commands.v[k].index, .alignment = 1);
            s->visibility = ld::STV_PROTECTED;
            s->binding = ld::STB_GLOBAL;
            s->type = ld::STT_NOTYPE;
            if (n[2] == 's' && n[3] == 't' && n[4] == 'o')
                VVEC_PUSH(ctx->symbols.stop_symbols, ctx->symbols.order.v[i],
                          ld::region_alloc);
            break;
        }
    }
}

} // namespace ld
