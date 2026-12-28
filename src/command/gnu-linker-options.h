/*
 * gnu-linker-options.h: every option of GNU ld's command line.
 *
 * To add one: add its row, as in clang-options.h.  A row has a bare name; ld
 * takes each with one dash or two, which gnu-linker.cpp sees to.
 * Boundary: included by gnu-linker.cpp alone.
 */
#ifndef VCC_COMMAND_GNU_LINKER_OPTIONS_H
#define VCC_COMMAND_GNU_LINKER_OPTIONS_H

#include "gnu-linker-reading.h"
#include "option-effects.h"

namespace command::gnu_linker
{

using vroom::ElfLinkOptions;
using vroom::LinkInputKind;
using vroom::LinkOptions;
using vroom::LinkOutput;
using R = Reading;
using Row = OptionRow<Reading>;

/* an input that is a state of the input list, by its place there */
template <LinkInputKind Kind>
static void link_state(Reading &reading, const Argument & /*argument*/)
{
    reading.invocation.inputs.push_back(vroom::LinkInput{.kind = Kind});
}
template <LinkInputKind On, LinkInputKind Off>
static void link_state(Reading &reading, const Argument &argument)
{
    reading.invocation.inputs.push_back(
        vroom::LinkInput{.kind = argument.on ? On : Off});
}
template <LinkInputKind Kind>
static void link_input(Reading &reading, const Argument &argument)
{
    reading.invocation.inputs.push_back(
        vroom::LinkInput{.kind = Kind, .text = argument.value});
}

static void pie(Reading &reading, const Argument &argument)
{
    reading.kind = argument.on ? LinkOutput::PositionIndependentExecutable
                               : LinkOutput::Executable;
}

template <Question Asked>
static void ask(Reading &reading, const Argument & /*argument*/)
{
    reading.command.question = Asked;
}

static constexpr std::array emulations = {
    ValueName{"elf_x86_64", vroom::Architecture::X64},
    ValueName{"aarch64linux", vroom::Architecture::A64},
    ValueName{"aarch64elf", vroom::Architecture::A64}};

static void emulation(Reading &reading, const Argument &argument)
{
    const vroom::Architecture *value = value_find(emulations, argument.value);
    if (value)
        reading.architecture = *value;
    else
        reading.value_refuse(argument);
}

static constexpr OptionTable options(
    "-",
    std::to_array<Option<Reading>>({
        /* what the link makes */
        Row::joined_or_separate("o", text<&R::link, &LinkOptions::output>,
                                "FILE", "Write to FILE"),
        Row::equals_or_separate("output", text<&R::link, &LinkOptions::output>),
        Row::flag("shared", set<&R::kind, LinkOutput::SharedLibrary>,
                  "Make a shared library"),
        Row::flag("Bshareable", set<&R::kind, LinkOutput::SharedLibrary>),
        Row::toggle("pie", pie, "Make a position-independent executable"),
        Row::flag("r", set<&R::kind, LinkOutput::Relocatable>,
                  "Make an object of the inputs"),
        Row::flag("relocatable", set<&R::kind, LinkOutput::Relocatable>),
        Row::joined_or_separate("m", emulation, "EMULATION",
                                "The kind of file"),
        Row::flag("help", ask<Question::Help>, "Show this"),
        Row::flag("version", ask<Question::Version>, "Show the version"),
        Row::flag("v", ask<Question::Version>),

        /* states of the input list */
        Row::toggle(
            "as-needed",
            link_state<LinkInputKind::AsNeededOn, LinkInputKind::AsNeededOff>),
        Row::toggle("whole-archive",
                    link_state<LinkInputKind::WholeArchiveOn,
                               LinkInputKind::WholeArchiveOff>),
        Row::flag("start-group", link_state<LinkInputKind::GroupBegin>),
        Row::flag("(", link_state<LinkInputKind::GroupBegin>),
        Row::flag("end-group", link_state<LinkInputKind::GroupEnd>),
        Row::flag(")", link_state<LinkInputKind::GroupEnd>),
        Row::flag("static", link_state<LinkInputKind::PreferStatic>),
        Row::flag("dn", link_state<LinkInputKind::PreferStatic>),
        Row::flag("dy", link_state<LinkInputKind::PreferShared>),
        Row::flag("Bstatic", link_state<LinkInputKind::PreferStatic>),
        Row::flag("Bdynamic", link_state<LinkInputKind::PreferShared>),
        Row::joined_or_separate("l", link_input<LinkInputKind::Library>),

        Row::joined_or_separate("L", append<&R::library_directories>),
        Row::equals_or_separate("dynamic-linker",
                                text<&R::elf, &ElfLinkOptions::dynamic_linker>,
                                "FILE", "What starts the program"),
        Row::joined_or_separate("I",
                                text<&R::elf, &ElfLinkOptions::dynamic_linker>),
        Row::equals_or_separate("library-path",
                                append<&R::library_directories>),
        Row::equals_or_separate("library", link_input<LinkInputKind::Library>),
        Row::equals_or_separate("rpath", append<&R::run_directories>),
        Row::equals_or_separate("soname",
                                text<&R::elf, &ElfLinkOptions::soname>),
        Row::joined_or_separate("h", text<&R::elf, &ElfLinkOptions::soname>),
        Row::equals_or_separate("version-script",
                                text<&R::elf, &ElfLinkOptions::version_script>),
        Row::joined_or_separate("T",
                                text<&R::elf, &ElfLinkOptions::linker_script>),
        Row::equals_or_separate("script",
                                text<&R::elf, &ElfLinkOptions::linker_script>),
        Row::equals_or_separate("entry", text<&R::link, &LinkOptions::entry>),
        Row::joined_or_separate("e", text<&R::link, &LinkOptions::entry>),
        Row::toggle("gc-sections",
                    toggle<&R::link, &LinkOptions::collect_garbage>),
        Row::flag("strip-all", set<&R::link, &LinkOptions::strip, true>),
        Row::flag("s", set<&R::link, &LinkOptions::strip, true>),
        Row::toggle("export-dynamic",
                    toggle<&R::elf, &ElfLinkOptions::export_dynamic>),
        Row::flag("E", set<&R::elf, &ElfLinkOptions::export_dynamic, true>),
        Row::flag("build-id", set<&R::elf, &ElfLinkOptions::build_id, true>),
    }));

} // namespace command::gnu_linker
#endif
