/* [dcl.init.list]/7.4: a bit-field itself is as narrow as its width, so
   `a` narrows nothing.  (An arithmetic result of it, -s.x and ~s.x, is not:
   clang errors there, vcc accepts since its value analysis that cannot fold
   is taken not to narrow; TODO.md "narrowing of a bit-field's arithmetic") */
struct S {
    int x : 8;
};
void f(S s)
{
    signed char a{s.x};
}
