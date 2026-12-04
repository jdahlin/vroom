// [temp.inst]/4 with [namespace.udecl]/1: a member of a class template's
// specialization is defined from its pattern's definition when used.  When
// the class's chain of the name goes on into a base's functions (using
// Base::operator=) and that base is another specialization of the same
// partial specialization, the pattern declared those too: the definition
// is the class's own function's, not the last of the chain's.  LLVM's
// PointerUnion<A *, B *> (PointerUnionMembers): vcc defined
// Members<1, B>::operator=(B) twice and never operator=(A), so llc called
// address 0.
struct A {
    int a;
};
struct B {
    int b;
};
template <int I, typename... Types> struct Members;
template <int I> struct Members<I> {
    void *value = nullptr;
    int index = -1;
};
template <int I, typename Type, typename... Types>
struct Members<I, Type, Types...> : Members<I + 1, Types...> {
    using Base = Members<I + 1, Types...>;
    using Base::operator=;
    Members &operator=(Type v)
    {
        this->value = v;
        this->index = I;
        return *this;
    }
};
template <typename... Types> struct Union : Members<0, Types...> {
    using Members<0, Types...>::operator=;
};
__attribute__((noinline)) int assign_a(Union<A *, B *> &u, A *a)
{
    u = a;
    return u.index;
}
__attribute__((noinline)) int assign_b(Union<A *, B *> &u, B *b)
{
    u = b;
    return u.index;
}
int main()
{
    A a{1};
    B b{2};
    Union<A *, B *> u;
    if (assign_a(u, &a) != 0 || u.value != &a)
        return 1;
    if (assign_b(u, &b) != 1 || u.value != &b)
        return 2;
    return 0;
}
