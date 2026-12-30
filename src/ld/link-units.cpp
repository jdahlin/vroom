/*
 * Link-time optimization (doc/PLAN-lto.md): objects that hold a unit in place of its code (v++ -c -flto).  Such an
 * object has a symbol table that names what the unit defines and refers to, over sections with nothing in them, and
 * the unit in .vroom.unit.
 *
 * A link that meets some stops when its symbols are resolved, has the program's compiler make native objects of
 * them, and starts again with those in their places.  The second time everything is as with any objects: a call of
 * memcpy that the code generator made takes its archive member, and only what is really referred to is undefined.
 * That may take a member with a unit the first link did not: then once more.
 */
module;

#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

UnitsCompiler units_compiler;

namespace
{

constexpr const char *unit_section = ".vroom.unit";

const ld::ElfSectionHeader *unit_section_find(const ld::Object *o)
{
    if (!o->file_bytes)
        return nullptr;
    for (uint32_t s = 1; s < o->section_header_count; s++) {
        const ld::ElfSectionHeader *h = &o->section_headers[s];
        if ((h->sh_flags & ld::ShfExclude) &&
            !strcmp(o->section_name_table + h->sh_name, unit_section))
            return h;
    }
    return nullptr;
}

struct UnitSearch {
    ld::Context *ctx;
    const ld::ElfSectionHeader **found;
};

void unit_search_run(void *arg, size_t i)
{
    const auto *search = static_cast<const UnitSearch *>(arg);
    search->found[i] = unit_section_find(search->ctx->inputs.objects[i]);
}

/* whether definition (GlobalSymbol::definition) stays the one: an executable's own, but for what has no
   place in it (an absolute symbol) or is chosen at run time (an ifunc) */
bool definition_is_final(const ld::Context *ctx, uint64_t definition)
{
    if (ctx->options.shared || ctx->options.relocatable ||
        definition == UINT64_MAX)
        return false;
    const ld::Object *o = ctx->inputs.objects[(definition >> 32) & 0x3fffffff];
    const ld::ElfSymbol &y = o->symbols[static_cast<uint32_t>(definition)];
    return y.st_shndx != ld::ShnUndef && y.st_shndx != ld::ShnAbs &&
           (y.st_info & 15) != ld::SYMBOL_TYPE_IFUNC;
}

/* what the resolved symbols say of the object's own */
const LinkUnitSymbol *unit_symbols(ld::Context *ctx, const ld::Object *o,
                                   uint32_t *count)
{
    const uint32_t n = o->symbol_count - o->first_global_index;
    auto *made = static_cast<LinkUnitSymbol *>(
        ld::region_alloc((size_t{n} + 1) * sizeof(LinkUnitSymbol)));
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t s = o->first_global_index + k;
        const ld::ElfSymbol *y = &o->symbols[s];
        const uint64_t definition =
            ld::key_load(&ctx->symbols.globals[o->global_slots[k]].definition);
        made[k] = {.name = o->string_table + y->st_name,
                   .is_defined = y->st_shndx != ld::ShnUndef,
                   .is_kept = definition != UINT64_MAX &&
                              ((definition >> 32) & 0x3fffffff) == o->index &&
                              static_cast<uint32_t>(definition) == s,
                   .is_in_image = definition_is_final(ctx, definition)};
    }
    *count = n;
    return made;
}

/* a compile's message, for a link without a host */
void message_print(void *context, const common::Message &message)
{
    auto *stream = static_cast<FILE *>(context);
    if (!message.path.empty())
        fprintf(stream, "%.*s:%u:%u: ", static_cast<int>(message.path.size()),
                message.path.data(), message.line, message.column);
    const char *level = "error";
    if (message.level == common::MessageLevel::Note)
        level = "note";
    else if (message.level <= common::MessageLevel::Warning)
        level = "warning";
    fprintf(stream, "%s: %.*s\n", level, static_cast<int>(message.text.size()),
            message.text.data());
}

} // namespace

bool units_replace(ld::Context *ctx)
{
    const uint32_t count = ctx->inputs.objects.size();
    if (!count)
        return false;
    auto **found = static_cast<const ld::ElfSectionHeader **>(
        ld::region_alloc(count * sizeof(ld::ElfSectionHeader *)));
    UnitSearch search = {.ctx = ctx, .found = found};
    ld::parallel_for(count, unit_search_run, &search);
    uint32_t units = 0;
    for (uint32_t i = 0; i < count; i++)
        if (found[i])
            units++;
    if (!units)
        return false;
    const LinkHost *host = ctx->diagnostics.host;
    const UnitsCompiler &compiler =
        host ? host->units_compiler : ld::units_compiler;
    if (!compiler.compile) {
        ld::error_report(ctx, "this linker has no compiler for the objects of "
                              "-flto among the inputs");
        return false;
    }
    auto *list =
        static_cast<LinkUnit *>(ld::region_alloc(units * sizeof(LinkUnit)));
    auto *objects = static_cast<const ld::Object **>(
        ld::region_alloc(units * sizeof(ld::Object *)));
    uint32_t n = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (!found[i])
            continue;
        const ld::Object *o = ctx->inputs.objects[i];
        objects[n] = o;
        LinkUnit &unit = list[n++];
        unit = {.path = o->path,
                .bytes = o->file_bytes + found[i]->sh_offset,
                .size = found[i]->sh_size};
        unit.symbols = unit_symbols(ctx, o, &unit.symbol_count);
    }
    const common::MessageSink printer = {
        .context = ctx->diagnostics.error_stream, .take = message_print};
    if (!compiler.compile(compiler.context, list, units,
                          host ? *host->messages : printer)) {
        ld::error_report(ctx, "the objects of -flto were not compiled");
        for (uint32_t i = 0; i < units; i++)
            free(list[i].object);
        return false;
    }
    for (uint32_t i = 0; i < units; i++)
        ctx->made_units->push_back({.ordinal = objects[i]->ordinal,
                                    .object = list[i].object,
                                    .size = list[i].object_size,
                                    .is_needed = list[i].is_taken_from});
    ld::phase_time_report(ctx, "compile units");
    return true;
}

void pending_number(ld::Context *ctx, uint32_t input, uint32_t from)
{
    for (uint32_t k = from; k < ctx->inputs.pending.size(); k++) {
        ld::PendingMember &member = ctx->inputs.pending[k];
        member.ordinal = uint64_t{input} << 32 | (k - from);
        for (const MadeUnit &made : *ctx->made_units)
            if (made.ordinal == member.ordinal) {
                member.file_bytes = made.object;
                member.size = made.size;
                member.is_needed = made.is_needed;
                member.is_made = true;
            }
    }
}

} // namespace ld

} // extern "C++"
