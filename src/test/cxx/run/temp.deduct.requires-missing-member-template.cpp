/* [expr.prim.req]/5, [temp.deduct]/8: a member template-id of a class with
   no member of the name makes the requirement unsatisfied */
struct plain {};
struct sized {
    template <class T> static int start()
    {
        return 4;
    }
};
template <class T> constexpr bool has = requires { &T::template start<T>; };
static_assert(!has<plain>);
static_assert(has<sized>);

template <class T> int pick()
{
    if constexpr (requires { &T::template start<T>; })
        return T::template start<T>();
    else
        return 1;
}

int main()
{
    return pick<plain>() != 1 || pick<sized>() != 4;
}
