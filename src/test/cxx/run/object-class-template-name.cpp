/* [basic.lookup.classref]/4: a template's name after . or -> is looked up in
   the class of the object, where it is the injected-class-name */
// std: c++20
template <class T> struct Templ {
    virtual int f()
    {
        return 3;
    }
    virtual ~Templ()
    {
    }
    template <class U> int operator+(U) const
    {
        return 4;
    }
};
int f(Templ<int> *t)
{
    return t->Templ::f();
}
void g(Templ<int> *t)
{
    t->Templ::~Templ();
}
template <class T> int h(Templ<T> a, T x)
{
    return a.Templ::template operator+ <T>(x);
}
int main()
{
    Templ<int> t;
    return f(&t) + h(t, 1) - 7;
}
