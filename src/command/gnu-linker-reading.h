/*
 * gnu-linker-reading.h: the state of reading GNU ld's words.
 *
 * Purpose: the border to clang's front end, which has one of these inside its
 * own state and passes linker words over as it meets them.  Inputs go to the
 * invocation both write to, so a library behind -Wl, stands where it stood
 * between clang's sources; everything else is kept here until finish().
 * Boundary: knows nothing of who gives it words.
 */
#ifndef VCC_COMMAND_GNU_LINKER_READING_H
#define VCC_COMMAND_GNU_LINKER_READING_H

#include <optional>
#include <string_view>

#include "command-reading.h"
#include "vroom/link.h"

namespace command::gnu_linker
{

struct Reading : CommandReading {
    using CommandReading::CommandReading;

    vroom::LinkOptions link;
    vroom::ElfLinkOptions elf;
    std::optional<vroom::LinkOutput> kind;           /* empty: not said */
    std::optional<vroom::Architecture> architecture; /* -m */
    List<std::string_view> library_directories, run_directories;
    List<std::string_view> version_scripts, dynamic_lists, dynamic_symbols;
    List<std::string_view> required_symbols;
    /* --help or --version: the answer when there is nothing to link */
    std::optional<Question> asked;

    /* an option whose value is the next word, whoever gives that: ld sees one
       line, and -Wl,-rpath -Wl,DIR is a way to write it */
    const Option<Reading> *waiting = nullptr;
    std::string_view waiting_word;
};

/* one word of the linker's command line: an option, its value or an input */
void word_read(Reading &reading, std::string_view word);
/* after the last word, with the target known: makes invocation.link */
void finish(Reading &reading, const vroom::Target &target);

} // namespace command::gnu_linker
#endif
