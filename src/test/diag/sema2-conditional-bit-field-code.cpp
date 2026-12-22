/* diag-vxx-flags: -std=c++20 -fsema2 */
/* diag-mode: -c */
/* [impl.clang]: an assignment to a conditional of bit-fields is analysed
   and constant-evaluated, and has no code */
struct S {
    int a : 4;
    int b : 6;
    int n;
} s;
void assigned(bool c) { (c ? s.a : s.b) = 3; }
void compound(bool c) { (c ? s.a : s.n) += 3; }
void incremented(bool c, int x) { ++(c ? x : s.a); }
int through(bool c) { return (0, c ? s.a : s.b) = 9; }
