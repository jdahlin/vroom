/* [temp.dep.type]/6: a template-id before a :: in the current instantiation may
   be of a dependent base's member template (GCC's typename10.C); [impl.clang]: a
   class template's own member of its type is an error of its specializations
   alone (pr71710.C) */
// std: c++20
template <typename X> struct Holds {
    template <typename Y> struct Inner {
        typedef Y type;
        static const int size = sizeof(Y);
    };
};
template <typename A> struct Uses : Holds<A> {
    template <typename B> typename Uses::template Inner<B>::type same(B b)
    {
        return b;
    }
    int size()
    {
        return Uses::template Inner<A>::size;
    }
};
template <typename> struct Never {
    Never itself;
};

int main()
{
    Uses<char> uses;
    if (uses.same(5) != 5)
        return 1;
    return uses.size() == 1 ? 0 : 2;
}
