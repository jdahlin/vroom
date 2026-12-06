/* The script's =fill patterns between and after input sections. */

#include <array>
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* =fill: lld fills before, between and after the input sections, restarting the pattern per gap */
static void gap_fill(uint8_t *b, uint64_t n, const uint8_t f[4])
{
    uint64_t i = 0;
    for (; i + 4 < n; i += 4)
        memcpy(b + i, f, 4);
    memcpy(b + i, f, n - i);
}
VPRIV void gap_fills_write(ld::Context *ctx)
{
    for (uint32_t c = 0; c < ctx->script.commands.n; c++) {
        if (ctx->script.commands.v[c].kind != ld::LD_COMMAND_OUTPUT_SECTION)
            continue;
        ld::OutputSection *os =
            &ctx->script.sections.v[ctx->script.commands.v[c].index];
        /* without =FILL lld pads executable sections with the target's trap
		   instruction: int3 on x86-64 */
        bool trap =
            !os->fill && ctx->inputs.x86 && (os->flags & ld::SHF_EXECINSTR);
        if (!os->live || (!os->fill && !trap) || os->type == ld::SHT_NOBITS)
            continue;
        uint32_t v;
        if (trap) {
            v = 0xccccccccu;
        } else {
            v = static_cast<uint32_t>(ld::expression_value_resolve(
                ctx, ld::expression_eval(ctx, os->fill)));
        }
        if (!v)
            continue;
        std::array<uint8_t, 4> f = {
            static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16),
            static_cast<uint8_t>(v >> 8),
            static_cast<uint8_t>(v)}; /* big-endian (lld readFill) */
        uint8_t *b = ctx->output.image + os->offset;
        uint64_t at = 0;
        for (const auto &command : os->commands) {
            if (command.kind != ld::LD_COMMAND_INPUT_SECTION_DESCRIPTION)
                continue;
            ld::InputSectionDescription *d =
                &ctx->script.input_descriptions.v[command.index];
            for (auto section : d->sections) {
                ld::InputSection *is = &ctx->inputs.sections.v[section];
                if (is->offset > at)
                    ld::gap_fill(b + at, is->offset - at, f.data());
                at = is->offset + is->size;
            }
        }
        if (os->size > at)
            ld::gap_fill(b + at, os->size - at, f.data());
    }
}

} // namespace ld
