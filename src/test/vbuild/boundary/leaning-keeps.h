#ifndef LEANING_KEEPS_H
#define LEANING_KEEPS_H
#include "leaning-late.h"
struct Late {
    int held;
};
constexpr bool kept_sized = Sized<Late>;
constexpr int kept_size = Size<Late>::known;
struct Converted {
    template <typename T, int = Size<T>::known> Converted(T *);
};
int pick(Converted);
#endif
