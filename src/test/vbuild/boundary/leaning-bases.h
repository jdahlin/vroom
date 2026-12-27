#ifndef LEANING_BASES_H
#define LEANING_BASES_H
#include "leaning-derived.h"
struct Drawn : other::Root {
};
struct Turns {
    operator long() const;
};
struct Turned : Turns {
};
struct Crate : Boxed<int> {
};
#endif
