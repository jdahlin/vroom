/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [temp.class.spec]/9.2: no more specialized than the primary template */
template <typename, typename...> struct Packed {
};
template <typename... Ts> struct Packed<Ts...> {
};
template <int, typename, typename...> int packed;
template <typename... Ts> int packed<0, Ts...>;

/* [temp.class.spec]/6 */
namespace N
{
template <class, class> struct Outer;
}
namespace M
{
template <class T> struct N::Outer<int, T>;
template <class T> struct N::Outer<long, T> {
};
} // namespace M

/* [dcl.fct.default]/8, [expr.prim.lambda.capture] */
struct Uses {
    int i;
    void g()
    {
        void h(int = i);
        void k(int = [this] { return i; }());
        void unevaluated(int = sizeof(i));
    }
};

/* [over.load]/2.3 against a hidden virtual function */
struct Base {
    virtual void f();
    virtual void g() &;
    virtual void h() &&;
};
struct Derived : Base {
    void f() &;
    void g();
    void h() &;
};

/* [over.over]/1 */
template <bool B> struct Overloads {
    void f(short) requires B;
    void f(long);
};
void discards()
{
    &Overloads<true>::f;
}

/* [dcl.fct]/2 */
template <class T> concept Large = true;
Large auto trailing() -> void;

/* [except.spec]/3 of implicit and defaulted constructors */
struct Implicit {
    int n;
};
struct Defaulted {
    constexpr Defaulted() = default;
};
struct Befriends {
    friend constexpr Implicit::Implicit();
    friend constexpr Defaulted::Defaulted();
};

/* [class.qual]/2: a constructor's name */
template <class T> struct A {
};
template <class T, template <class> class U = T::template A> struct Third {
};
Third<A<int>> third;
