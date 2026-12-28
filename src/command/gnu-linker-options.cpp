/*
 * gnu-linker-options.cpp: GNU ld's options, as clang and gcc pass them on
 * behind -Wl, and -Xlinker.
 *
 * GNU ld takes every long option with one dash or two, so linker_word_read drops
 * the second.
 */
#include "clang-reading.h"
#include "text.h"

namespace command::clang
{

using vroom::ElfLinkOptions;
using vroom::LinkInputKind;
using vroom::LinkOptions;

static constexpr OptionTable options(
    "-",
    std::to_array<Option<Reading>>({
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
        Row::flag("Bstatic", link_state<LinkInputKind::PreferStatic>),
        Row::flag("Bdynamic", link_state<LinkInputKind::PreferShared>),
        Row::joined_or_separate("l", link_input<LinkInputKind::Library>),

        Row::joined_or_separate("L", append<&R::library_directories>),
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

void linker_word_read(Reading &reading, std::string_view word)
{
    if (reading.linker_waiting) {
        reading.linker_waiting->apply(
            reading, {.word = reading.linker_waiting_word, .value = word});
        reading.linker_waiting = nullptr;
        return;
    }
    if (!word.starts_with('-')) {
        reading.invocation.inputs.push_back(
            vroom::LinkInput{.kind = LinkInputKind::File, .text = word});
        return;
    }
    const std::string_view one_dash =
        word.starts_with("--") ? text_after(word, 1) : word;
    const OptionMatch<Reading> match = options.match(one_dash);
    if (!match.option) {
        reading.report(vroom::Severity::Error, "err_drv_unknown_argument",
                       {"unknown linker argument: '", word, "'"});
    } else if (match.value == ValuePlace::NextWord) {
        reading.linker_waiting = match.option;
        reading.linker_waiting_word = word;
    } else {
        match.option->apply(reading, match.argument);
    }
}

void linker_words_end(Reading &reading)
{
    if (reading.linker_waiting)
        reading.report(vroom::Severity::Error, "err_drv_missing_argument",
                       {"argument to linker option '",
                        reading.linker_waiting_word, "' is missing"});
}

} // namespace command::clang
