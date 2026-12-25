/* cxx-run-flags: -std=c++20 -fsema2 */
/* What is known of a declarator before it is read (DeclaratorPlace) reaches its
   exception specification, trailing return type and requires-clause, and none
   of the declarators nested in it. */
extern "C" int printf(const char *, ...);
namespace N {
template <class T> int free_one(T t) { return t + 1; }
struct Other {
    template <class T> int member(T t) const { return t + 2; }
    int plain(int) const;
};
}
int N::Other::plain(int n) const { return n + 3; }
template <class T> struct Box {
    T held = 4;
    Box() = default;
    explicit Box(T t) noexcept(noexcept(T(t)));
    template <class U> friend int N::free_one(U);
    template <class U> friend int N::Other::member(U) const;
    friend int N::Other::plain(int) const;
    auto get(int by) const -> decltype(this->held + by);
    int constrained(int (*with)(int inner)) requires(sizeof(this->held) > 0);
    int later() noexcept(noexcept(this->after()));
    int after() noexcept { return 7; }
    template <class U> int both(U u) noexcept(sizeof(held) > 1) requires(sizeof(u) + sizeof(this->held) > 1);
    template <class U> friend int hidden(Box b, U u) requires(sizeof(u) > 1) { return b.held + u; }
};
template <class T> Box<T>::Box(T t) noexcept(noexcept(T(t))) : held(t) {}
template <class T> auto Box<T>::get(int by) const -> decltype(this->held + by) { return held + by; }
template <class T> int Box<T>::constrained(int (*with)(int inner)) requires(sizeof(this->held) > 0) { return with(held); }
template <class T> int Box<T>::later() noexcept(noexcept(this->after())) { return after(); }
template <class T> template <class U> int Box<T>::both(U u) noexcept(sizeof(held) > 1) requires(sizeof(u) + sizeof(this->held) > 1) { return u + held; }
/* a function returning a pointer to a function, whose own parameters are of another declarator */
int twice(int n) { return 2 * n; }
int (*choose(int (*of)(int), int n = 3))(int later) { (void)n; return of; }
int (N::Other::*member_of(int))(int) const { return &N::Other::plain; }
template <class... A> int count(int (*...with)(A)) { return (0 + ... + with(1)); }
consteval int seven() { return 7; }
consteval int immediate(int n = seven(), int (*f)(int) = nullptr) { return n + (f == nullptr); }
struct Late {
    int size = 8;
    int outer(int n = sizeof(size)) noexcept(noexcept(helper(n)));
    void helper(int) noexcept;
    struct Inner { int deep(int (&a)[2]) noexcept(noexcept(a[0])); };
};
int Late::outer(int n) noexcept(noexcept(helper(n))) { return n; }
void Late::helper(int) noexcept {}
int Late::Inner::deep(int (&a)[2]) noexcept(noexcept(a[0])) { return a[1]; }
int main()
{
    Box<int> b(5);
    N::Other o;
    int pair[2] = {1, 9};
    Late l;
    Late::Inner i;
    printf("%d %d %d\n", b.get(1), b.constrained(twice), b.later());
    printf("%d %d %d\n", b.both('a'), hidden(b, 2), choose(twice)(11));
    printf("%d %d %d\n", (o.*member_of(0))(4), count(twice, twice), immediate());
    printf("%d %d %d\n", l.outer(), i.deep(pair), noexcept(b.later()) + 2 * noexcept(l.outer()) + 4 * noexcept(b.both(1)));
}
