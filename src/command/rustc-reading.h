/*
 * rustc-reading.h: a rustc command line while it is read: what the rows of
 * rustc-options.h write to.
 *
 * Boundary: as clang-reading.h's: the invocation has each group once, and what
 * is kept here waits for the last word.
 */
#ifndef VCC_COMMAND_RUSTC_READING_H
#define VCC_COMMAND_RUSTC_READING_H

#include <optional>
#include <string_view>

#include "command-reading.h"
#include "command/rustc.h"
#include "option-effects.h"
#include "option-table.h"

namespace command::rustc
{

/* --emit=KIND[=FILE] */
struct Emitted {
    bool is_on = false;
    std::string_view path; /* empty: named by the crate */
};

struct Reading : CommandReading {
    Command &rustc;

    vroom::RustOptions rust;

    List<std::string_view> conditions, attributes, link_words, link_arguments;
    List<std::string_view> features; /* -C target-feature */
    List<vroom::RustLint> lints;
    List<vroom::RustRemap> remaps;
    List<CrateUse> uses;
    Emitted program, metadata, dependencies;
    /* --emit of a form that vroom has not (llvm-ir): the crate is checked */
    std::string_view unwritten;
    bool emits = false; /* any --emit */
    bool verbose = false;
    std::string_view source; /* empty: none yet */
    std::string_view output, output_directory, extra_name, metadata_hash,
        incremental;
    std::string_view sysroot, triple;
    bool links_statically = false;
    bool leaves_library_out = false;

    explicit Reading(Command &to) : CommandReading(to.parsed), rustc(to)
    {
    }

    vroom::CodegenSettings &settings()
    {
        return invocation.codegen.settings;
    }
    vroom::CodegenRequest &codegen()
    {
        return invocation.codegen;
    }
    vroom::DebugOptions &debug()
    {
        return settings().debug;
    }
    vroom::Target &target()
    {
        return invocation.toolchain.target;
    }
    vroom::LinkOptions &link()
    {
        return invocation.link;
    }
};

using R = Reading;
using Row = OptionRow<Reading>;

} // namespace command::rustc
#endif
