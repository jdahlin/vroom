/* [enum.udecl]/1, [basic.lookup.qual]/1, [temp.local]/9: a qualified name is
   looked up in its qualifier: N::A<int> is the namespace's alias template,
   not the template template-parameter A, and a base N::B is one name, whose
   enumeration hides the parameter T; neither names a dependent type */
enum class E { v };
namespace N {
template <class> using A = E;
struct B {
    enum T { a };
};
} // namespace N
template <template <class> class A> int f()
{
    using enum N::A<int>;
    return static_cast<int>(v);
}
template <class T> struct D : N::B {
    using enum T;
};
int main()
{
    return f<N::A>();
}
