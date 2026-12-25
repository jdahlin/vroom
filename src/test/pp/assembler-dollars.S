/* read by two tests (src/tests.cmake): '$' a token of its own, and with -fdollars-in-identifiers a part of names */
#define M(name, x) [$name$x] [a$name] [$$name] [$name##$x] [$1$x]
#define FOUR 4
M(p, q) $FOUR$FOUR a$FOUR
/* (-std=gnu23 reads the text again for a digit separator) 1'000 */
