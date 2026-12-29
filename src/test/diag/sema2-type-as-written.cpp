/* diag-vxx-flags: -std=c++23 */
// [impl.clang] the type of an object that cannot be initialized is named as
// the program wrote it, an alias with what it stands for.
namespace n
{
template <class T> struct Lock {
    Lock();
    Lock(const Lock &) = delete;
};
struct None {
    None() = delete;
};
} // namespace n
using Alias = n::Lock<int>;
typedef n::Lock<char> Typedef;

void f(const Alias &a, const Typedef &t, const n::Lock<long> &l)
{
    Alias copy(a);
    const Alias constant(a);
    Typedef other = t;
    n::Lock<long> qualified(l);
    n::None none;
    Alias with(1, 2);
    auto deduced = Alias(1, 2);
    auto direct = n::Lock<long>(l);
    using namespace n;
    Lock<long> unqualified(l);
}

/* [expr.static.cast]/4: a cast's constructor, whichever way it is written */
struct Refusing {
    Refusing(int) = delete;
    Refusing(const Refusing &) = delete;
    Refusing(int, int) = delete;
};
void casts(const Refusing &refusing)
{
    (void)Refusing(1);
    (void)(Refusing)1;
    (void)static_cast<Refusing>(1);
    (void)Refusing(refusing);
    (void)Refusing(1, 2);
    Refusing named(1);
}
