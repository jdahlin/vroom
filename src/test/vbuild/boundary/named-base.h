#ifndef NAMED_BASE_H
#define NAMED_BASE_H
namespace m
{
inline int g(int)
{
    return 1;
}
inline int single(int)
{
    return 3;
}
} // namespace m
template <class T> int g(T)
{
    return 2;
}
inline int single(long)
{
    return 4;
}
template <int (*F)(int)> int through()
{
    return F(1);
}
#endif
