/* pe-request.cpp: a LinkRequest in the PE linker's own options
   (ld/link-options.h).  Its counterparts for a command line are pe-options.cpp
   and pe-options-msvc.cpp. */

namespace ld
{

/* `text` as the linker keeps it; null: it is empty */
static const char *pe_text_keep(std::string_view text)
{
    return text.empty() ? nullptr : pe_strndup(text.data(), text.size());
}

static void pe_request_inputs(const LinkRequest &request)
{
    bool whole = false;
    bool is_static =
        request.options.kind == LinkOutput::StaticExecutable ||
        request.options.kind == LinkOutput::StaticPositionIndependentExecutable;
    for (const LinkInput &input : request.inputs) {
        const char *text = pe_text_keep(input.text);
        switch (input.kind) {
        case LinkInputKind::File:
            pe_file_add(text, whole);
            break;
        case LinkInputKind::Library:
            if (request.is_microsoft)
                pe_input_add(input.text.ends_with(".lib")
                                 ? text
                                 : pe_format("%s.lib", text),
                             whole, true);
            else
                pe_library_add(text, is_static, whole);
            break;
        case LinkInputKind::WholeArchiveOn:
            whole = true;
            break;
        case LinkInputKind::WholeArchiveOff:
            whole = false;
            break;
        case LinkInputKind::PreferStatic:
            is_static = true;
            break;
        case LinkInputKind::PreferShared:
            is_static = false;
            break;
        case LinkInputKind::Framework:  /* (macOS's) */
        case LinkInputKind::GroupBegin: /* (every library is read until none */
        case LinkInputKind::DataOn:     /* (ELF's alone) */
        case LinkInputKind::DataOff:
        case LinkInputKind::GroupEnd:   /* adds, and an unused DLL is not */
        case LinkInputKind::AsNeededOn: /* named) */
        case LinkInputKind::AsNeededOff:
            break;
        }
    }
}

static void pe_request_apply(const LinkRequest &request)
{
    const LinkOptions &from = request.options;
    pe_options_reset(request.is_microsoft);
    cfg.output = pe_text_keep(from.output);
    cfg.dll = from.kind == LinkOutput::SharedLibrary;
    cfg.entry = pe_text_keep(from.entry);
    cfg.map_file = pe_text_keep(from.map);
    cfg.fatal_warnings = from.warnings_are_errors;
    if (from.collect_garbage) {
        cfg.gc = *from.collect_garbage;
        cfg.msvc_gc_set = true;
    }
    if (from.stripped == Stripped::AllSymbols)
        cfg.debug = 0;
    else if (from.stripped == Stripped::DebugInfo)
        cfg.debug = 1;
    if (const auto *pe = std::get_if<PeLinkOptions>(&from.format)) {
        cfg.implib = pe_text_keep(pe->import_library);
        if (pe->console)
            cfg.subsystem = *pe->console ? ImageSubsystemWindowsCui
                                         : ImageSubsystemWindowsGui;
    }
    for (const std::string_view name : from.required_symbols) {
        /* (link.exe's /include must be there, GNU's -u may be) */
        if (request.is_microsoft)
            cfg.includes.push_back(pe_text_keep(name));
        else
            cfg.optional_includes.push_back(pe_text_keep(name));
    }
    pe_sysroot = pe_text_keep(from.sysroot);
    for (const auto &list :
         {from.library_directories, request.system_library_directories})
        for (const std::string_view directory : list)
            pe_search_dirs.push_back(pe_with_sysroot(pe_text_keep(directory)));
    pe_request_inputs(request);
    pe_options_finish(std::nullopt);
}

} // namespace ld
