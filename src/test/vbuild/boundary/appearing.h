// What it is depends on whether the build has written a file yet
#ifndef APPEARING_H
#define APPEARING_H
#if __has_include("changed-generated.h")
inline int written() { return 2; }
#else
inline int written() { return 1; }
#endif
#endif
