// missed: Length is not defined here, so not known to convert to int
#include "ordered-a.h"
struct Any {
    template <typename T> Any(const T &);
};
int taken(int, int);
int taken(const Any &, long);
int called(Length &l)
{
    return taken(l, 1L);
}
