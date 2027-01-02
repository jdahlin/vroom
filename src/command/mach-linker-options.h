/*
 * mach-linker-options.h: the options that only macOS's linker has (ld64's), with
 * one dash.  Those it shares with GNU ld are in gnu-linker-options.h.
 * Boundary: included by gnu-linker.cpp alone.
 */
#ifndef VCC_COMMAND_MACH_LINKER_OPTIONS_H
#define VCC_COMMAND_MACH_LINKER_OPTIONS_H

#include "gnu-linker-reading.h"
#include "option-effects.h"

namespace command::gnu_linker
{

using vroom::MachLinkOptions;

static void bundle(Reading &reading, const Argument & /*argument*/)
{
    reading.kind = LinkOutput::SharedLibrary;
    reading.mach.bundle = true;
}

static constexpr OptionTable mach_options(
    "-",
    std::to_array<Option<Reading>>({
        Row::flag("dylib", set<&R::kind, LinkOutput::SharedLibrary>,
                  "Make a dynamic library"),
        Row::flag("bundle", bundle, "... one that a program opens"),
        Row::separate("bundle_loader",
                      text<&R::mach, &MachLinkOptions::bundle_loader>, "FILE",
                      "The program that does"),
        Row::flag("execute", nullptr),
        Row::flag("dynamic", nullptr),
        Row::separate("framework", link_input<LinkInputKind::Framework>, "NAME",
                      "Link a framework"),
        Row::joined_or_separate("F", append<&R::framework_directories>, "DIR",
                                "Look for frameworks in DIR"),
        Row::separate("install_name",
                      text<&R::mach, &MachLinkOptions::install_name>, "PATH",
                      "Where a program finds the library"),
        Row::separate("dylib_install_name",
                      text<&R::mach, &MachLinkOptions::install_name>),
        Row::separate("current_version",
                      text<&R::mach, &MachLinkOptions::current_version>),
        Row::separate("dylib_current_version",
                      text<&R::mach, &MachLinkOptions::current_version>),
        Row::separate("compatibility_version",
                      text<&R::mach, &MachLinkOptions::compatibility_version>),
        Row::separate("dylib_compatibility_version",
                      text<&R::mach, &MachLinkOptions::compatibility_version>),
        Row::separate("stack_size",
                      text<&R::mach, &MachLinkOptions::stack_size>, "SIZE",
                      "The first thread's stack, in hexadecimal"),
        Row::separate("exported_symbol", append<&R::exported_symbols>, "NAME",
                      "Export only NAME, and others so named"),
        Row::separate("exported_symbols_list",
                      append<&R::exported_symbol_lists>, "FILE",
                      "... and the names in FILE"),
        Row::separate("unexported_symbol", append<&R::hidden_symbols>),
        Row::separate("unexported_symbols_list",
                      append<&R::hidden_symbol_lists>),
        Row::separate("U", append<&R::unresolved_symbols>, "NAME",
                      "NAME may be undefined until the program runs"),
        Row::flag("headerpad_max_install_names",
                  set<&R::mach, &MachLinkOptions::install_names_padded, true>),
        Row::flag("dead_strip",
                  set<&R::link, &LinkOptions::collect_garbage, true>),
        Row::flag("no_dead_strip",
                  set<&R::link, &LinkOptions::collect_garbage, false>),
        /* what is so anyway */
        Row::flag("search_paths_first", nullptr),
        Row::flag("no_deduplicate", nullptr),
    }));

} // namespace command::gnu_linker
#endif
