/* [ext:clang_using_declarator_attributes]: attributes after a
   using-declarator (abseil's ABSL_REFACTOR_INLINE). */
namespace n
{
int x = 20, y = 22;
int f()
{
    return 0;
}
} // namespace n
namespace m
{
using n::x [[clang::annotate("inline-me")]];
using n::y [[deprecated]], n::f [[clang::annotate("a")]];
} // namespace m
struct base {
    int g()
    {
        return 0;
    }
};
struct derived : base {
    using base::g [[clang::annotate("inline-me")]];
};
int main()
{
    derived d;
    return m::x + m::y + m::f() + d.g() - 42;
}
