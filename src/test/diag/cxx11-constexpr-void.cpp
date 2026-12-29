/* diag-vxx-flags: -std=c++11 */
/* N3652 (C++14) made void a literal type */
constexpr void nothing() {}
static_assert(!__is_literal(void), "");
static_assert(__is_literal(int), "");
/* [dcl.constexpr]: asked of a template's member, not of its instance */
template <class T> struct Thrower {
    constexpr int fails(int i) const { return throw i, 0; }
};
constexpr int never(int i) { return throw i, 0; }
int used(const Thrower<int> &t) { return t.fails(1); }
/* (the type is what follows the global new) */
struct Only { Only(); Only(const Only &) = delete; };
void make(void *p, const Only &o);
void *operator new(__SIZE_TYPE__, void *p) noexcept;
template <class T> void place(void *p, const T &o) { ::new (p) T(o); }
void make(void *p, const Only &o) { place(p, o); ::new (p) Only(o); }
