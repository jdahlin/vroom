#ifndef LEANING_ASKS_H
#define LEANING_ASKS_H
struct Base;
template <typename T, int = sizeof(T)> constexpr int known(int)
{
    return 1;
}
template <typename T> constexpr int known(long)
{
    return 2;
}
constexpr int base_known = known<Base>(0);
#endif
