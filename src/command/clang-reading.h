/*
 * clang-reading.h: the state of reading one clang command line.
 *
 * Purpose: what the options of clang-options.h and gnu-linker-options.cpp
 * write to while the words are read, and clang.cpp makes the invocation of
 * when all are.
 * Boundary: private to the clang front end.  A field is what was said so far;
 * a choice that depends on several words waits for clang.cpp's finish.
 */
#ifndef VCC_COMMAND_CLANG_READING_H
#define VCC_COMMAND_CLANG_READING_H

#include <initializer_list>
#include <optional>
#include <string_view>

#include "command/clang.h"
#include "common/vector.h"
#include "option-table.h"

namespace command::clang
{

template <class T> using List = common::Owned<common::vector<T>>;

/* what -x says of the inputs behind it */
enum class InputLanguage : uint8_t {
    BySuffix,
    C,
    Cxx,
    Rust,
    Assembler,
    AssemblerWithPreprocessor
};

struct Reading {
    ParsedCommand &command;
    vroom::Invocation &invocation; /* command's; its storage owns the words */

    /* the command as a whole */
    bool cxx_program = false; /* clang++: C sources are C++ */
    vroom::Action action = vroom::Action::Link;
    std::optional<std::string_view> output; /* -o */
    InputLanguage language = InputLanguage::BySuffix;

    /* the options, by the group of the invocation they end in */
    vroom::COptions c;
    vroom::CxxOptions cxx;
    std::string_view c_standard, cxx_standard; /* the -std words; or empty */
    vroom::PreprocessorOptions preprocessor;
    List<vroom::MacroAction> macros;
    List<vroom::IncludeDirectory> directories;
    vroom::CodegenRequest codegen;
    vroom::DiagnosticOptions diagnostics;
    List<vroom::WarningChoice> warnings;
    vroom::ToolchainRequest toolchain;
    std::string_view triple;

    /* -M and its family */
    bool dependencies_only = false; /* -M, -MM */
    bool depfile_wanted = false;    /* -MD, -MMD */
    vroom::OutputOptions depfile;   /* all but `main` */
    List<std::string_view> depfile_targets;

    /* the link */
    vroom::LinkOptions link;
    std::optional<vroom::LinkOutput> link_kind;
    vroom::ElfLinkOptions elf;
    List<std::string_view> library_directories, run_directories;
    /* a linker's option may have its value in the next -Wl or -Xlinker */
    const Option<Reading> *linker_waiting = nullptr;
    std::string_view linker_waiting_word;

    /* a message made of `parts`; an error ends the command after its last
       word, so that all of a line's errors are seen at once */
    void report(vroom::Severity severity, std::string_view id,
                std::initializer_list<std::string_view> parts);
};

/* one word of -Wl, or -Xlinker: GNU ld's options, or an input */
void linker_word_read(Reading &reading, std::string_view word);
/* after the last word: an option that waits for its value is an error */
void linker_words_end(Reading &reading);

/* ---- what most rows do ---- */

/* the member `Field` of the group `Group` is whether the option is on */
template <auto Group, auto Field>
void toggle(Reading &reading, const Argument &argument)
{
    (reading.*Group).*Field = argument.on;
}
/* ... or whether it is off (-fomit-frame-pointer: no frame pointer) */
template <auto Group, auto Field>
void toggle_opposite(Reading &reading, const Argument &argument)
{
    (reading.*Group).*Field = !argument.on;
}
template <auto Group, auto Field, auto Value>
void set(Reading &reading, const Argument & /*argument*/)
{
    (reading.*Group).*Field = Value;
}
template <auto Field, auto Value>
void set(Reading &reading, const Argument & /*argument*/)
{
    reading.*Field = Value;
}
template <auto Group, auto Field>
void text(Reading &reading, const Argument &argument)
{
    (reading.*Group).*Field = argument.value;
}
template <auto Field> void text(Reading &reading, const Argument &argument)
{
    reading.*Field = argument.value;
}
template <auto Field> void append(Reading &reading, const Argument &argument)
{
    (reading.*Field).push_back(argument.value);
}

/* an input that is a state of the linker's input list, by its place there */
template <vroom::LinkInputKind Kind>
void link_state(Reading &reading, const Argument & /*argument*/)
{
    reading.invocation.inputs.push_back(vroom::LinkInput{.kind = Kind});
}
template <vroom::LinkInputKind On, vroom::LinkInputKind Off>
void link_state(Reading &reading, const Argument &argument)
{
    reading.invocation.inputs.push_back(
        vroom::LinkInput{.kind = argument.on ? On : Off});
}
template <vroom::LinkInputKind Kind>
void link_input(Reading &reading, const Argument &argument)
{
    reading.invocation.inputs.push_back(
        vroom::LinkInput{.kind = Kind, .text = argument.value});
}

} // namespace command::clang
#endif
