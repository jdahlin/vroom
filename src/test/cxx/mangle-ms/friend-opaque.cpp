// [ext:microsoft]: a class only a friend declaration declares is named by its
// own class-key (class or struct), not by the friend keyword
struct A { friend class B; friend struct C; };
using PB = B;
using PC = C;
void f(PB *) {}
void g(PC *) {}
// MSVC: ?f@@YAXPEAVB@@@Z
// MSVC: ?g@@YAXPEAUC@@@Z
