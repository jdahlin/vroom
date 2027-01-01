/*
 * program.h: one command of clang's or clang++'s, carried out.
 *
 * Purpose: all of v++ but the process: what main() does with its own words, and
 * vtest with those of a test, on streams and in a directory of their choice.
 * Boundary: nothing here knows an option, a path of a toolchain or a target.
 * What a command means is command/clang's, what it does is vroom/'s.
 * Threads: any number at a time.
 */
#ifndef VCC_BIN_VXX_PROGRAM_H
#define VCC_BIN_VXX_PROGRAM_H

#include "../driver/output.h"
#include "command/command.h"
#include "vroom/session.h"

namespace vxx
{

/* what a command is run by */
struct Runner {
    driver::Streams streams;
    /* a session for many commands; null: one that ends with this command */
    vroom::Session *shared = nullptr;
    /* nothing of this process comes after the command: what its files took is
       given back as soon as they are read */
    bool process_ends = false;
    /* where the command's one compile stops, in a session of its own */
    vroom::HeaderBoundary *boundary = nullptr;
    /* begins the process again without an image of the library
       (vroom/header-image.h); null: no command of it has one */
    void (*again)(void *context, std::string_view why) = nullptr;
    void *again_context = nullptr;
};

/* `line`'s words may name response files.  Returns clang's exit status */
[[nodiscard]] int program_run(const command::CommandLine &line,
                              const Runner &runner);

} // namespace vxx
#endif
