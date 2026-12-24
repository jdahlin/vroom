/* diag-vxx-flags: -std=c++20 -fsyntax-only */
/* [dcl.init.aggr]/5: an empty base's constructor template would run: refused
   as an ordinary constructor that does something is, not left out */
struct Counts { template <class U = int> Counts(); };
struct Of : Counts { int k; };
Of one{};
Of several[2]{};
struct Holds { int i; Of of; };
Holds holds{1};
