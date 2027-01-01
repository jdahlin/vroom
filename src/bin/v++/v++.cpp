/*
 * v++.cpp: vcc and v++, the drop-ins for clang and clang++.
 *
 * Purpose: one command, begun and ended by this process (program.h).  Its name
 * says which of the two it is: with "++" in it a C source is C++.
 * Boundary: the process alone: its stack, its words, its streams.
 *
 *   v++ --batch JOBS [-j N] [-C DIR] [--cmp] [--batch-err]
 *       for tests of what compiles share: many commands in this one (batch.h)
 */
#include <array>
#include <stdio.h>
#include <string_view>
#ifdef __linux__
#include <unistd.h>
#endif

#include "batch.h"
#include "common/allocator.h"
#include "common/fail.h"
#include "common/vector.h"
#include "port/resources.h"
#include "../driver/process-line.h"
#include "program.h"

namespace vxx
{

/* the command begun again, without an image of the library: what it was given
   and the option that says so */
struct Command {
    int count;
    char **arguments;
};
[[noreturn]] static void command_again(void *context, std::string_view why)
{
#ifdef __linux__
    const Command &command = *static_cast<const Command *>(context);
    common::Owned<common::vector<char *>> words;
    bool is_told = false;
    for (int i = 0; i < command.count; i++) {
        words.push_back(command.arguments[i]);
        is_told =
            is_told || std::string_view(words.back()) == "-fstd-image-told";
    }
    std::array<char, 16> without = std::to_array("-fno-std-image\0");
    words.push_back(without.data());
    words.push_back(nullptr);
    if (is_told) {
        (void)fprintf(stderr, "image: not used: %.*s\n",
                      static_cast<int>(why.size()), why.data());
    }
    execv("/proc/self/exe", words.data());
#endif
    common::job_fail_errno("cannot begin again");
}

} // namespace vxx

int main(int count, char **arguments)
{
    /* (a deep expression nests as deep in the compiler) */
    port::stack_limit_raise(16u << 20);
    port::standard_streams_reserve();
    driver::ProcessLine process;
    driver::process_line_read(count, arguments, process);
    if (process.words.size() > 2 && process.words[1] == "--batch")
        return vxx::batch_run(process.line);
    vxx::Command command = {.count = count, .arguments = arguments};
    return vxx::program_run(process.line, {.process_ends = true,
                                           .again = vxx::command_again,
                                           .again_context = &command});
}
