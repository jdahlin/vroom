/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.friend], [class.access]/6: one specialization of a template is a friend:
   what the template uses is each instance's to be allowed, in a requirement
   too, which is then not satisfied */
struct Hides { };
template <class T> struct Use;
class Kept {
    using Hidden = int;
    static constexpr int value = 3;
    struct In { int x; };
    void run();
    friend struct Use<int>;
};
template <class T> struct Use {
    using Type = Kept::Hidden;
    char room[Kept::value];
    Kept::In defined() { return {}; }
    struct Nested { Kept::In in; };
    T t = Kept::value;
    static constexpr bool body() { return requires(Kept k) { k.run(); }; }
    static constexpr int chosen() requires requires { Kept::value; } { return 1; }
    static constexpr int chosen() { return 2; }
};
Use<int> allowed;
Use<int>::Nested in_allowed;
Use<char> refused;
Use<char>::Nested in_refused;
static_assert(Use<int>::body() && Use<int>::chosen() == 1);
static_assert(!Use<char>::body() && Use<char>::chosen() == 2);
void call()
{
    allowed.defined();
    refused.defined();
}

/* [basic.scope.pdecl]: a template of an enclosing class's name is another */
namespace inner {
template <int N> class Hides;
template <> class Hides<0> { static void f(); };
template <int N> concept Calls = requires { Hides<N>::f(); };
static_assert(!Calls<0>);
}
