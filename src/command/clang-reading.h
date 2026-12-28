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
#include "text.h"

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

using R = Reading;
using Row = OptionRow<Reading>;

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

/* ---- rows whose value is checked ---- */

inline void value_refuse(Reading &reading, const Argument &argument)
{
    reading.report(
        vroom::Severity::Error, "err_drv_invalid_value",
        {"invalid value '", argument.value, "' in '", argument.word, "'"});
}

/* the value is a number */
template <auto Group, auto Field>
void number(Reading &reading, const Argument &argument)
{
    if (!number_parse(argument.value, (reading.*Group).*Field))
        value_refuse(reading, argument);
}

/* the value is one of `Names` */
template <auto Group, auto Field, const auto &Names>
void choice(Reading &reading, const Argument &argument)
{
    const auto *value = value_find(Names, argument.value);
    if (!value) {
        value_refuse(reading, argument);
        return;
    }
    (reading.*Group).*Field = *value;
}

/* the row of an option whose value is one of `Names` */
template <auto Group, auto Field, const auto &Names>
consteval Option<Reading> one_of(std::string_view name,
                                 std::string_view value = {},
                                 std::string_view help = {})
{
    return {.name = name,
            .form = Form::Equals,
            .apply = choice<Group, Field, Names>,
            .value = value,
            .help = help,
            .choices = {.names = names_of<Names>.data(),
                        .count = names_of<Names>.size()}};
}

/* of several, the one that stops first holds (clang) */
template <vroom::Action Stop>
void stop_after(Reading &reading, const Argument & /*argument*/)
{
    reading.action = std::min(reading.action, Stop);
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
