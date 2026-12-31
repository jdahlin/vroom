/*
 * target-triple.h: "x86_64-unknown-linux-gnu" as a vroom::Target.
 *
 * Purpose: the one reading of a triple, for every front end that is given one.
 * Boundary: names only: whether vroom can compile for the target is the
 * library's to say.
 */
#ifndef VCC_COMMAND_TARGET_TRIPLE_H
#define VCC_COMMAND_TARGET_TRIPLE_H

#include <string_view>

#include "vroom/options.h"

namespace command
{

/* sets the architecture, system and ABI; false: not a target we know */
[[nodiscard]] bool target_triple_parse(std::string_view triple,
                                       vroom::Target &target);

/* The release a triple names behind its system: "13.2" of macos13.2, "22" of
   darwin22, whose number is the kernel's */
struct SystemRelease {
    std::string_view version; /* empty: none, or no number */
    bool is_kernel = false;
};
SystemRelease target_triple_macos_release(std::string_view triple);

} // namespace command
#endif
