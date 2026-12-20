/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [namespace.def]: what a namespace-definition may not do */
int v;
namespace v {     /* [basic.scope.declarative]: a variable, then a namespace */
}
namespace n {
}
int n;            /* ... a namespace, then a variable */
int f();
namespace f {     /* ... a function, then a namespace */
}
namespace o {
}
inline namespace o { /* [namespace.def]/5: inline only if it was */
}
namespace p {
int q;
int q;            /* [basic.def.odr], in a namespace */
}
