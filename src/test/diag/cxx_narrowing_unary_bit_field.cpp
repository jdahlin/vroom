/* [dcl.init.list]/7.4: a bit-field itself is as narrow as its width, so
   `a` narrows nothing.  (An arithmetic result of it, -s.x and ~s.x, is not:
   clang gives an error there) */
struct S {
    int x : 8;
};
void f(S s)
{
    signed char a{s.x};
}
