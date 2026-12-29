/* request.cpp: a LinkRequest in the ELF linker's own options (ld/link-options.h).
   Its counterpart for a command line is option-parse.cpp. */

module;

#include <stdint.h>
#include <string.h>
#include <string_view>
#include <variant>
#include <stddef.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* `text` as the linker keeps it; null: it is empty */
static const char *text_keep(std::string_view text)
{
    if (text.empty())
        return nullptr;
    char *copy = static_cast<char *>(ld::region_alloc(text.size() + 1));
    memcpy(copy, text.data(), text.size());
    copy[text.size()] = 0;
    return copy;
}

static void texts_keep(common::VspanRange<const std::string_view> texts,
                       ld::Vector<const char *> &to)
{
    for (const std::string_view text : texts)
        to.push_back(ld::text_keep(text));
}

static void elf_options_apply(ld::Options &to, const ElfLinkOptions &elf)
{
    to.soname = ld::text_keep(elf.soname);
    ld::texts_keep(elf.version_scripts, to.version_scripts);
    ld::texts_keep(elf.dynamic_lists, to.dynamic_lists);
    ld::texts_keep(elf.dynamic_symbols, to.dynamic_symbols);
    ld::texts_keep(elf.excluded_archives, to.excluded_archives);
    ld::texts_keep(elf.wrapped_symbols, to.wrapped);
    to.script = ld::text_keep(elf.linker_script);
    to.orphan_handling = static_cast<int>(elf.orphan_sections);
    to.no_dynlinker = !elf.interpreted;
    to.export_dynamic = elf.export_dynamic;
    to.bsymbolic = elf.symbolic == SymbolicBinding::All;
    to.bsymbolic_functions = elf.symbolic == SymbolicBinding::Functions;
    to.no_undefined = elf.undefined_refused;
    to.stubs = elf.stubs;
    to.build_id = ld::text_keep(elf.build_id);
    to.eh_frame_header = elf.eh_frame_header;
    to.old_dtags = elf.run_path_is_old;
    to.no_relro = !elf.relocated_read_only;
    to.znow = elf.bound_at_start;
    to.znodelete = elf.never_unloaded;
    to.emit_relocations = elf.relocations_kept;
    to.notext = elf.text_relocations;
    to.no_apply_dynamic_relocations = !elf.dynamic_relocations_applied;
    to.pic_veneers = elf.position_independent_veneers;
    to.nmagic = elf.pages_unaligned;
    to.max_page_size = elf.page_size;
    if (!elf.comment.empty())
        to.comment = ld::text_keep(elf.comment);
}

/* in order: a state holds for the inputs behind it */
static void inputs_apply(ld::Context *ctx, const LinkRequest &request)
{
    bool whole = false;
    for (const LinkInput &input : request.inputs) {
        switch (input.kind) {
        case LinkInputKind::File:
            ld::input_add(ctx, ld::text_keep(input.text), whole);
            break;
        case LinkInputKind::Library:
            ld::library_add(ctx, ld::text_keep(input.text), whole);
            break;
        case LinkInputKind::Framework:  /* (macOS's) */
        case LinkInputKind::GroupBegin: /* (every archive is searched until */
        case LinkInputKind::GroupEnd:   /* none adds) */
            break;
        case LinkInputKind::WholeArchiveOn:
            whole = true;
            break;
        case LinkInputKind::WholeArchiveOff:
            whole = false;
            break;
        case LinkInputKind::AsNeededOn:
            ctx->options.as_needed = true;
            break;
        case LinkInputKind::AsNeededOff:
            ctx->options.as_needed = false;
            break;
        case LinkInputKind::PreferStatic:
            ctx->options.static_libraries_only = true;
            break;
        case LinkInputKind::PreferShared:
            ctx->options.static_libraries_only = false;
            break;
        case LinkInputKind::DataOn:
            ctx->options.inputs_are_data = true;
            break;
        case LinkInputKind::DataOff:
            ctx->options.inputs_are_data = false;
            break;
        }
    }
}

void request_apply(ld::Context *ctx, const LinkRequest &request)
{
    const LinkOptions &from = request.options;
    ld::Options &to = ctx->options;
    ld::options_reset(ctx);
    if (request.threads)
        ld::thread_count = static_cast<int>(request.threads);
    if (const auto *elf = std::get_if<ElfLinkOptions>(&from.format)) {
        ld::elf_options_apply(to, *elf);
        if (elf->interpreted)
            to.dynlinker = ld::text_keep(elf->dynamic_linker.empty()
                                             ? request.dynamic_linker
                                             : elf->dynamic_linker);
    }
    to.machine = request.is_arm ? 183 : 62;
    to.output_path = ld::text_keep(from.output);
    to.relocatable = from.kind == LinkOutput::Relocatable;
    to.shared = from.kind == LinkOutput::SharedLibrary;
    to.pie = from.kind == LinkOutput::PositionIndependentExecutable;
    to.static_libraries_only = from.kind == LinkOutput::StaticExecutable;
    to.entry = ld::text_keep(from.entry);
    to.sysroot = ld::text_keep(from.sysroot);
    to.map = ld::text_keep(from.map);
    for (const std::string_view directory : from.run_directories)
        ld::run_path_add(ctx, ld::text_keep(directory));
    to.strip_debug = from.stripped != Stripped::Nothing;
    to.discard_all = from.stripped == Stripped::AllSymbols ||
                     from.local_symbols == LocalSymbols::None;
    to.discard_locals = from.local_symbols == LocalSymbols::Named;
    to.garbage_collect_sections = from.collect_garbage.value_or(false);
    to.print_garbage_collected_sections = from.garbage_listed;
    to.relax = from.relaxes;
    to.fatal_warnings = from.warnings_are_errors;
    to.noinhibit_exec = from.written_despite_errors;
    ctx->diagnostics.error_limit = static_cast<int>(from.error_limit);
    ld::texts_keep(from.library_directories, to.library_directories);
    ld::texts_keep(request.system_library_directories, to.library_directories);
    ld::inputs_apply(ctx, request);
    ld::options_finish(ctx);
}

} // namespace ld

} // extern "C++"
