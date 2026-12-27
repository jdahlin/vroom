// shared: Drawn has no conversion function, defined or not
#include "leaning-derived.h"
struct Taken {
    Taken(int);
    Taken(const Drawn &);
};
int taken(const Taken &);
int no_conversion(Drawn &d)
{
    return taken(d);
}
