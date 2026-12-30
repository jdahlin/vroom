/* Demoting symbols to local, and the __start_X/__stop_X symbols. */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

void symbols_demote(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::GlobalSymbol *s = &ctx->symbols.globals[ctx->symbols.order[i]];
    if (s->state == ld::LdSymbolStateObject && s->input_section != LD_NONE) {
        uint32_t os = ld::input_section_output_section(ctx, s->input_section);
        if (ctx->inputs.sections[s->input_section].kind ==
                ld::LdSectionKindNone ||
            os == LD_NONE || os == LD_OUTPUT_SECTION_DISCARD)
            s->demoted = 1;
    }
}

void global_symbol_finish_task(void *arg, size_t i)
{
    ld::global_symbol_finish(arg, i);
}

/* lld addStartStopSymbols: a referenced, undefined __start_X/__stop_X is the
 * start/end of output section X (X a C identifier), protected, global */
void start_stop_symbols_define(ld::Context *ctx)
{
    for (uint32_t i = 0; i < ctx->symbols.order.size(); i++) {
        ld::GlobalSymbol *s = &ctx->symbols.globals[ctx->symbols.order[i]];
        const char *n = ld::global_name(ctx, ctx->symbols.order[i]),
                   *x = nullptr;

        if (s->state != ld::LdSymbolStateUndefined ||
            !(x = ld::start_stop_section_name(n)))
            continue;
        for (uint32_t k = 0; k < ctx->script.commands.size(); k++) {
            if (ctx->script.commands[k].kind != ld::LdCommandOutputSection ||
                strcmp(ctx->script.sections[ctx->script.commands[k].index].name,
                       x) ||
                ctx->script.sections[ctx->script.commands[k].index].discard)
                continue;
            s->state = ld::LdSymbolStateScript;
            s->expression_value = VCC_LITERAL(
                ld::ExpressionValue, .kind = ld::LdValueKindOutputSection,
                .index = ctx->script.commands[k].index, .alignment = 1);
            s->visibility = ld::StvProtected;
            s->binding = ld::StbGlobal;
            s->type = ld::SttNotype;
            if (n[2] == 's' && n[3] == 't' && n[4] == 'o')
                ctx->symbols.stop_symbols.push_back(ctx->symbols.order[i]);
            break;
        }
    }
}

} // namespace ld

} // extern "C++"
