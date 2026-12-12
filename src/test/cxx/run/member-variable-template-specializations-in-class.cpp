/* [temp.expl.spec]/2 (CWG727): a static member variable template's
   explicit specialization declared in its class and defined after it,
   and a member class template of a class template's specialization
   defined in the class; each specialization has its own value. */
/* cxx-run-flags: -std=c++14 */
struct A {
    template <class T> static int N;
    template <> int N<int>;
    template <class> struct E {
        template <class> struct F {
            static int value() { return 1; }
        };
    };
    template <> template <class> struct E<void>::F {
        static int value() { return 2; }
    };
};
template <class T> int A::N = 10;
template <> int A::N<int> = 20;
int main()
{
    if (A::N<char> != 10 || A::N<int> != 20)
        return 1;
    if (A::E<char>::F<int>::value() != 1 || A::E<void>::F<int>::value() != 2)
        return 2;
    return 0;
}
