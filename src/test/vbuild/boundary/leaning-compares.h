#ifndef LEANING_COMPARES_H
#define LEANING_COMPARES_H
namespace compares
{
struct Key {
    int value;
};
struct Any {
    template <typename T> Any(const T &)
    {
    }
};
inline int operator-(Any, Any)
{
    return 1;
}
template <typename T> int between(const T &a, const T &b)
{
    return a - b;
}
inline int kept(Key a, Key b)
{
    return between(a, b);
}
} // namespace compares
#endif
