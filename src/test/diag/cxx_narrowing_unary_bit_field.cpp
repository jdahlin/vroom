/* [dcl.init.list]/7.4: only a bit-field itself, not an arithmetic result
   of it, is as narrow as its width; refused until a member of a parameter
   is known not to be constant (clang: errors at b and c) */
/* diag-xfail: TODO.md "diag: narrowing of -s.x": vcc accepts b and c, clang errors (the snapshot still holds the old refusal) */
/* diag-differs: vcc refuses the narrowing check of an unknown value */
struct S {
    int x : 8;
};
void f(S s)
{
    signed char a{s.x};
    signed char b{-s.x};
    signed char c{~s.x};
}
