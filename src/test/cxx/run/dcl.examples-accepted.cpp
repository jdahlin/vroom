/* cxx-run-flags: -std=c++20 -fsema2 */
/* what the standard's examples declare and use, each refused by sema2 once; what they mean at run time */

/* [class.mem]/8: a pure-specifier, the function type a typedef-name's */
struct Shape {
    using Area = int();
    virtual Area area = 0;
};
struct Square : Shape {
    int side = 5;
    int area() override { return side * side; }
};

/* [enum.udecl]/3: a class's enumerators through it and through an object */
enum class Fruit { orange = 3, apple };
struct Basket {
    using enum Fruit;
    int first() { return static_cast<int>(apple); }
};
static bool fruits()
{
    Basket b;
    b.orange;
    Basket::orange;
    return b.orange == Fruit::orange && Basket::apple == Fruit::apple && b.first() == 4;
}

/* [class.protected]/1: a friend of the derived class, a base's member named with the base */
class Base {
protected:
    int i = 1;
    int doubled() { return i * 2; }
};
class Derived : public Base {
    friend int by_friend(Derived *);
};
int by_friend(Derived *d)
{
    d->i = 3;
    d->Base::i += 4;
    return d->Base::doubled();
}

/* [impl.clang]: a constructor declared as a simple-template-id */
template <class T> struct Holder {
    T value;
    Holder<T>(T v) : value(v) {}
    Holder<T>(const Holder<T> &other) : value(other.value + 1) {}
    ~Holder<T>() {}
};

/* [temp.class.order]: `auto **` is more specialized than `auto *` */
template <auto v> struct Kind { static constexpr int is = 0; };
template <auto *p> struct Kind<p> { static constexpr int is = 1; };
template <auto **pp> struct Kind<pp> { static constexpr int is = 2; };
int object;
int *pointer = &object;

/* [temp.deduct.type]/14: T from the type of an array's bound */
template <class T> struct Bound;
template <class T, T n> struct Bound<int[n]> {
    using Type = T;
    static constexpr T value = n;
};
static_assert(__is_same(Bound<int[42]>::Type, decltype(sizeof 0)));

/* [temp.constr.decl]/4: which of two member templates a specialization defines */
template <class T> concept Any = sizeof(T) > 0;
template <class T> struct Overloaded {
    template <class U> int f(U)
        requires Any<typename T::type>
    { return 1; }
    template <class U> int f(U)
        requires Any<T>
    { return 2; }
};
template <> template <class U> int Overloaded<int>::f(U u)
    requires Any<int>
{
    return u + 10;
}

int main()
{
    Square s;
    Shape &shape = s;
    if (shape.area() != 25)
        return 1;
    if (!fruits())
        return 2;
    Derived d;
    if (by_friend(&d) != 14)
        return 3;
    Holder<int> h(4);
    Holder<int> copy(h);
    if (copy.value != 5)
        return 4;
    if (Kind<3>::is != 0 || Kind<&object>::is != 1 || Kind<&pointer>::is != 2)
        return 5;
    if (Bound<int[42]>::value != 42)
        return 6;
    if (Overloaded<int>().f(7) != 17 || Overloaded<long>().f(7) != 2)
        return 7;
    return 0;
}
