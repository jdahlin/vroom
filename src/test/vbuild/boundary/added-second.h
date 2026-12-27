#ifndef ADDED_SECOND_H
#define ADDED_SECOND_H
#include "added-each.h"
typedef int added_twice;
#ifndef added_id_defined
typedef int added_id;
#define added_id_defined
#endif
inline int second_part()
{
    return added_part + 1;
}
#endif
