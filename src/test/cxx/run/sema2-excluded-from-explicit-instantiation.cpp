/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes] exclude_from_explicit_instantiation, sema2: functions,
   static data members, member classes, and attributes of definitions outside
   the class: ill-formed for int, instantiated by no use here. */
#define EX __attribute__((exclude_from_explicit_instantiation))
template <class T> struct A {
    EX void f()
    {
        typename T::fail x;
    }
    EX static int d;
    void kept()
    {
    }
    struct EX N {
        void g()
        {
            typename T::fail x;
        }
    };
    struct M {
        void g()
        {
        }
        EX void h()
        {
            typename T::fail x;
        }
    };
    EX int used()
    {
        return 1;
    }
    virtual EX int virt()
    {
        return 2;
    }
    EX void outside();
    void outside2();
};
template <class T> int A<T>::d = T::fail;
template <class T> void A<T>::outside()
{
    typename T::fail x;
}
template <class T> EX void A<T>::outside2()
{
    typename T::fail x;
}
extern template struct A<long>;
/* ([temp.explicit]/11: excluded, so instantiated here) */
int use(A<long> &a)
{
    return a.used();
}
template struct A<int>;
int use2(A<int> &a)
{
    return a.used();
}
template <class T> struct EX Declared;
template <> struct A<char> {};
int main()
{
    A<int> a;
    A<int>::M m;
    m.g();
    a.kept();
    return use2(a) + a.virt() == 3 ? 0 : 1;
}
