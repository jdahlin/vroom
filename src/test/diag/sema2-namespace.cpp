/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [namespace.def]: namespaces sema2 analyses: nested, extended, inline,
   nested-namespace-definitions; a main in a namespace is no main function */
namespace N {
int x = 1;
namespace M {
int f();
}
}
namespace N {
int g()
{
    return 0;
}
namespace M {
int f()
{
    return 2;
}
}
}
inline namespace I {
int y;
}
inline namespace I {
}
namespace I {
}
namespace A::B {
int z;
}
namespace A::inline C {
int w;
}
namespace A::C {
}
namespace N {
int main;
}
namespace O {
int main();
}
int main()
{
    return 0;
}
