/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.cast]/4, [impl.clang]: which C-style casts of a pointer to data member to another class's adjust its offset (a const_cast and a static_cast), and which keep it (a reinterpret_cast) */
struct A {
    int first[4];
};
struct B {
    int a[3];
    int *p;
};
struct M : A, B {};
constexpr long shift = sizeof(A);

using Known = int[3];
using Unknown = int[];
using ConstKnown = const int[3];
template <class T, class C> using Member = T C::*;

M object;
template <class T, class C> long offset(Member<T, C> m) {
    return reinterpret_cast<const char *>(&(object.*m)) -
           reinterpret_cast<const char *>(&object);
}
/* (from the object of the class, M or its base B) */
long base = reinterpret_cast<char *>(static_cast<B *>(&object)) -
            reinterpret_cast<char *>(&object);

int main() {
    Member<Known, B> known = &B::a;
    Member<ConstKnown, B> const_known = &B::a;
    Member<Unknown, B> unknown = (Member<Unknown, B>)known;
    Member<Known, M> derived = &B::a;
    if (base != shift)
        return 1;
    /* to the derived class: adjusted, a bound may go but not come */
    if (offset((Member<Known, M>)const_known) != shift ||
        offset((Member<Unknown, M>)known) != shift ||
        offset((Member<Unknown, M>)const_known) != shift)
        return 2;
    if (offset((Member<Known, M>)unknown) != 0)
        return 3;
    /* to the base class: only the member's own const may change with it */
    Member<ConstKnown, M> const_derived = derived;
    if (offset((Member<Known, B>)const_derived) != shift ||
        offset((Member<ConstKnown, B>)derived) != shift)
        return 4;
    if (offset((Member<Unknown, B>)derived) != shift + shift)
        return 5;
    /* the same below a pointer */
    Member<int *, B> pointer = &B::p;
    Member<const int *, B> to_const = (Member<const int *, B>)pointer;
    long at = offset(pointer);
    if (offset((Member<int *, M>)to_const) != at)
        return 6;
    Member<const int *, M> derived_to_const = to_const;
    if (offset((Member<const int *, B>)derived_to_const) != at)
        return 7;
    if (offset((Member<int *, B>)derived_to_const) != at + shift)
        return 8;
    return 0;
}
