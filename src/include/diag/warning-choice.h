/*
 * warning-choice.h: which warnings a command asks for.
 *
 * Purpose: one form of -W's options for every reader of them: the diagnostic
 * engine, the front ends and the library (vroom/options.h).
 * Boundary: what was asked, in order; what follows from it for one diagnostic
 * is the engine's (diag.h) and the C++ front end's to say.
 * Lifetime: plain values; a group's name belongs to who made the choice.
 */
#ifndef VCC_DIAG_WARNING_CHOICE_H
#define VCC_DIAG_WARNING_CHOICE_H

#include <stdint.h>
#include <string_view>

namespace diag
{

enum class WarningState : uint8_t { Off, On, Error, NotError };

/* One step of the choice of warnings.  An empty group is every warning.  Error
   turns a group on as well; NotError leaves it as on or off as it was */
struct WarningChoice {
    std::string_view group; /* clang's name: "unused-variable", "all" */
    WarningState state = WarningState::On;
};

/* -WGROUP, -Wno-GROUP, -W[no-]error[=GROUP] in `choice`, whose group is a part
   of `word`; false: it is none of them */
bool warning_choice_read(const char *word, WarningChoice &choice);

} // namespace diag
#endif
