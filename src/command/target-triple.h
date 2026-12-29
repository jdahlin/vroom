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

} // namespace command
#endif
