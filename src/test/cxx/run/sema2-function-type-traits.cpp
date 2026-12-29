/* [defns.referenceable]: of a function type with cv-qualifiers or a
   ref-qualifier there is no pointer or reference, so that std::decay and the
   like leave it as it is; [dcl.init.ref]/4: a function that does not throw is
   reference-compatible with one that may, in a static_cast too */
/* cxx-run-flags: -std=c++20 */
template <class T> using decay = __decay(T);
template <class T> using pointer = __add_pointer(T);
template <class T> using lvalue = __add_lvalue_reference(T);
template <class T> using rvalue = __add_rvalue_reference(T);
template <class T> constexpr bool stays()
{
    return __is_same(decay<T>, T) && __is_same(pointer<T>, T) &&
           __is_same(lvalue<T>, T) && __is_same(rvalue<T>, T);
}
static_assert(stays<int(int) const>() && stays<int() &&>() &&
              stays<void(...) volatile &>());
static_assert(__is_same(decay<int(int)>, int (*)(int)));
static_assert(__is_same(decay<int (&)(int)>, int (*)(int)));
static_assert(__is_same(pointer<int()>, int (*)()));
static_assert(__is_same(lvalue<int()>, int (&)()));

using Throwing = int();
using Quiet = int() noexcept;
template <class T> T &&declval();
template <class T, class U>
concept converts = requires { static_cast<U>(declval<T>()); };
static_assert(converts<Quiet, Throwing &&> && converts<Quiet, Throwing &>);
static_assert(converts<Quiet &, Throwing &> && converts<Quiet, Throwing *>);
static_assert(!converts<Throwing, Quiet &> && !converts<Throwing, Quiet &&>);

static int seven() noexcept { return 7; }
int main() { return static_cast<Throwing &>(seven)() - 7; }
