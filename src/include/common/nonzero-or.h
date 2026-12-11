#ifndef VCC_COMMON_NONZERO_OR_H
#define VCC_COMMON_NONZERO_OR_H
/* GNU's `a ?: b`: a if it is not zero, else b (a is evaluated once). */
namespace common
{

template <class T> constexpr T nonzero_or(T value, T otherwise)
{
    if (value)
        return value;
    return otherwise;
}

} // namespace common
#endif
