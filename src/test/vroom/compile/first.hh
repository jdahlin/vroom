/* precompiled by the test, with -DBEFORE and -DGONE */
#pragma once
#ifndef BEFORE
#error the macros of the command come first
#endif
#define FROM_FIRST 1
#undef GONE
template <class T> struct Box {
    T value;
};
