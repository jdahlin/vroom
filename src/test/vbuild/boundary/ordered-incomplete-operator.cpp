// missed: Sum is not defined here, so not known to have an operator+
#include "ordered-a.h"
struct Any {
    template <typename T> Any(const T &);
};
int operator+(const Any &, long);
int called(Sum &s)
{
    return s + 1;
}
