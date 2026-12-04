/* [temp.mem.func]: a member function of a class template defined outside
   its class, its body using _BitInt ([ext.clang]), not used: the names of
   its return type stay what they were for the next template (libc++'s
   bitset<N>::count). */
typedef unsigned long size_type;

template <size_type N> struct B {
    size_type count() const;
};

template <size_type N>
size_type B<N>::count() const
{
    return N + static_cast<unsigned _BitInt(8)>(0);
}

template <size_type N> size_type g()
{
    size_type h = N;
    return h;
}

size_type v = g<4>();
int main()
{
    if (v != 4)
        return 1;
    return 0;
}
