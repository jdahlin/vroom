/* diag-vxx-flags: -std=c++20 -g */
/* -g selects the old analysis: what it refuses may compile with the other */
struct S { int a; double d; };
struct alignas(64) V { char c[64]; };
V *f() { return new V; }
