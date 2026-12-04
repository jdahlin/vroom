/* [temp.over.link]/5: two value-dependent template arguments that name
   only a type parameter, T::v + 1 and T::v * 2, are equivalent only when
   their expressions are the same: the two templates g are two overloads,
   not one declared twice, and the argument picks one of them (clang's
   CXX/drs cwg368 finds g(S<T, (T())> *) beside g(S<T, true ? T() : T()> *)
   ambiguous). */
template <int> struct S {};

template <class T> int g(S<T::v + 1> *) { return 1; }
template <class T> int g(S<T::v * 2> *) { return 2; }
template <class T> int h(S<(T::v)> *) { return 3; }
template <class T> int h(S<T::v - 0> *, int = 0) { return 4; }

/* (the parameter's name does not matter, [temp.over.link]/6: U::v + 1
   declares the same g as T::v + 1 above) */
template <class U> int g(S<U::v + 1> *);
template <class T> int k(S<(T::v)> *);
template <class U> int k(S<(U::v)> *) { return 5; }

struct X {
    static const int v = 3;
};

int main()
{
    S<4> four;
    S<6> six;
    S<3> three;
    if (g<X>(&four) != 1)
        return 1;
    if (g<X>(&six) != 2)
        return 2;
    if (h<X>(&three, 0) != 4)
        return 3;
    if (k<X>(&three) != 5)
        return 4;
    return 0;
}
