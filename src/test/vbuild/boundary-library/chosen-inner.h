#ifndef CHOSEN_INNER_H
#define CHOSEN_INNER_H
#ifndef CHOSEN_OUTER
#error "not by itself"
#endif
inline int inner()
{
    return 7;
}
#endif
