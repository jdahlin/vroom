/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.class.spec.mfunc]/2: the partial specializations of a member class
   template for one specialization of its class template: the class
   template's, one declared for it, and none of the former where the primary
   member template is specialized.  [temp.expl.spec]: an extern explicit
   variable specialization declares it. */
template <class T> struct A {
    template <class U> struct B {
        static constexpr int v = 1;
    };
    template <class U> struct B<U *> {
        static constexpr int v = 3;
    };
};
template <> template <class U> struct A<int>::B<U *> {
    static constexpr int v = 2;
};
template <> template <class U> struct A<char>::B {
    static constexpr int v = 4;
};
template <> template <class U> struct A<short>::B<U **> {
    static constexpr int v = 5;
};

template <class T> int w = 1;
template <> extern int w<int>;
template <> int w<int> = 6;

int main()
{
    int sum = A<int>::B<int *>::v + A<int>::B<int>::v * 10 +
              A<long>::B<int *>::v * 100 + A<char>::B<int *>::v * 1000 +
              A<short>::B<int *>::v * 10000 + A<short>::B<int **>::v * 100000;
    return sum != 534312 || w<int> != 6 || w<long> != 1;
}
