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
#include "vroom/options.h"
#include "vroom/storage.h"
#include "vroom/toolchain.h"

namespace vroom
{

/* how far the command goes */
enum class Action : uint8_t {
    Preprocess,
    Dependencies, /* only which files are read */
    Check,        /* diagnostics alone */
    Assembly,
    Object,
    Link
};

/* A file to compile, with what is its own: its language (-x counts from where
   it stands) and the names of its outputs */
struct SourceInput {
    std::string_view path;
    /* the bytes, when they are not read from `path` (standard input, an
       editor's unsaved text) */
    std::optional<std::string_view> text;
    LanguageOptions language;
    OutputOptions outputs;
};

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

using Input = std::variant<SourceInput, LinkInput>;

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
    bool strip = false;
    bool collect_garbage = false;
    LinkFormat format;
};

/* The command.  Owns every string and span in it (`storage`), so it can be
   moved and kept.  Written by one parser, read by any number of threads */
struct Invocation {
    Storage storage;
    Action action = Action::Link;
    common::Owned<common::vector<Input>> inputs; /* sources and link inputs,
                                                    in the command's order */
    /* shared by all sources */
    PreprocessorOptions preprocessor;
    CodegenRequest codegen;
    DiagnosticOptions diagnostics;
    ToolchainRequest toolchain; /* with the target of the whole command */
    LinkOptions link;           /* for Action::Link */
};

} // namespace vroom
#endif
