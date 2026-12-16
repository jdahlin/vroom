// [over.match.best]/2.4: a constructor that is no template and takes its
// argument exactly is chosen before a template's specialization is deduced, so
// a constraint that asks about the class itself is not asked; a template that
// binds better is still chosen.
/* cxx-run-flags: -std=c++20 */
struct Movable {
    template <typename T>
        requires __is_constructible(Movable, T)
    explicit Movable(T op);
    Movable(Movable &&) = default;
};
static_assert(__is_constructible(Movable, Movable &&));

struct Greedy {
    int from = 0;
    Greedy() = default;
    Greedy(const Greedy &) : from(1) {}
    template <class T> Greedy(T &&) : from(2) {}
};
int main()
{
    Greedy a;
    const Greedy b;
    Greedy from_lvalue(a), from_const(b), from_rvalue(static_cast<Greedy &&>(a));
    return !(a.from == 0 && from_lvalue.from == 2 && from_const.from == 1 &&
             from_rvalue.from == 2);
}
