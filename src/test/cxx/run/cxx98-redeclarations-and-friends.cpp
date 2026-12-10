/* cxx-run-flags: -std=c++98 */
struct N {
    int x;
    N() : x(1) {}
};
struct __attribute__((packed)) P {
    char c;
    N n[1];
};
struct A {
    typedef A T;
};
A::T(make)();
A::T make()
{
    return A();
}
struct Call {
    template <class T> int operator()() { return sizeof(T); }
};
template <class T> int call(T t)
{
    return t.template operator()<int>();
}
template <class T> int once(T t)
{
    return t;
}
template int once<int>(int);
template <class T> static int local(T t)
{
    return t + 1;
}
struct X {
    friend int ::once<int>(int);
    friend int local<int>(int);
};
void (*pick(int))(Call)
{
    return 0;
}
int main()
{
    make();
    pick(0);
    return sizeof(P) == 5 && call(Call()) == 4 && once(1) == 1 &&
                   local(1) == 2
               ? 0
               : 1;
}
