//% flags -Wall
__attribute__((noreturn)) void ends(void) { __builtin_abort(); }
int value(void) { __builtin_abort(); }
__attribute__((noreturn)) void returns(void) { __builtin_strlen(""); }
