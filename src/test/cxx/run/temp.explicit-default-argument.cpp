/* [temp.explicit]: a default argument written in an explicit instantiation is
   accepted, as in clang and GCC (ada's parse<url>), and adds nothing: a call
   uses the template's own ([temp.expl.spec]/21 is about explicit
   specializations only) */
struct url {
    int port;
};
template <class T> int parse(int input, const T *base = nullptr);
template <class T> int parse(int input, const T *base)
{
    return base ? base->port : input;
}
template int parse<url>(int input, const url *base = nullptr);

template <class T> int second(T a, int b = 4)
{
    return a + b;
}
template int second<int>(int a, int b = 5);

template <class T> struct holder {
    int member(int a = sizeof(T));
};
template <class T> int holder<T>::member(int a)
{
    return a;
}
template int holder<short>::member(int a = 7);

int main()
{
    url u = {8080};
    return (parse<url>(3) - 3) + (parse(3, &u) - 8080) + (second(1) - 5) +
           (holder<short>().member() - 2);
}
