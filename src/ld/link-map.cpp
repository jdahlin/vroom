/* -Map=FILE: what went where, as lld writes it. */
module;

#include <algorithm>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/itanium-demangle.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

namespace
{

/* a symbol an object defines, by where its line goes */
struct MapSymbol {
    uint32_t input_section = 0;
    uint64_t address = 0, size = 0;
    const char *name = nullptr;
    uint32_t order = 0; /* of those at one address */
};

struct LinkMap {
    ld::Context *ctx = nullptr;
    common::Buffer text = {};
    common::vector<MapSymbol> symbols;
    common::ItaniumDemangler *demangler = nullptr;
    /* the current output section's load address, less its address */
    uint64_t load_offset = 0;

    void symbols_collect();
    void columns(uint64_t address, uint64_t size, uint64_t alignment);
    void input_section(uint32_t section);
    void output_section(const ld::OutputSection &section);
};

bool map_symbol_before(const MapSymbol &a, const MapSymbol &b)
{
    if (a.input_section != b.input_section)
        return a.input_section < b.input_section;
    if (a.address != b.address)
        return a.address < b.address;
    return a.order < b.order;
}

void LinkMap::symbols_collect()
{
    for (const ld::Object *o : ctx->inputs.objects) {
        const uint32_t end = std::min(o->first_global_index, o->symbol_count);
        for (uint32_t i = 1; o->file_bytes && i < end; i++) {
            const ld::ElfSymbol *y = &o->symbols[i];
            if ((y->st_info & 15) == ld::SttSection ||
                !ld::symbol_is_in_section(y))
                continue;
            const uint32_t s =
                o->first_input_section + ld::symbol_section(o, y);
            symbols.push_back(
                {.input_section = s,
                 .address = ld::input_section_address(ctx, s, y->st_value),
                 .size = y->st_size,
                 .name = o->string_table + y->st_name,
                 .order = symbols.size()});
        }
    }
    for (const uint32_t g : ctx->symbols.order) {
        const ld::GlobalSymbol &s = ctx->symbols.globals[g];
        if (s.state != ld::LdSymbolStateObject || s.demoted ||
            s.input_section == LD_NONE)
            continue;
        symbols.push_back({.input_section = s.input_section,
                           .address = ld::global_symbol_address(ctx, g),
                           .size = s.size,
                           .name = ld::global_name(ctx, g),
                           .order = symbols.size()});
    }
    std::sort(symbols.begin(), symbols.end(), map_symbol_before);
}

void LinkMap::columns(uint64_t address, uint64_t size, uint64_t alignment)
{
    common::buffer_format_append(
        &text, "%16llx %16llx %8llx %5llu ",
        static_cast<unsigned long long>(address),
        static_cast<unsigned long long>(address + load_offset),
        static_cast<unsigned long long>(size),
        static_cast<unsigned long long>(alignment));
}

void LinkMap::input_section(uint32_t section)
{
    const ld::InputSection &in = ctx->inputs.sections[section];
    if (in.kind == ld::LdSectionKindNone)
        return;
    columns(ld::input_section_address(ctx, section, 0), in.size,
            std::max(in.alignment, 1u));
    common::buffer_append(&text, "        ");
    if (in.object == LD_NONE) {
        common::buffer_append(&text, "<internal>");
    } else {
        common::buffer_append(&text, ctx->inputs.objects[in.object]->path);
    }
    common::buffer_format_append(&text, ":(%s)\n", in.name);

    const MapSymbol first = {.input_section = section};
    const MapSymbol *at = std::lower_bound(symbols.begin(), symbols.end(),
                                           first, map_symbol_before);
    for (; at != symbols.end() && at->input_section == section; at++) {
        columns(at->address, at->size, 1);
        common::buffer_append(&text, "                ");
        if (!common::itanium_demangle(demangler, at->name, &text))
            common::buffer_append(&text, at->name);
        common::buffer_append(&text, "\n");
    }
}

void LinkMap::output_section(const ld::OutputSection &section)
{
    load_offset = 0;
    if (section.load_segment >= 0 && (section.flags & ld::ShfAlloc)) {
        const ld::ElfProgramHeader &segment =
            ctx->layout
                .program_headers[static_cast<uint32_t>(section.load_segment)];
        load_offset = segment.p_paddr - segment.p_vaddr;
    }
    columns(section.address, section.size,
            std::max(section.address_alignment, 1u));
    common::buffer_format_append(&text, "%s\n", section.name);
    for (const ld::Command &command : section.commands) {
        if (command.kind != ld::LdCommandInputSectionDescription)
            continue;
        for (const uint32_t s :
             ctx->script.input_descriptions[command.index].sections)
            input_section(s);
    }
}

} // namespace

int link_map_write(ld::Context *ctx)
{
    LinkMap map = {.ctx = ctx};
    map.demangler = common::itanium_demangler_new();
    map.symbols_collect();
    common::buffer_append(&map.text, "             VMA              LMA     "
                                     "Size Align Out     In      Symbol\n");
    for (const uint32_t o : ctx->layout.output_sections)
        map.output_section(ctx->script.sections[o]);
    common::itanium_demangler_free(map.demangler);

    bool is_written = false;
    if (!strcmp(ctx->options.map, "-")) {
        is_written = fwrite(map.text.p, 1, map.text.n, ctx->out) == map.text.n;
    } else {
        const int fd = port::file_create_at(ctx->options.directory_fd,
                                            ctx->options.map, 0666);
        if (fd >= 0) {
            is_written = port::file_write_all(fd, map.text.p, map.text.n);
            is_written = port::file_close(fd) == 0 && is_written;
        }
    }
    common::buffer_release(&map.text);
    if (is_written)
        return 0;
    ld::error_report(ctx, "cannot write link map %s: %s", ctx->options.map,
                     strerror(errno));
    return 1;
}

} // namespace ld

} // extern "C++"
