/* diag-vxx-flags: -x objective-c++ -std=c++20 */
/* diag-mode: -fsyntax-only */
/* [ext:clang_objective_c] classes without members, and the predeclared id,
   Class and SEL (libc++'s objc_support test uses them): types as others are */
@interface A;
@end
@interface B
@end

template <class T> struct Pointee;
template <class T> struct Pointee<T *> { using type = T; };
template <class T, class U> constexpr bool same = false;
template <class T> constexpr bool same<T, T> = true;

static_assert(same<Pointee<A *>::type, A> && !same<A, B>);
static_assert(same<Pointee<id>::type *, id>);
static_assert(same<const A &, A const &> && same<id (&)[5], id (&)[5]>);
A *a;
A &r = *a;
id object;
Class of;
SEL selector;
void f(int id) { int Class = id; (void)Class; }

@interface A
@end
namespace n {
@interface C
@end
}
struct S {};
@interface S
@end
B *b = a;
