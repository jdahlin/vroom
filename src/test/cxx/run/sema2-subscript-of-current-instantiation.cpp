/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.expr]/3, [dcl.spec.auto]/12: in a member of the current
   instantiation a subscript of *this waits for an operator[] of a deduced
   return type, a template's too; [temp.dep]/1: member templates of one
   parameter list are told apart at instantiation */
template <class T> struct Deduced {
    template <class U> auto operator[](U u)
    {
        return T(u + 1);
    }
    int read()
    {
        auto x = (*this)[1];
        return x;
    }
};

template <class T> struct Heads {
    template <class U = T>
        requires(sizeof(U) == 1)
    int size(U)
    {
        return 10;
    }
    template <class U = T>
        requires(sizeof(U) != 1)
    int size(U)
    {
        return 20;
    }
    int read()
    {
        return size(T());
    }
};

int main()
{
    Deduced<int> d;
    Heads<int> h;
    Heads<char> c;
    return d.read() + h.read() + c.read() - 2 - 20 - 10;
}
