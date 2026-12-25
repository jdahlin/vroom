/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [class.friend]: where friend stands in a declaration that is no function, and
   redeclared constructors */
class C; typedef C Ct;
class X5 { friend const C; };
class X6 { int friend; };
typedef int I;
class X8 { friend class I; };
union U;
class X9 { friend struct U; };
struct A {};
struct B1 { friend A::A() noexcept; };
struct B2 { friend constexpr A::A(); };
struct X10 { friend C volatile; int friend g(); const friend Ct; };
