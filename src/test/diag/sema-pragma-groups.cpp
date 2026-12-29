/* diag-vxx-flags: -std=c++20  -Wall */
/* sema: a #pragma diagnostic of a group turns on or off the groups under it,
   at any depth (-Wmost has -Wunused, which has -Wunused-variable), and none
   beside or above it; the latest that reaches a diagnostic's group decides.
   The longest name clang has (64 characters) is a group too */
#pragma clang diagnostic ignored                                               \
    "-Wimplicit-overflow-behavior-conversion-function-boundary-pedantic"
void given() { int warned1; }
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmost"
void two_levels() { int quiet; }
#pragma GCC diagnostic warning "-Wunused-variable"
void itself() { int warned2; }
#pragma GCC diagnostic ignored "-Wunused"
void one_level() { int quiet; }
#pragma GCC diagnostic pop
#pragma GCC diagnostic ignored "-Wunused-value"
void beside() { int warned3; }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
void every() { int quiet; }
#pragma clang diagnostic error "-Wall"
void three_levels() { int error; }
#pragma clang diagnostic pop
#pragma clang diagnostic ignored "-Wsuch-group"
void popped() { int warned4; }
