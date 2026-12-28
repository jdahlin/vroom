#ifndef DEFINED_COMMON_H
#define DEFINED_COMMON_H
// asks for a macro that most of the commands define
#ifdef DEFINED_COMMON
inline int common() { return 1; }
#else
inline int common() { return 2; }
#endif
#endif
