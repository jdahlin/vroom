#ifndef ADDED_C_H
#define ADDED_C_H
#ifdef ADDED_WIDE
typedef long added_c_int;
#else
typedef int added_c_int;
#endif
// (as libc++'s <new>; added-new.cpp has them without this file)
void *operator new(decltype(sizeof 0));
void operator delete(void *) noexcept;
void operator delete(void *, decltype(sizeof 0)) noexcept;
#endif
