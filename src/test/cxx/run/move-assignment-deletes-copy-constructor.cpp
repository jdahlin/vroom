/* [class.copy.ctor]/7: a class that declares a move assignment operator (or
   a move constructor) has its implicitly-declared copy constructor defined as
   deleted, and (/8) no implicit move constructor: Q(Q&&, int) is no move
   constructor, so Q cannot be constructed from a Q. */
struct Q {
    Q(Q &&, int);
    Q &operator=(Q &&);
};
struct W {
    W() {}
    W &operator=(W &&) { return *this; }
};
struct Plain {
    int v;
};
struct HasCopy {
    HasCopy() {}
    HasCopy(const HasCopy &) {}
    HasCopy &operator=(HasCopy &&) { return *this; }
};

static_assert(!__is_constructible(Q, Q));
static_assert(!__is_constructible(Q, Q &&));
static_assert(!__is_constructible(W, W));
static_assert(!__is_constructible(W, const W &));
static_assert(__is_constructible(Plain, Plain));
static_assert(__is_constructible(HasCopy, HasCopy));
static_assert(__is_constructible(HasCopy, const HasCopy &));

int main()
{
    HasCopy a;
    HasCopy b(a);
    (void)b;
    return 0;
}
