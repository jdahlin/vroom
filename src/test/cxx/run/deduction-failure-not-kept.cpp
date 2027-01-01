/* [temp.deduct]/8: a deduction that fails may succeed when a function is
   declared, a class completed or a constexpr function defined since, with the
   same arguments */
namespace n
{
struct S {
};
} // namespace n

template <class T> auto called(T t) -> decltype(h(t))
{
    return h(t);
}
int called(...)
{
    return 0;
}

int before()
{
    return called(n::S{}) + called(n::S{});
}
namespace n
{
int h(S)
{
    return 5;
}
} // namespace n
int after()
{
    return called(n::S{});
}

struct Later;
template <class T, int = sizeof(T)> int size_of(T *)
{
    return 1;
}
int size_of(const void *)
{
    return 0;
}
int incomplete(Later *l)
{
    return size_of(l);
}
struct Later {
    int i;
};
int complete(Later *l)
{
    return size_of(l);
}

/* and one found stays what it was, the arguments' conversions asked each time */
struct FromInt {
    FromInt(int) {}
};
template <class T, class U = T *> int converted(T, FromInt)
{
    return 1;
}
int converted(int, const char *)
{
    return 2;
}

/* overloads ordered by their constraints, in either order of the call */
template <class T>
concept Small = sizeof(T) <= 4;
template <class T>
concept SmallInt = Small<T> && __is_integral(T);
template <class T> struct Holder {
    int of() requires Small<T>
    {
        return 1;
    }
    int of() requires SmallInt<T>
    {
        return 2;
    }
};

int main()
{
    Later l{1};
    if (before() != 0 || after() != 5)
        return 1;
    if (incomplete(&l) != 0 || complete(&l) != 1)
        return 2;
    if (converted(1, 1) != 1 || converted(1, "") != 2 || converted(2, 3) != 1)
        return 3;
    if (Holder<int>().of() != 2 || Holder<float>().of() != 1 ||
        Holder<short>().of() != 2)
        return 4;
}
