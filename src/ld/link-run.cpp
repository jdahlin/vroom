/* ld_link_run(): the passes of one ELF link, in order. */
module;

#include <utility>
#include <algorithm>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

static int passes_run(ld::Context *ctx);

static bool old_constructor_section(const char *name)
{
    return !strcmp(name, ".ctors") || !strncmp(name, ".ctors.", 7) ||
           !strcmp(name, ".dtors") || !strncmp(name, ".dtors.", 7);
}

/* .ctors and .dtors are GCC's, from before .init_array and .fini_array (System V gABI, "Initialization and
   Termination Functions"): only a startup object that brings such a section itself reads them, and today's do
   not.  Without one the constructors would silently never run. */
static void old_constructors_refuse(ld::Context *ctx)
{
    const ld::InputSection *first = nullptr;
    for (const auto &section : ctx->inputs.sections) {
        if (section.object == LD_NONE || !section.size ||
            section.output_section == LD_NONE ||
            section.output_section == LD_OUTPUT_SECTION_DISCARD ||
            !old_constructor_section(section.name))
            continue;
        const char *path = ctx->inputs.objects[section.object]->path;
        const char *slash = strrchr(path, '/');
        if (!strncmp(slash ? slash + 1 : path, "crt", 3))
            return;
        if (!first)
            first = &section;
    }
    if (first)
        ld::error_report(ctx,
                         "%s:(%s): nothing runs the functions of this section; "
                         "compile the file for .init_array and .fini_array",
                         ctx->inputs.objects[first->object]->path, first->name);
}

int link_run(ld::Context *ctx, int argc, char **argv)
{
    ld::thread_count = ld::parallel_default_width();
    ld::arguments_parse(ctx, argc, argv);
    if (ctx->finished)
        return 0;
    return ld::passes_run(ctx);
}

int link_run(ld::Context *ctx, const LinkRequest &request)
{
    ld::thread_count = ld::parallel_default_width();
    ld::request_apply(ctx, request);
    return ld::passes_run(ctx);
}

