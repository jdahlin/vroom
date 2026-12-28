#ifndef DEFINED_ASKS_H
#define DEFINED_ASKS_H
// asks whether a macro is defined, and its value
struct Asks {
#if DEFINED_ASKED > 1
    long value;
#else
    int value;
#endif
};
#endif
