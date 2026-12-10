/* [temp.friend]/1: a qualified friend that only function templates declare
   names the specialization the declared type picks; friends named by
   template-id, and a friend of an extern "C" function */
extern "C" int printf(const char *, ...);

namespace N {
template <class T> int f(T);
template <class T> int g(T);
int h(int);
template <class T> int h(T);
}

struct Y {
    template <class T> int f(T);
    template <class T> int g(T);
};

extern "C" int cf(void);

class X {
    friend int N::f<>(int);
    friend int N::g(int);
    friend int N::h(int);
    friend int Y::f(int);
    friend int Y::g<>(int);
    friend int ::cf(void);
    int n;

public:
    X() : n(7) {}
};

template <class T> int N::f(T t) { return X().n + int(t); }
template <class T> int N::g(T t) { return X().n * int(t); }
int N::h(int t) { return X().n - t; }
template <class T> int Y::f(T t) { return X().n + 2 * int(t); }
template <class T> int Y::g(T t) { return X().n + 3 * int(t); }
extern "C" int cf(void) { return X().n; }

int main()
{
    Y y;
    printf("%d %d %d %d %d %d\n", N::f(1), N::g(2), N::h(3), y.f(4), y.g(5),
           cf());
    return 0;
}
