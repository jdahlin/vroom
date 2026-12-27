#ifndef LEANING_FINDS_H
#define LEANING_FINDS_H
namespace finds
{
struct Key {
    int value;
};
struct Any {
    template <typename T> Any(const T &)
    {
    }
};
inline int number(Any)
{
    return 1;
}
template <typename T> int number_of(const T &key)
{
    return number(key);
}
} // namespace finds
#endif
