// missed: the same of a class template's partial specialization
#include "ordered-a.h"
template <typename T, typename = void> struct Known {
    static constexpr int value = 2;
};
template <typename T> struct Known<T, decltype(void(sizeof(T)))> {
    static constexpr int value = 1;
};
int called()
{
    return Known<Shape>::value;
}
