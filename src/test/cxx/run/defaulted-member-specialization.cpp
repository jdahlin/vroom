/* [dcl.fct.def.default]/5: a special member function of a class template
   defaulted for one specialization */
// std: c++20
int ran;
template <class T> struct C {
    int n = 7;
    C()
    {
        ran++;
    }
    C(const C &)
    {
        ran++;
    }
    ~C()
    {
        ran++;
    }
};
template <> C<int>::C() = default;
template <> C<int>::C(const C &) = default;
template <> C<int>::~C() = default;
int main()
{
    {
        C<int> c;
        C<int> d = c;
        if (ran || d.n != 7)
            return 1;
    }
    {
        C<char> c;
    }
    return ran != 2;
}
