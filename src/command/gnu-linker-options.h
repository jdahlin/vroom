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
    reading.question = Asked;
}

static constexpr std::array emulations = {
    ValueName{"elf_x86_64", vroom::Architecture::X64},
    ValueName{"aarch64linux", vroom::Architecture::A64},
    ValueName{"aarch64elf", vroom::Architecture::A64},
    ValueName{"aarch64_elf64_le_vec", vroom::Architecture::A64}};

static void emulation(Reading &reading, const Argument &argument)
{
    const vroom::Architecture *value = value_find(emulations, argument.value);
    if (value)
        reading.architecture = *value;
    else
        reading.value_refuse(argument);
}

/* --strip-all: neither debug information nor symbols */
static void strip_all(Reading &reading, const Argument & /*argument*/)
{
    reading.link().stripped = vroom::Stripped::AllSymbols;
}

/* -S after -s takes nothing back */
static void strip_debug(Reading &reading, const Argument & /*argument*/)
{
    if (reading.link().stripped == vroom::Stripped::Nothing)
        reading.link().stripped = vroom::Stripped::DebugInfo;
}

static void build_id(Reading &reading, const Argument &argument)
{
    std::string_view how = argument.value;
    if (how.empty())
        how = "fast";
    else if (how == "none")
        how = {};
    reading.elf.build_id = how;
}

static void threads(Reading &reading, const Argument &argument)
{
    if (!number_parse(argument.value, reading.command.threads))
        reading.value_refuse(argument);
}

/* -b, --format: what the files behind it are */
static constexpr std::array input_formats = {
    ValueName{"binary", LinkInputKind::DataOn},
    ValueName{"elf", LinkInputKind::DataOff},
    ValueName{"default", LinkInputKind::DataOff}};

static void input_format(Reading &reading, const Argument &argument)
{
    const LinkInputKind *kind = value_find(input_formats, argument.value);
    if (kind)
        reading.invocation.inputs.push_back(vroom::LinkInput{.kind = *kind});
    else
        reading.value_refuse(argument);
}

static constexpr std::array subsystems = {ValueName{"console", true},
                                          ValueName{"windows", false}};

static constexpr std::array hash_styles = {
    ValueName{"both", vroom::SymbolHash::Both},
    ValueName{"gnu", vroom::SymbolHash::Gnu},
    ValueName{"sysv", vroom::SymbolHash::Sysv}};

static constexpr std::array orphan_handlings = {
    ValueName{"place", vroom::OrphanSections::Place},
    ValueName{"warn", vroom::OrphanSections::Warn},
    ValueName{"error", vroom::OrphanSections::Refuse}};

/* ---- -z ---- */

/* a keyword that says yes or no to one choice */
struct Keyword {
    std::string_view name;
    bool ElfLinkOptions::*field;
    bool value;

    constexpr Keyword(std::string_view spelled, bool ElfLinkOptions::*member,
                      bool meant)
        : name(spelled), field(member), value(meant)
    {
    }
};
static constexpr std::array keywords = {
    Keyword{"defs", &ElfLinkOptions::undefined_refused, true},
    Keyword{"undefs", &ElfLinkOptions::undefined_refused, false},
    Keyword{"relro", &ElfLinkOptions::relocated_read_only, true},
    Keyword{"norelro", &ElfLinkOptions::relocated_read_only, false},
    Keyword{"now", &ElfLinkOptions::bound_at_start, true},
    Keyword{"lazy", &ElfLinkOptions::bound_at_start, false},
    Keyword{"nodelete", &ElfLinkOptions::never_unloaded, true},
    Keyword{"notext", &ElfLinkOptions::text_relocations, true},
    Keyword{"text", &ElfLinkOptions::text_relocations, false},
    Keyword{"execstack", &ElfLinkOptions::executable_stack, true},
    Keyword{"noexecstack", &ElfLinkOptions::executable_stack, false}};

