// [class.copy.assign]/1, /2, /9: a member whose copy assignment operator is
// defaulted and whose move assignment operator is user-provided: the
// enclosing class's implicit copy assignment operator is not deleted (the
// member's defaulted copy is its declaration, trivial), so it is assignable
// from a const lvalue and from an lvalue (libc++'s test iterators).
struct Tracker {
    Tracker() {}
    Tracker(const Tracker &) = default;
    Tracker(Tracker &&other) : moved(other.moved) {}
    Tracker &operator=(const Tracker &) = default;
    Tracker &operator=(Tracker &&other)
    {
        moved = other.moved + 1;
        return *this;
    }
    int moved = 0;
};
struct Holder {
    int value = 0;
    Tracker tracker;
};
static_assert(__is_assignable(Holder &, const Holder &));
static_assert(__is_assignable(Holder &, Holder &));
static_assert(__is_assignable(Holder &, Holder &&));
int main()
{
    Tracker a, b;
    b.moved = 5;
    const Tracker &c = b;
    a = c;
    if (a.moved != 5)
        return 1;
    Tracker d;
    d = static_cast<Tracker &&>(b);
    if (d.moved != 6)
        return 2;
    return 0;
}
