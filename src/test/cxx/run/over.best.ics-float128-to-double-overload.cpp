/* cxx-run-requires: os!=windows */
/* (clang has no __float128 on x86_64-pc-windows-msvc) */
/* [ext:gnu_float128], [over.ics.scs]: __float128 converts to double (a
   Conversion), so the call of a set of overloads with a double parameter has
   a viable function (LLVM's ConstantFP::get(Type *, double) beside
   get(Type *, StringRef) called with a float128) */
/* (x86-64 only: clang has no __float128 on aarch64; there the program
   does nothing) */
#if defined(__x86_64__)
struct S {
  static int get(int *t, double v) { return v > 1.5 ? 1 : 2; }
  static int get(int *t, const char *s) { return 3; }
};
int widen(int *t, __float128 v) { return S::get(t, v); }
int main()
{
    int t = 0;
    if (widen(&t, 2) != 1)
        return 1;
    if (widen(&t, 1) != 2)
        return 2;
    return 0;
}
#else
int main() { return 0; }
#endif