static void keyword(Reading &reading, const Argument &argument)
{
    constexpr std::string_view page_size = "max-page-size=";
    constexpr std::string_view stack_size = "stack-size="; /* WebAssembly's */
    for (const Keyword &one : keywords) {
        if (one.name != argument.value)
            continue;
        reading.elf.*one.field = one.value;
        return;
    }
    if (argument.value.starts_with(page_size)) {
        if (!address_parse(text_after(argument.value, page_size.size()),
                           reading.elf.page_size))
            reading.value_refuse(argument);
        return;
    }
    if (argument.value.starts_with(stack_size)) {
        if (!address_parse(text_after(argument.value, stack_size.size()),
                           reading.wasm.stack_size))
            reading.value_refuse(argument);
        return;
    }
    /* (as lld: there are many, most of one system) */
    reading.report(vroom::Severity::Warning, "warn_ld_unknown_keyword",
                   {"ignoring -z ", argument.value});
}

/* GNU ld's names a symbol to look for; ld64's says what is done about those that
   nothing defines */
static void undefined(Reading &reading, const Argument &argument)
{
    if (argument.value == "dynamic_lookup")
        reading.mach.undefined_is_dynamic = true;
    else if (argument.value != "error")
        reading.required_symbols.push_back(argument.value);
}

