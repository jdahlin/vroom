/* [depr.static.constexpr]/1, [temp.static]/1: a class template's constexpr
   static data member of class type, redeclared outside the class, keeps the
   value its in-class initializer gave it: the redeclaration is not
   default-initialized (V8's MachineTypeOf<T>::value) */
struct Kind {
    int r;
    constexpr Kind() : r(0) {}
    constexpr Kind(int a) : r(a) {}
};

struct Plain {
    int r;
};

struct Source {
    static constexpr Kind kind = Kind(7);
};

template <class T> struct Of {
    static constexpr Kind value = T::kind;
};
template <class T> constexpr Kind Of<T>::value;

template <class T, class E = void> struct Partial {
    static constexpr Plain value = Plain{5};
};
template <class T, class E> constexpr Plain Partial<T, E>::value;

template <class T> struct Only {
    static constexpr Kind value = Kind(3);
    static_assert(value.r == 3);
};
template <class T> constexpr Kind Only<T>::value;

static_assert(Of<Source>::value.r == 7);
static_assert(Partial<int>::value.r == 5);

int read(const Kind *p) { return p->r; }

int main()
{
    Only<int> only;
    (void)only;
    if (read(&Of<Source>::value) != 7)
        return 1;
    if (read(&Only<int>::value) != 3)
        return 2;
    const Plain *p = &Partial<int>::value;
    if (p->r != 5)
        return 3;
    return 0;
}
