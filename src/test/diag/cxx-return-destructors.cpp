/* ... a noreturn destructor of a member, a base and a temporary */
/* diag-vxx-flags: -std=c++23 -Wall -Wno-unused */
struct T { [[noreturn]] ~T(); int i; }; int r() { T t; }
struct U { ~U() __attribute__((noreturn)); U &operator<<(int); }; int s() { U u; u << 1; }
int q() { U() << 1; }
struct V { U u; }; int w() { V v; }
struct W { [[noreturn]] void stop(); }; int x(W w) { w.stop(); }
int y(bool b) { b ? (void)0 : (void)(U() << 1); }
int z(bool b) { if (!b) { U() << 2; } else return 1; }