static void export_dynamic(Reading &reading, const Argument &argument)
{
    reading.elf.export_dynamic = argument.on;
    reading.wasm.dynamic_exported = argument.on;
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
        Row::equals_or_separate("format", input_format, "FORMAT",
                                "What the files behind are: elf or binary"),
        Row::equals_or_separate("b", input_format),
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
        Row::equals_or_separate("version-script", append<&R::version_scripts>),
        Row::joined_or_separate("T",
                                text<&R::elf, &ElfLinkOptions::linker_script>),
        Row::equals_or_separate("script",
                                text<&R::elf, &ElfLinkOptions::linker_script>),
        Row::equals_or_separate("entry", text<&R::link, &LinkOptions::entry>),
        Row::joined_or_separate("e", text<&R::link, &LinkOptions::entry>),
        Row::toggle("gc-sections",
                    toggle<&R::link, &LinkOptions::collect_garbage>),
        Row::flag("strip-all", strip_all),
        Row::flag("s", strip_all),
        Row::toggle("export-dynamic", export_dynamic),
        Row::flag("E", export_dynamic),
        Row::equals_or_alone("build-id", build_id, "HOW",
                             "Give the file an id: fast, sha1, 0x..., none"),

        /* symbols */
        Row::equals_or_separate("undefined", undefined, "NAME",
                                "Look for NAME in the archives"),
        Row::joined_or_separate("u", append<&R::required_symbols>),
        Row::flag("strip-debug", strip_debug, "No debug information"),
        Row::flag("S", strip_debug),
        Row::flag("discard-locals", set<&R::link, &LinkOptions::local_symbols,
                                        vroom::LocalSymbols::Named>),
        Row::flag("X", set<&R::link, &LinkOptions::local_symbols,
                           vroom::LocalSymbols::Named>),
        Row::flag("discard-all", set<&R::link, &LinkOptions::local_symbols,
                                     vroom::LocalSymbols::None>),
        Row::flag("x", set<&R::link, &LinkOptions::local_symbols,
                           vroom::LocalSymbols::None>),
        Row::flag("Bsymbolic", set<&R::elf, &ElfLinkOptions::symbolic,
                                   vroom::SymbolicBinding::All>),
        Row::flag("Bsymbolic-functions",
                  set<&R::elf, &ElfLinkOptions::symbolic,
                      vroom::SymbolicBinding::Functions>),
        Row::flag("Bno-symbolic", set<&R::elf, &ElfLinkOptions::symbolic,
                                      vroom::SymbolicBinding::None>),
        Row::equals_or_separate("dynamic-list", append<&R::dynamic_lists>),
        Row::equals_or_separate("export-dynamic-symbol-list",
                                append<&R::dynamic_lists>),
        Row::equals_or_separate("export-dynamic-symbol",
                                append<&R::dynamic_symbols>),
        Row::equals_or_separate("wrap", append<&R::wrapped_symbols>, "NAME",
                                "Call __wrap_NAME for NAME"),
        Row::equals_or_separate("exclude-libs", append<&R::excluded_archives>,
                                "NAMES",
                                "Do not export these archives' symbols"),
        Row::flag("vroom-stubs", set<&R::elf, &ElfLinkOptions::stubs, true>,
                  "Define what is undefined as a stub, and list the stubs"),
        Row::flag("no-undefined",
                  set<&R::elf, &ElfLinkOptions::undefined_refused, true>,
                  "A shared library has no undefined symbol"),
        one_of<&R::elf, &ElfLinkOptions::hash, hash_styles>("hash-style")
            .or_separate(),

        /* the file's layout and what is in it */
        Row::joined_or_separate("z", keyword, "KEYWORD",
                                "defs, now, relro, max-page-size=N, ..."),
        Row::flag("no-dynamic-linker",
                  set<&R::elf, &ElfLinkOptions::interpreted, false>),
        Row::toggle("eh-frame-hdr",
                    toggle<&R::elf, &ElfLinkOptions::eh_frame_header>),
        Row::flag("enable-new-dtags",
                  set<&R::elf, &ElfLinkOptions::run_path_is_old, false>),
        Row::flag("disable-new-dtags",
                  set<&R::elf, &ElfLinkOptions::run_path_is_old, true>),
        Row::toggle(
            "apply-dynamic-relocs",
            toggle<&R::elf, &ElfLinkOptions::dynamic_relocations_applied>),
        Row::flag(
            "pic-veneer",
            set<&R::elf, &ElfLinkOptions::position_independent_veneers, true>),
        Row::flag("nmagic",
                  set<&R::elf, &ElfLinkOptions::pages_unaligned, true>),
        Row::flag("n", set<&R::elf, &ElfLinkOptions::pages_unaligned, true>),
        one_of<&R::elf, &ElfLinkOptions::orphan_sections, orphan_handlings>(
            "orphan-handling", "HOW", "Sections the script does not name")
            .or_separate(),
        Row::equals_or_separate("vroom-comment",
                                text<&R::elf, &ElfLinkOptions::comment>),
        Row::toggle("relax", toggle<&R::link, &LinkOptions::relaxes>),
        Row::flag("i", set<&R::kind, LinkOutput::Relocatable>),
        Row::flag("emit-relocs",
                  set<&R::elf, &ElfLinkOptions::relocations_kept, true>,
                  "Keep the inputs' relocations"),
        Row::flag("q", set<&R::elf, &ElfLinkOptions::relocations_kept, true>),

        /* the run itself */
        Row::equals_or_separate("sysroot",
                                text<&R::link, &LinkOptions::sysroot>),
        Row::toggle("print-gc-sections",
                    toggle<&R::link, &LinkOptions::garbage_listed>),
        Row::equals_or_separate("Map", text<&R::link, &LinkOptions::map>,
                                "FILE", "Write what went where to FILE"),
        Row::equals_or_separate("error-limit",
                                number<&R::link, &LinkOptions::error_limit>),
        Row::equals_or_separate("threads", threads, "N", "Use N threads"),
        Row::equals_or_separate(
            "subsystem",
            choice<&R::pe, &vroom::PeLinkOptions::console, subsystems>, "NAME",
            "Windows: console, or windows for a program without one"),
        Row::toggle("fatal-warnings",
                    toggle<&R::link, &LinkOptions::warnings_are_errors>),
        Row::flag("noinhibit-exec",
                  set<&R::link, &LinkOptions::written_despite_errors, true>),
        Row::flag("V", ask<Question::Version>),

        /* what is so anyway, or changes only the size or the time */
        Row::joined("O", nullptr),
        Row::equals("icf", nullptr),
        Row::flag("EL", nullptr),
        Row::toggle("undefined-version", nullptr),
        Row::toggle("allow-shlib-undefined", nullptr),
        Row::toggle("call-graph-profile-sort", nullptr),
        Row::equals_or_alone("color-diagnostics", nullptr).or_off(),
        Row::equals_or_separate("rpath-link", nullptr),
        Row::flag("call_shared", link_state<LinkInputKind::PreferShared>),
        Row::flag("non_shared", link_state<LinkInputKind::PreferStatic>),
    }));

} // namespace command::gnu_linker
#endif
