// shared: its < after limit_of is the operator, whatever another file has as a template of that name
template <class T> struct Bounded {
    static constexpr int limit_of = sizeof(T);
};
template <bool> struct Chosen {
    int of = 1;
};
template <> struct Chosen<false> {
    long of = 2;
};
template <class T> int size_of_chosen()
{
    return sizeof(Chosen<Bounded<T>::limit_of < 4>);
}
int member_value()
{
    return size_of_chosen<char>() * 100 + size_of_chosen<long>();
}
