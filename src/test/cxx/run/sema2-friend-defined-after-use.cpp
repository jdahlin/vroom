/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/4: a function declared and used first, then defined by a friend
   declaration of a class template: the definition is instantiated whether the
   use comes before the class's instantiation or after it */
int called(int);
int addressed(int);
inline int inlined(int);
int looped(int);
int unevaluated(int);
template <class T> struct A {
    friend int called(int k) { return k + sizeof(T) - sizeof(T); }
    friend int addressed(int k) { return k + 1; }
    friend int inlined(int k) { return k + 2; }
    friend int looped(int k)
    {
        if (k)
            return looped(k - 1) + 1;
        return 0;
    }
    /* (never used, so never instantiated) */
    friend int unevaluated(int) { return T::missing; }
};
int before() { return called(1) + inlined(1); }
int (*pointer)(int) = addressed;
int size = sizeof(unevaluated(1));
template <class U> int in_template(U u) { return looped(u); }
int through_template = in_template(5);
A<int> a;
int main()
{
    if (before() != 4)
        return 1;
    if (pointer(1) != 2)
        return 2;
    if (through_template != 5)
        return 3;
    if (size != sizeof(int))
        return 4;
    return 0;
}
