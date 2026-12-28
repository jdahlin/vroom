// no guard: what it gives is what its includer asks for, its own mark in a
// file of its own (clang's <stddef.h>)
#ifndef ADDED_GUARD_MARK_H
#define ADDED_GUARD_FIRST
#endif
#include "added-guard-mark.h"
#ifdef ADDED_GUARD_FIRST
struct GuardFirst {
    int value = 4;
};
#undef ADDED_GUARD_FIRST
#endif
