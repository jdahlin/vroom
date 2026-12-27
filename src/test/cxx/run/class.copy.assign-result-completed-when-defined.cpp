/* [class.copy.assign], [temp.inst]/2: declaring a class's implicit copy
   assignment operator chooses each member's; what that returns is
   completed when the implicit one is defined, not before (Boost.Proto's
   BOOST_PROTO_EXTENDS_ASSIGN) */
template <class T> struct Result {
    typedef typename T::type type;
    int value = 3;
};
struct Valid {
    typedef int type;
};
template <class T> struct Lazy {
    int assigned = 0;
    Lazy() = default;
    Lazy(const Lazy &) = default;
    Result<T> operator=(const Lazy &)
    {
        assigned++;
        return {};
    }
};
struct Copied {
    Lazy<int> member;
};
struct Assigned {
    Lazy<Valid> member;
};
Copied copy(const Copied &from)
{
    return from;
}

int main()
{
    Copied one;
    if (copy(one).member.assigned != 0)
        return 1;
    static_assert(!__is_trivially_assignable(Assigned &, const Assigned &));
    Assigned a, b;
    a = b;
    return a.member.assigned != 1;
}