static int passes_run(ld::Context *ctx)
{
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return 1;
    /* the standalone tool: the process is this link, so --threads is the budget */
    if (ld::standalone && ld::thread_count > port::task_budget())
        port::task_budget_set(ld::thread_count);
    double t0 = ld::clock_now();
    ctx->timing.start_time = t0;
    ctx->timing.start_counters = port::performance_now();
    if (ctx->timing.enabled) {
        ctx->timing.start_faults = ld::minor_fault_count();
    } else {
        ctx->timing.start_faults = 0;
    }
    ctx->relocations.pic = ctx->options.shared || ctx->options.pie;

    ld::inputs_load(ctx);
    ld::phase_time_report(ctx, "map+parse inputs");
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return 1;
    for (auto *dso : ctx->dso.dsos)
        if (!ctx->inputs.objects.empty() &&
            (dso->machine == 62) != ctx->inputs.x86) {
            const char *found = "AArch64", *expected = "x86-64";
            if (dso->machine == 62)
                std::swap(found, expected);
            ld::error_report(
                ctx, "%s is incompatible with the other inputs (%s, not %s)",
                dso->path, found, expected);
            return 1;
        }
    if (!ctx->inputs.x86 && !ctx->inputs.objects.empty() && ctx->options.pie &&
        ctx->dso.dsos.empty()) {
        ld::error_report(
            ctx, "-pie without shared objects is supported for x86-64 only");
        return 1;
    }
    /* arm64: a dynamic executable only when a shared object is linked (the kernel's links have scripts or are static) */
    if (ctx->inputs.x86) {
        ctx->dyn.dynexe =
            !ctx->options.shared && !ctx->options.relocatable &&
            (!ctx->dso.dsos.empty() ||
             (ctx->options.pie && !ctx->options.static_libraries_only));
    } else {
        ctx->dyn.dynexe = !ctx->options.shared && !ctx->options.relocatable &&
                          !ctx->dso.dsos.empty();
    }
    ld::global_table_init(ctx);
    if (ctx->options.script) {
        size_t n = 0;
        uint8_t *b = ld::file_map(ctx, ctx->options.script, &n);
        if (!b)
            return 1;
        ld::script_parse(ctx, reinterpret_cast<const char *>(b), n);
        if (std::atomic_load(&ctx->diagnostics.error_count))
            return 1;
        /* one that lays nothing out: the file is as without it (lld) */
        if (ctx->script.commands.empty() && !ctx->script.has_phdrs)
            ctx->options.script = nullptr;
    }
    ctx->dyn.shlib = ctx->options.shared && !ctx->options.script &&
                     !ctx->options.relocatable;
    if (ctx->dyn.shlib)
        ctx->dyn.dynexe = true;
    ctx->dyn.deflayout = !ctx->options.script && !ctx->options.relocatable &&
                         (!ctx->options.shared || ctx->dyn.shlib);
    if (ctx->options.pie || ctx->dyn.shlib) {
        ctx->dyn.image_base = 0;
    } else {
        ctx->dyn.image_base = 0x200000;
    }
    for (uint32_t i = 0; i < ctx->options.version_scripts.size(); i++) {
        size_t n = 0;
        uint8_t *b = ld::file_map(ctx, ctx->options.version_scripts[i], &n);
        if (!b)
            return 1;
        ld::version_script_parse(
            ctx, static_cast<const char *>(static_cast<const void *>(b)), n);
        if (std::atomic_load(&ctx->diagnostics.error_count))
            return 1;
    }
    ctx->script.dynamic_list_first = ctx->script.version_nodes.size();
    for (uint32_t i = 0; i < ctx->options.dynamic_lists.size(); i++) {
        size_t n = 0;
        uint8_t *b = ld::file_map(ctx, ctx->options.dynamic_lists[i], &n);
        if (!b)
            return 1;
        ld::dynamic_list_parse(
            ctx, static_cast<const char *>(static_cast<const void *>(b)), n);
        if (std::atomic_load(&ctx->diagnostics.error_count))
            return 1;
    }
    for (uint32_t i = 0; i < ctx->options.dynamic_symbols.size(); i++) {
        const char *glob = ctx->options.dynamic_symbols[i];
        size_t size = strlen(glob) + sizeof "{;};";
        char *list = static_cast<char *>(ld::region_alloc(size));
        int length = snprintf(list, size, "{%s;};", glob);
        ld::dynamic_list_parse(ctx, list, static_cast<size_t>(length));
    }
    ld::input_sections_alloc(ctx, 0);
    ld::parallel_for(ctx->inputs.objects.size(), ld::input_sections_fill, ctx);
    ld::comdat_groups_deduplicate(ctx);
    ld::gnu_property_drop(ctx);
    ld::parallel_for(ctx->inputs.objects.size(), ld::object_symbols_resolve,
                     ctx);
    if (ld::units_replace(ctx)) {
        ctx->restarts = true;
        return 0;
    }
    ld::parallel_for(ctx->inputs.objects.size(), ld::duplicate_symbols_check,
                     ctx);
    ld::wrapped_symbols_redirect(ctx);
    ld::phase_time_report(ctx, "resolve symbols");
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return 1;
    if (ctx->options.relocatable)
        return ld::relocatable_link(ctx);

    if (ctx->options.stubs) {
        ld::stubs_collect(ctx);
        if (ctx->symbols.stub_count) {
            ld::Object *o = ld::stub_object_create(ctx, ctx->symbols.stub_names,
                                                   ctx->symbols.stub_count);
            o->index = ctx->inputs.objects.size();
            ctx->inputs.objects.push_back(o);
            ld::input_sections_alloc(ctx, o->index);
            ld::input_sections_fill(ctx, o->index);
            ld::object_symbols_resolve(ctx, o->index);
            ld::stub_list_write(ctx);
        }
    }
    ctx->inputs.real_object_count = ctx->inputs.objects.size();
    ld::script_symbols_declare(ctx);
    ld::global_order_build(ctx);
    ld::parallel_for(ctx->symbols.order.size(), ld::global_symbol_finish_task,
                     ctx);
    ld::symbol_versions_assign(ctx);
    ld::phase_time_report(ctx, "script symbols, order");

    if (ctx->options.garbage_collect_sections || !ctx->made_units->empty())
        ld::sections_garbage_collect(ctx,
                                     ctx->options.entry  ? ctx->options.entry
                                     : ctx->script.entry ? ctx->script.entry
                                                         : "_start");
    ld::common_symbols_replace(ctx);
    ld::synthetic_sections_add(ctx);
    ld::input_sections_assign(ctx);
    /* commit sections into their output sections, in order */
    for (uint32_t c = 0; c < ctx->script.commands.size(); c++) {
        if (ctx->script.commands[c].kind != ld::LdCommandOutputSection)
            continue;
        ld::OutputSection *os =
            &ctx->script.sections[ctx->script.commands[c].index];
        for (uint32_t k = 0; k < os->commands.size(); k++)
            if (os->commands[k].kind == ld::LdCommandInputSectionDescription) {
                ld::InputSectionDescription *d =
                    &ctx->script.input_descriptions[os->commands[k].index];
                for (auto section : d->sections)
                    ld::section_commit(ctx, os, &ctx->inputs.sections[section]);
            }
    }
    if (ctx->dyn.deflayout)
        old_constructors_refuse(ctx);
    ld::dynamic_symbol_define(ctx);
    ld::define_reserved(ctx);
    ld::start_stop_symbols_define(ctx);
    ld::parallel_for(ctx->symbols.order.size(), ld::symbols_demote, ctx);
    ld::undefined_symbols_report(ctx);
    ld::phase_time_report(ctx, "assign sections");
    ld::merges_finalize(ctx);
    ld::phase_time_report(ctx, "merge sections");
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return 1;

    ld::symbol_assignments_process(ctx);
    ld::output_sections_adjust(ctx);
    if (ctx->output.got_section != LD_NONE)
        for (auto *object : ctx->inputs.objects)
            if (object->file_bytes && object->first_global_index) {
                object->local_needs_got = static_cast<std::atomic<uint8_t> *>(
                    calloc(object->first_global_index, 1));
                object->local_needs_tlsgd = static_cast<std::atomic<uint8_t> *>(
                    calloc(object->first_global_index, 1));
            }
    if (!ctx->options.relocatable)
        for (auto *object : ctx->inputs.objects)
            if (object->file_bytes && object->first_global_index)
                object->local_ifunc = static_cast<std::atomic<uint8_t> *>(
                    calloc(object->first_global_index, 1));
    void (*selected)(void *, size_t) = nullptr;
    if (ctx->inputs.x86) {
        selected = ld::x64_ld_relocation_scan;
    } else {
        selected = ld::a64_ld_relocation_scan;
    }
    ld::parallel_for(ctx->inputs.sections.size(), selected, ctx);
    ld::dyn_localize(ctx);
    if (ctx->dyn.dynexe || ctx->dyn.deflayout) {
        ld::ifunc_assign(ctx);
        if (!ctx->dyn.dynexe)
            ld::ifunc_static_finish(ctx);
    } else if (!ctx->options.relocatable) {
        ld::ifunc_refuse(ctx);
    }
    /* .got: one slot per symbol, globals in symbol id order, then the locals by
	 * file (lld postScanRelocations) */
    for (uint32_t i = 0; i < ctx->symbols.order.size(); i++) {
        uint32_t g = ctx->symbols.order[i];
        if (std::atomic_load(&ctx->symbols.globals[g].needs_got)) {
            ctx->symbols.globals[g].got_index = ctx->output.got_symbols.size();
            ctx->output.got_symbols.push_back(g);
            if (ld::got_slot_is_symbolic(ctx, g) ||
                (ctx->relocations.pic && ctx->output.got_section != LD_NONE &&
                 !ld::global_symbol_is_absolute(ctx, g) &&
                 ctx->symbols.globals[g].state != ld::LdSymbolStateUndefined &&
                 !ctx->symbols.globals[g].demoted))
                ctx->inputs.sections[ctx->output.got_section]
                    .dynamic_relocation_count++;
        }
    }
    for (uint32_t i = 0;
         ctx->output.got_section != LD_NONE && i < ctx->inputs.objects.size();
         i++) {
        ld::Object *o = ctx->inputs.objects[i];

        for (uint32_t k = 0; o->local_needs_got && k < o->first_global_index;
             k++)
            if (o->local_needs_got[k]) {
                if (!o->local_got_index)
                    o->local_got_index =
                        static_cast<uint32_t *>(ld::region_alloc(
                            o->first_global_index * sizeof(uint32_t)));
                o->local_got_index[k] = ctx->output.got_symbols.size() +
                                        ctx->output.got_locals.size();
                ctx->output.got_locals.push_back(
                    (VCC_LITERAL(ld::GotLocation, i, k)));
                if (ctx->relocations.pic &&
                    o->symbols[k].st_shndx != ld::ShnAbs)
                    ctx->inputs.sections[ctx->output.got_section]
                        .dynamic_relocation_count++;
            }
    }
    /* shared objects: a pair of slots per general-dynamic TLS target, the
       dynamic linker's DTPMOD64 and DTPOFF64 (arm64: one TLSDESC for both) */
    if (ctx->output.got_section != LD_NONE && ctx->options.shared) {
        auto next_slot = [&] {
            return ctx->output.got_symbols.size() +
                   ctx->output.got_locals.size() +
                   2 * ctx->output.got_tls.size();
        };
        uint32_t dyn_count = 0;

        for (uint32_t i = 0; i < ctx->symbols.order.size(); i++) {
            uint32_t g = ctx->symbols.order[i];
            ld::GlobalSymbol *s = &ctx->symbols.globals[g];

            if (!std::atomic_load(&s->needs_tlsgd))
                continue;
            s->tlsgd_index = next_slot();
            ctx->output.got_tls.push_back(ld::TlsGotEntry{.object_index = 0,
                                                          .symbol_index = 0,
                                                          .global = g,
                                                          .module = false});
            dyn_count++;
            if (ctx->inputs.x86 && ld::tls_pair_is_symbolic(ctx, g))
                dyn_count++;
        }
        for (uint32_t i = 0; i < ctx->inputs.objects.size(); i++) {
            ld::Object *o = ctx->inputs.objects[i];

            for (uint32_t k = 0;
                 o->local_needs_tlsgd && k < o->first_global_index; k++)
                if (o->local_needs_tlsgd[k]) {
                    if (!o->local_tlsgd_index)
                        o->local_tlsgd_index =
                            static_cast<uint32_t *>(ld::region_alloc(
                                o->first_global_index * sizeof(uint32_t)));
                    o->local_tlsgd_index[k] = next_slot();
                    ctx->output.got_tls.push_back(
                        (ld::TlsGotEntry{.object_index = i,
                                         .symbol_index = k,
                                         .global = LD_NONE,
                                         .module = false}));
                    dyn_count++;
                }
        }
        if (std::atomic_load(&ctx->output.tls_ld_needed)) {
            ctx->output.tls_ld_index = next_slot();
            ctx->output.got_tls.push_back(ld::TlsGotEntry{.object_index = 0,
                                                          .symbol_index = 0,
                                                          .global = LD_NONE,
                                                          .module = true});
            dyn_count++;
        }
        ctx->inputs.sections[ctx->output.got_section]
            .dynamic_relocation_count += dyn_count;
    }
    if (ctx->output.got_section != LD_NONE)
        ctx->inputs.sections[ctx->output.got_section].size =
            static_cast<uint64_t>(ctx->output.got_symbols.size() +
                                  ctx->output.got_locals.size() +
                                  2 * ctx->output.got_tls.size()) *
            8;
    if (ctx->inputs.x86 && ctx->dyn.gotplt_isec != LD_NONE && !ctx->dyn.dynexe)
        ctx->inputs.sections[ctx->dyn.gotplt_isec].size =
            8 * (3 + static_cast<uint64_t>(ctx->dyn.ifuncs.size()));
    ld::dyn_after_scan(ctx);
    if (ctx->dyn.dynexe)
        ld::output_sections_adjust(ctx);
    ctx->output.relative_count = 0;
    for (const auto &section : ctx->inputs.sections)
        ctx->output.relative_count += section.dynamic_relocation_count;
    if (ctx->output.rela_dyn_section != LD_NONE)
        ctx->inputs.sections[ctx->output.rela_dyn_section].size =
            ctx->output.relative_count * sizeof(ld::ElfRela);
    if (ctx->output.rela_dyn_section != LD_NONE &&
        !ctx->output.relative_count &&
        ld::input_section_is_live(ctx, ctx->output.rela_dyn_section)) {
        /* lld drops an empty .rela.dyn (RelocationSection::isNeeded) */
        ld::InputSectionDescription *d =
            &ctx->script
                 .input_descriptions[ctx->inputs
                                         .sections[ctx->output.rela_dyn_section]
                                         .input_description];
        erase(d->sections, ctx->output.rela_dyn_section);
        ctx->inputs.sections[ctx->output.rela_dyn_section].output_section =
            LD_NONE;
        ld::output_sections_adjust(ctx);
    }
    ld::dynamic_sections_build(ctx);
    ld::phase_time_report(ctx, "scan relocations");
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return 1;

    /* room for thunk sections without moving isecs */
    ctx->inputs.sections.reserve(size_t{ctx->inputs.sections.size()} + 4096);
    /* output sections in header order (live ones, script order) */
    ctx->layout.output_sections.clear();
    for (uint32_t c = 0; c < ctx->script.commands.size(); c++)
        if (ctx->script.commands[c].kind == ld::LdCommandOutputSection &&
            ctx->script.sections[ctx->script.commands[c].index].live) {
            ctx->layout.output_sections.push_back(
                ctx->script.commands[c].index);
            ctx->script.sections[ctx->script.commands[c].index]
                .section_header_index = ctx->layout.output_sections.size();
        }
    /* e_shnum and st_shndx are 16 bits below SHN_LORESERVE; more needs
       extended numbering (sh_size of section 0, SHT_SYMTAB_SHNDX) */
    if (ctx->options.emit_relocations)
        ld::emitted_relocations_collect(ctx);
    uint32_t headers =
        ctx->layout.output_sections.size() + ctx->output.emitted.size() + 1;
    if (headers >= ld::ShnLoreserve) {
        ld::error_report(ctx, "too many output sections (%u)", headers);
        return 1;
    }

    ld::addresses_assign(ctx);
    int pass = 0;
    for (;;) {
        bool changed = ld::a64_ld_thunks_create(ctx, pass);
        pass++;
        if (changed && pass >= 30) {
            ld::error_report(ctx, "address assignment did not converge");
            break;
        }
        bool chg2 = ld::addresses_assign(ctx);
        if (!changed && !chg2)
            break;
    }
    ctx->layout.in_layout = true;
    ld::addresses_assign(ctx);
    ctx->layout.in_layout = false;
    for (auto stop_symbol : ctx->symbols.stop_symbols)
        ctx->symbols.globals[stop_symbol].expression_value.value =
            ctx->script
                .sections[ctx->symbols.globals[stop_symbol]
                              .expression_value.index]
                .size;
    for (uint32_t i = 0; i < ctx->script.address_errors.size(); i++)
        ld::error_report(ctx, "%s", ctx->script.address_errors[i]);
    for (uint32_t i = 0; i < ctx->script.assert_failures.size(); i++)
        ld::error_report(ctx, "%s", ctx->script.assert_failures[i]);
    ld::phase_time_report(ctx, "layout");
    if (std::atomic_load(&ctx->diagnostics.error_count))
        return 1;

    /* drop empty thunk sections (none are kept by construction) */
    if (ctx->script.has_phdrs) {
        ld::script_program_headers_create(ctx);
    } else {
        ld::program_headers_create(ctx);
        ld::program_headers_finish(ctx);
        for (int it = 0;
             ctx->dyn.deflayout &&
             ctx->layout.program_headers.size() != ctx->dyn.def_nph && it < 4;
             it++) {
            ctx->dyn.def_nph = ctx->layout.program_headers.size();
            ctx->layout.in_layout = true;
            ld::addresses_assign(ctx);
            ctx->layout.in_layout = false;
            ld::program_headers_create(ctx);
            ld::program_headers_finish(ctx);
        }
    }
    ld::patch_reserved(ctx);
    /* symtab and shstrtab sizes are needed before file offsets */
    ld::section_name_table_build(ctx);
    ld::symbol_table_build(ctx);
    ld::dynamic_section_links_set(ctx);
    ld::dyn_shdrs(ctx);
    {
        ld::OutputSection *os =
            &ctx->script.sections[ld::input_section_output_section(
                ctx, ctx->output.symtab_section)];
        os->link = ctx->script
                       .sections[ld::input_section_output_section(
                           ctx, ctx->output.strtab_section)]
                       .section_header_index;
        os->info = ctx->symbol_table.local_count;
        os->entry_size = sizeof(ld::ElfSymbol);
    }
    /* sizes of the non-alloc synthetic sections changed: re-run layout of them */
    for (uint32_t i = 0; i < ctx->layout.output_sections.size(); i++) {
        ld::OutputSection *os =
            &ctx->script.sections[ctx->layout.output_sections[i]];
        if (os->flags & ld::ShfAlloc)
            continue;
        bool dummy = false;
        uint64_t d = ctx->layout.dot;
        ctx->layout.dot = 0;
        ld::output_section_offsets_assign(ctx, ctx->layout.output_sections[i],
                                          &dummy);
        ctx->layout.dot = d;
    }
    ld::file_offsets_assign(ctx);
    ld::phase_time_report(ctx, "phdrs, symtab sizes, offsets");

    ctx->output.image = ld::output_image_map(ctx, ctx->layout.file_size);
    /* RELATIVE relocations: per section, in address order */
    if (ctx->output.rela_dyn_section != LD_NONE && ctx->output.relative_count) {
        ld::Vector<uint32_t> dl;
        for (uint32_t i = 0; i < ctx->inputs.sections.size(); i++)
            if (ctx->inputs.sections[i].dynamic_relocation_count)
                dl.push_back(i);
        ld::section_ids_sort(ctx, dl.data(), dl.size(),
                             ld::LdSectionOrderAddress);
        uint32_t at = 0;
        for (auto entry : dl) {
            ctx->inputs.sections[entry].first_dynamic_relocation = at;
            at += ctx->inputs.sections[entry].dynamic_relocation_count;
        }
        /* built in place in the output image */
        ctx->relocations.rela_dyn_buffer =
            static_cast<ld::ElfRela *>(static_cast<void *>(
                ctx->output.image +
                ctx->script
                    .sections[ld::input_section_output_section(
                        ctx, ctx->output.rela_dyn_section)]
                    .offset +
                ctx->inputs.sections[ctx->output.rela_dyn_section].offset));
    }
    ctx->output.write_jobs.clear();
    for (const auto &command : ctx->script.commands) {
        if (command.kind != ld::LdCommandOutputSection ||
            !ctx->script.sections[command.index].live)
            continue;
        ld::OutputSection *os = &ctx->script.sections[command.index];
        for (const auto &entry : os->commands)
            if (entry.kind == ld::LdCommandInputSectionDescription) {
                ld::InputSectionDescription *d =
                    &ctx->script.input_descriptions[entry.index];
                for (unsigned int section : d->sections)
                    ctx->output.write_jobs.push_back(section);
            }
    }
    ld::final_addresses_compute(ctx);
    ld::gap_fills_write(ctx);
    ld::parallel_for(ctx->output.write_jobs.size(), ld::input_section_write,
                     ctx);
    ld::dynamic_sections_write(ctx);
    ld::dyn_write(ctx);
    ld::eh_frame_header_write(ctx);
    ld::phase_time_report(ctx, "copy + relocate");
    ld::symbol_table_fill(ctx);
    ld::parallel_for(ctx->output.emitted_jobs.size(),
                     ld::emitted_relocations_write, ctx);
    ld::synthetic_sections_write(ctx);
    ld::headers_write(ctx);
    ld::phase_time_report(ctx, "symtab, headers");
    if (std::atomic_load(&ctx->diagnostics.error_count)) {
        ld::output_image_discard(ctx);
        return 1;
    }
    ld::build_id_write(ctx);
    ld::phase_time_report(ctx, "build id");
    int rc = ld::output_file_write(ctx);
    if (!rc && ctx->options.map && *ctx->options.map)
        rc = ld::link_map_write(ctx);
    ld::phase_time_report(ctx, "write");
    if (ctx->timing.enabled)
        fprintf(ctx->diagnostics.error_stream,
                "  %-28s %7.2f ms (%u objects, %u sections, %u globals, %llu "
                "MB out, %d threads)\n",
                "total", (ld::clock_now() - t0) * 1e3,
                ctx->inputs.objects.size(), ctx->inputs.sections.size(),
                ctx->symbols.order.size(),
                static_cast<unsigned long long>(ctx->layout.file_size >> 20),
                ld::thread_count);
    ld::region_unmap(ctx->output.image, ctx->layout.file_size);
    for (auto *object : ctx->inputs.objects)
        ld::object_unmap(object);
    for (auto *dso : ctx->dso.dsos)
        for (const auto &input : ctx->options.inputs)
            if (input.buf == dso->buf)
                ld::region_unmap(dso->buf, dso->size);
    ld::global_table_free(ctx);
    ctx->dyn.xstr_index.release();
    if (rc || std::atomic_load(&ctx->diagnostics.error_count)) {
        return 1;
    }
    return 0;
}

} // namespace ld

} // extern "C++"
