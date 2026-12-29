/* The state of the output image: file buffer, program headers, the ids of the synthetic sections, and ld_input_section_create(). */
module;

#include <stdint.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- output state ---------------- */

uint32_t input_section_create(ld::Context *ctx, const char *name, uint8_t kind,
                              uint32_t type, uint64_t flags, uint32_t align)
{
    ld::InputSection is = {.name = name,
                           .flags = flags,
                           .type = type,
                           .alignment = align,
                           .object = LD_NONE,
                           .section_header_index = LD_NONE,
                           .output_section = LD_NONE,
                           .input_description = LD_NONE,
                           .auxiliary_index = LD_NONE,
                           .kind = kind};
    ctx->inputs.sections.push_back(is);
    return ctx->inputs.sections.size() - 1;
}

} // namespace ld

} // extern "C++"
