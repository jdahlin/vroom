/*
 * invocation.h: one command, understood: what a front end's parser makes and
 * the library starts from.
 *
 * Purpose: the border between "how it was written" and "what is wanted".  Two
 * command lines that ask for the same thing, clang's and cl's, give equal
 * invocations.
 * Boundary: no argv, no option's spelling, no default that depends on the
 * machine.  Making one runs nothing and writes nothing.  Questions that make
 * no output (--version, -print-...) are not invocations: they stay in the
 * front end (command/command.h).
 */
#ifndef VCC_VROOM_INVOCATION_H
#define VCC_VROOM_INVOCATION_H

#include <optional>
#include <stdint.h>
#include <string_view>
#include <variant>

#include "common/vector.h"
#include "vroom/inspection.h"
#include "vroom/files.h"
#include "vroom/link.h"
#include "vroom/options.h"
#include "vroom/storage.h"
#include "vroom/toolchain.h"

namespace vroom
{

/* how far the command goes */
enum class Action : uint8_t {
    Preprocess,
    Dependencies,       /* only which files are read */
    ModuleDependencies, /* the modules provided and needed, in P1689's JSON */
    Check,              /* diagnostics alone */
    Assembly,
    Object,
    Link
};

/* A file to compile, with what is its own: its language (-x counts from where
   it stands) and the names of its outputs */
struct SourceInput {
    std::string_view path; /* "-": the given file of that name */
    /* a header by itself: what would be an object is a precompiled header, and
       no link has it */
    bool is_header = false;
    bool is_preprocessed = false; /* .i, .s: the preprocessor does not run */
    bool is_module_unit = false;  /* C++: it has to declare a module */
    bool is_module_file = false; /* the unit is in OutputOptions::module_file */
    LanguageOptions language;
    OutputOptions outputs;
};

using Input = std::variant<SourceInput, LinkInput>;

/* The command.  What its strings and spans point to is in `storage`: who fills
   one copies there (nothing checks it), and it can then be moved and kept.  Written by one parser, read by any number of threads */
struct Invocation {
    Storage storage;
    Action action = Action::Link;
    /* what relative paths are relative to.  Absolute; the library never asks
       the process for its own */
    std::string_view directory;
    /* contents in place of files on disk, for every job of the command */
    common::VspanRange<const GivenFile> given_files;
    /* for __DATE__, __TIME__ and a PE file's header, in seconds since 1970: the
       clock's or SOURCE_DATE_EPOCH's, as the front end found it */
    int64_t time = 0;
    common::Owned<common::vector<Input>> inputs; /* sources and link inputs,
                                                    in the command's order */
    /* shared by all sources */
    PreprocessorOptions preprocessor;
    CodegenRequest codegen;
    DiagnosticOptions diagnostics;
    InspectionOptions inspection;
    ToolchainRequest toolchain; /* with the target of the whole command */
    HeaderUse headers;
    /* C++ sources search these in place of the C++ library's; empty: none */
    common::VspanRange<const std::string_view> cxx_library_directories;
    std::optional<CxxLibrary> cxx_library; /* empty: the target's usual */
    LinkOptions link;                      /* for Action::Link */
    RuntimeUse runtime;                    /* ... from the toolchain */
};

} // namespace vroom
#endif
