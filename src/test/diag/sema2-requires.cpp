/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a requires-expression whose type requirement is invalid with
   the arguments is false ([expr.prim.req.general]/5), and the constraint
   it makes is not satisfied */
template <class T> concept has_type = requires { typename T::type; };
template <class T>
    requires has_type<T>
struct Box {};
Box<int> b;
static_assert(requires(int i) { i + 1; });
