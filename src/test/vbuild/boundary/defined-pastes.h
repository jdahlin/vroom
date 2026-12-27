#ifndef DEFINED_PASTES_H
#define DEFINED_PASTES_H
// makes a name that a command may define as a macro, of two parts
#define DEFINED_PASTE(a, b) a##b
inline int DEFINED_PASTE(DEFINED_, PASTED)() { return 7; }
inline int calls_pasted() { return DEFINED_PASTE(DEFINED_, PASTED)(); }
#endif
