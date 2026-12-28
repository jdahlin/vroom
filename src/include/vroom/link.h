/*
 * link.h: what a link is asked for, in the library's own terms.
 *
 * Purpose: options.h's counterpart for the linker: one vocabulary for GNU ld's,
 * ld64's and link.exe's ways of saying it.
 * Boundary: no spelling of an option.  The inputs are one ordered list, since a
 * linker's result depends on their order.
 * Lifetime: plain values; strings and spans belong to the Invocation or Plan
 * that holds them.
 */
#ifndef VCC_VROOM_LINK_H
#define VCC_VROOM_LINK_H

#include <stdint.h>
#include <string_view>
#include <variant>

#include "common/span.h"

namespace vroom
{

enum class LinkInputKind : uint8_t {
    File,     /* text: an object, archive or shared object */
    Library,  /* text: NAME, looked for in the library directories */
    Compiled, /* compile: the object of a source of this plan */
    /* states that hold for the inputs behind them */
    GroupBegin, /* the archives up to GroupEnd are searched until none adds */
    GroupEnd,
    WholeArchiveOn,
    WholeArchiveOff,
    AsNeededOn,
    AsNeededOff,
    PreferStatic,
    PreferShared
};

/* One word of the linker's ordered input list.  A state is an input because
   its meaning is its place among them */
struct LinkInput {
    LinkInputKind kind = LinkInputKind::File;
    std::string_view text;
    uint32_t compile = 0; /* Compiled: the index in Plan::compiles */
};

enum class LinkOutput : uint8_t {
    Executable,
    PositionIndependentExecutable,
    StaticExecutable,
    SharedLibrary,
    Relocatable
};

/* What only one object format's links have.  The alternative in use is the
   link's format: the linker never guesses it from an input */
struct ElfLinkOptions {
    std::string_view soname;
    std::string_view version_script;
    std::string_view linker_script;
    /* what starts the program; empty: the toolchain's, if it has one */
    std::string_view dynamic_linker;
    bool export_dynamic = false;
    bool build_id = false;
};
struct MachLinkOptions {
    std::string_view install_name;
    bool bundle = false;
};
struct PeLinkOptions {
    std::string_view import_library;
    bool console = true; /* the subsystem; false: windows */
};
struct WasmLinkOptions {
    bool has_entry = true;
    common::VspanRange<const std::string_view> exports;
};
using LinkFormat = std::variant<ElfLinkOptions, MachLinkOptions, PeLinkOptions,
                                WasmLinkOptions>;

struct LinkOptions {
    std::string_view output;
    LinkOutput kind = LinkOutput::Executable;
    std::string_view entry; /* empty: the format's usual */
    common::VspanRange<const std::string_view> library_directories;
    /* where the program looks for shared libraries when it runs */
    common::VspanRange<const std::string_view> run_directories;
    bool strip = false;
    bool collect_garbage = false;
    LinkFormat format;
};

} // namespace vroom
#endif
