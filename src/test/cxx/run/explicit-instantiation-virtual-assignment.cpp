/* [basic.def.odr]/8, [dcl.fct.def.default]/5: a defaulted virtual assignment
   operator only the virtual table names, implicit or not, of an explicitly
   instantiated class too */
int calls;
struct M {
    M &operator=(const M &)
    {
        calls++;
        return *this;
    }
};
struct D;
struct B {
    virtual D &operator=(const D &) = 0;
};
struct D : B {
    M m;
    virtual D &operator=(const D &) = default;
    virtual void key();
};
void D::key() {}

template <class T> struct TD;
template <class T> struct TB {
    virtual TD<T> &operator=(const TD<T> &) = 0;
};
template <class T> struct TD : TB<T> {
    M m;
    virtual void f() {}
};
template struct TD<int>;

int main()
{
    D a, b;
    B &to = a;
    to = b;
    TD<int> c, d;
    TB<int> &other = c;
    other = d;
    return calls != 2;
}
