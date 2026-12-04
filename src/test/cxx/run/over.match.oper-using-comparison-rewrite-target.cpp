// [namespace.udecl]/1 with [over.match.oper]/4 (C++23, P2468R2): a
// using-declaration of operator== (llvm/Frontend/OpenMP/ClauseT.h's
// using type::operator==), and the rewritten candidates it gives: an
// operator== is a rewrite target unless a search for operator!= in its
// scope finds one that corresponds to it
namespace type {
struct Object {
    int id;
};
bool operator==(const Object &a, const Object &b) { return a.id == b.id; }
struct Flag {
    int bits;
};
bool operator==(const Flag &a, int b) { return a.bits == b; }
} // namespace type

namespace clause {
using type::operator==;
bool same(const type::Object &a, const type::Object &b) { return a == b; }
// 2 == f: the reversed f == 2 (no operator!= in type)
bool reversed(const type::Flag &f) { return 2 == f; }
bool different(const type::Object &a, const type::Object &b)
{
    return a != b;
}
} // namespace clause

// [over.match.oper]/4's example: B() == C() calls B::operator== as
// written; reversed, it is no candidate, since a search for operator!= in
// C finds one that corresponds to it (without the rule the two would be
// ambiguous)
struct B {
    int which = 1;
    int operator==(const B &) { return which; }
};
struct C : B {
    C() { which = 2; }
    C(B) {}
    int operator!=(const B &) { return 3; }
};

int main()
{
    type::Object one{1}, other{1}, two{2};
    if (!clause::same(one, other) || clause::same(one, two))
        return 1;
    if (!clause::reversed(type::Flag{2}) || clause::reversed(type::Flag{3}))
        return 2;
    if (!clause::different(one, two) || clause::different(one, other))
        return 3;
    if ((B() == C()) != 1)
        return 4;
    return 0;
}
