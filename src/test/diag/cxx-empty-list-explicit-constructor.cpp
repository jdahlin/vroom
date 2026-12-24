/* diag-vxx-flags: -std=c++20 -fsyntax-only */
/* [over.match.list]/1: what copy-list-initialization from {} chooses is not
   explicit, nor inaccessible: also for an element without an initializer
   ([dcl.init.aggr]/5), and when it is a constructor template's */
struct E0 { explicit E0() {} };
struct E1 { template <class U = int> explicit E1() {} };
struct M0 { E0 t; }; struct M1 { E1 t; };
M0 a{};
M1 b{};
E0 c = {};
E1 d = {};
E0 e[2] = {};
E1 f[2] = {};
struct B0 : E0 {}; struct B1 : E1 {};
B0 g{};
B1 h{};
M0 *i = new M0{};
M1 *j = new M1{};
E1 ok{}; E1 ok2[2]; M1 ok3;
class Pr { template <class U = int> Pr() {} };
struct Ex { template <class U = int> explicit Ex() {} };
struct Ar { template <class U> Ar(U) {} };
struct MPr { Pr t; }; struct MEx { Ex t; }; struct MAr { Ar t; };
template <class M> concept Empty = requires { M{}; };
static_assert(!Empty<MPr>);
static_assert(!Empty<MEx>);
static_assert(!Empty<MAr>);
struct Fine { template <class U = int> Fine() {} }; struct MF { Fine t; };
static_assert(Empty<MF>);
