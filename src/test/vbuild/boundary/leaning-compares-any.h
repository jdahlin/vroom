#ifndef LEANING_COMPARES_ANY_H
#define LEANING_COMPARES_ANY_H
namespace converts
{
struct Everything {
    template <typename T> operator T() const
    {
        return T();
    }
};
struct Old {
    int value;
};
inline int operator-(Old, Old)
{
    return 1;
}
template <typename T> int between(const T &a, const T &b)
{
    return a - b;
}
inline int kept(Everything a, Everything b)
{
    return between(a, b);
}
} // namespace converts
#endif
