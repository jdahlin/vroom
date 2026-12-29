/* [expr.eq]/3: a local's address compared with a pointer.  The two differ where the pointer came
   from elsewhere; where it may be the local's own address, kept, returned or chosen, the compare
   is made. */
struct Counted {
    int value;
    int copies;
    Counted &operator=(const Counted &other)
    {
        if (&other != this) {
            value = other.value;
            copies++;
        }
        return *this;
    }
};
static Counted *kept;
[[gnu::noinline]] static Counted &same(Counted &c)
{
    return c;
}
[[gnu::noinline]] static bool is_kept(const Counted *c)
{
    return c == kept;
}
[[gnu::noinline]] static int assign(Counted *to, int n)
{
    Counted made{n, 0};
    *to = made;
    return to->copies;
}
[[gnu::noinline]] static int choose(Counted *other, bool own)
{
    Counted made{1, 0};
    Counted *which = own ? &made : other;
    return which == &made;
}
int main()
{
    Counted a{1, 0};
    a = a;
    if (a.copies)
        return 1;
    a = same(a);
    if (a.copies)
        return 2;
    Counted b{2, 0};
    kept = &b;
    if (!is_kept(&b) || &b != kept)
        return 3;
    if (assign(&a, 7) != 1 || a.value != 7)
        return 4;
    if (!choose(&a, true) || choose(&a, false))
        return 5;
    return 0;
}
