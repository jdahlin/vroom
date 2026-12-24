/* diag-vxx-flags: -std=c++20 -fsyntax-only */
/* [dcl.init.aggr]/5: an element without an initializer is not constructed by a
   constructor template that is private or needs an argument */
class Pr { template <class U = int> Pr() {} };
struct Ar { template <class U> Ar(U) {} };
struct MPr { Pr t; };
struct MAr { Ar t; };
template <class M> concept Empty = requires { M{}; };
static_assert(!Empty<MPr>);
static_assert(!Empty<MAr>);
struct Fine { template <class U = int> Fine() {} }; struct MF { Fine t; };
static_assert(Empty<MF>);
MPr private_one{};
MAr needs_one{};
