/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.mem]/10 default member initializers, run by the implicit
   default constructor ([class.default.ctor]/4) of a default-initialized
   local: in declaration order, naming members declared later and `this`,
   calling member functions, a member of class type with its own; the
   trait of a class whose default constructor they make non-trivial */
struct Inner {
    int a = 5;
    int b{6};
};
struct Outer {
    int first = second + 1;   /* second is not yet initialized: indeterminate, unread below */
    int second = 10;
    Inner inner;
    long scaled = width() * 3;
    int plain;
    Outer *self = this;
    int width() { return second * 2; }
};
struct Trivial { int x; };
static_assert(!__is_trivial(Inner));
static_assert(!__is_trivial(Outer));
static_assert(__is_trivial(Trivial));
static_assert(__is_trivially_copyable(Outer));
int main()
{
    Outer o;
    o.plain = 1;
    Inner i;
    return (o.second - 10) + (o.inner.a - 5) * 2 + (o.inner.b - 6) * 4 +
           (int(o.scaled) - 60) * 8 + (i.a + i.b - 11) * 16 +
           (o.self->second - 10) * 32;
}
