// asks what comes after itself on the search path
#ifndef WITHIN_NEXT_H
#define WITHIN_NEXT_H
#if __has_include_next(<within-next.h>)
#define WITHIN_NEXT 1
#else
#define WITHIN_NEXT 0
#endif
inline int next()
{
    return WITHIN_NEXT;
}
#endif
