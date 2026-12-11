/* Collecting the undefined symbols the stub object is to define. */

#include <algorithm>
#include "port/fd.h"
#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* names of undefined symbols that the -O0 stub object defines */
static void stub_target_mark(ld::Context *ctx, ld::Assignment *a)
{
    if (a->symbol != LD_NONE)
        ctx->symbols.globals[a->symbol].hidden_by_script =
            1; /* reused as "assigned by the script" */
}

VPRIV void stubs_collect(ld::Context *ctx)
{
    ld::script_assignments_for_each(ctx, ld::stub_target_mark);
    VVEC(const char *) names = {.v = nullptr};
    for (uint32_t i = 0; i < ctx->inputs.objects.n; i++) {
        ld::Object *o = ctx->inputs.objects.v[i];
        if (!o->file_bytes)
            continue;
        for (uint32_t s = o->first_global_index; s < o->symbol_count; s++) {
            uint32_t g = o->global_slots[s - o->first_global_index];
            ld::GlobalSymbol *gs = &ctx->symbols.globals[g];
            if (o->symbols[s].st_shndx != ld::ShnUndef ||
                ld::global_symbol_is_defined_by_object(ctx, g) ||
                gs->hidden_by_script || gs->duplicate)
                continue;
            if ((o->symbols[s].st_info >> 4) == ld::StbWeak)
                continue;
            gs->duplicate = 1;
            VVEC_PUSH(names, ld::global_name(ctx, g), ld::region_alloc);
        }
    }
    ld::script_assignments_for_each(ctx, ld::stub_target_mark); /* idempotent */
    if (names.n) /* (no stubs: names.v is NULL) */
        std::sort(names.v, names.v + names.n, ld::string_before);
    ctx->symbols.stub_names = names.v;
    ctx->symbols.stub_count = names.n;
    for (uint32_t i = 0; i < ctx->symbols.stub_count; i++)
        ctx->symbols
            .globals[ld::global_name_find(ctx, ctx->symbols.stub_names[i])]
            .duplicate = 0;
}

VPRIV void stub_list_write(ld::Context *ctx)
{
    char *p = static_cast<char *>(
        ld::region_alloc(strlen(ctx->options.output_path) + 16));
    sprintf(p, "%s.vroom-stubs", ctx->options.output_path);
    FILE *f = nullptr;
    int fd = port::file_open_at(
        ctx->options.directory_fd, p,
        port::OPEN_WRITE | port::OPEN_CREATE | port::OPEN_TRUNC, 0666);
    if (fd >= 0)
        f = fdopen(fd, "w");
    if (!f) {
        ld::error_report(ctx, "cannot write %s", p);
        return;
    }
    for (const auto *stub_name :
         common::vspan(ctx->symbols.stub_names, ctx->symbols.stub_count))
        fprintf(f, "%s\n", stub_name);
    fclose(f);
}

} // namespace ld
