/* Collecting the undefined symbols the stub object is to define. */
module;

#include <algorithm>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* names of undefined symbols that the -O0 stub object defines */
static void stub_target_mark(ld::Context *ctx, ld::Assignment *a)
{
    if (a->symbol != LD_NONE)
        ctx->symbols.globals[a->symbol].hidden_by_script =
            1; /* reused as "assigned by the script" */
}

void stubs_collect(ld::Context *ctx)
{
    ld::script_assignments_for_each(ctx, ld::stub_target_mark);
    ld::Vector<const char *> names;
    for (uint32_t i = 0; i < ctx->inputs.objects.size(); i++) {
        ld::Object *o = ctx->inputs.objects[i];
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
            names.push_back(ld::global_name(ctx, g));
        }
    }
    ld::script_assignments_for_each(ctx, ld::stub_target_mark); /* idempotent */
    if (!names.empty()) /* (no stubs: names.data() is NULL) */
        std::sort(names.data(), names.data() + names.size(), ld::string_before);
    ctx->symbols.stub_names = names.data();
    ctx->symbols.stub_count = names.size();
    for (uint32_t i = 0; i < ctx->symbols.stub_count; i++)
        ctx->symbols
            .globals[ld::global_name_find(ctx, ctx->symbols.stub_names[i])]
            .duplicate = 0;
}

void stub_list_write(ld::Context *ctx)
{
    char *p = static_cast<char *>(
        ld::region_alloc(strlen(ctx->options.output_path) + 16));
    sprintf(p, "%s.vroom-stubs", ctx->options.output_path);
    FILE *f = nullptr;
    int fd = port::file_create_at(ctx->options.directory_fd, p, 0666);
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

} // extern "C++"
