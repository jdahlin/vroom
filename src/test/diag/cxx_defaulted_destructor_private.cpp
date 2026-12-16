/* [class.access]/1, [class.dtor]/6: a destructor defaulted where it is
   private is no less private for being trivial */
/* diag-differs: clang reports the variable at its name and the uses in
   expressions at the destructor's */
class P { public: P(); private: ~P() = default; int i; };
struct Q : P {};
static_assert(!__is_destructible(P) && !__is_destructible(Q), "");
void object() { P x; }
void call(P *p) { p->~P(); }
void destroy(P *p) { delete p; }
