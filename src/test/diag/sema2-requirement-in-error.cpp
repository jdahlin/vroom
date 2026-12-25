/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.prim.req]/5: a requirement that names an ill-formed declaration is
   not satisfied once its template is instantiated, which is an error of its
   own where that matters; the use itself is no second error */
template <typename T> unknown variable;

template <class T> void nested()
{
    static_assert(requires { requires variable<T>; });
}
template void nested<int>();

template <class T> void simple()
{
    static_assert(requires { variable<T>; });
}
template void simple<int>();

template <class T>
    requires requires { requires variable<T>; }
void constrained();
void call()
{
    constrained<int>();
}

template <class T>
concept satisfied = requires { requires variable<T>; };
static_assert(satisfied<int>);
static_assert(!satisfied<int>);

/* never instantiated: nothing more */
template <class T> void unused()
{
    static_assert(requires { requires variable<T>; });
}

/* an error in the requirement itself: the concept's, reported there */
template <class T>
concept ill_formed = requires { undeclared; };
static_assert(ill_formed<int>);
