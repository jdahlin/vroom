/* cxx-run-requires: os!=windows */
/* (Microsoft's names have no condition: overloads that differ in one alone are refused) */
// [ext:gnu_attributes] enable_if: a constructor with it is another than the
// one without of the same type ([class.mem]/5, abseil's SpinLock), preferred
// where its condition holds and removed where it "cannot be constant
// evaluated"
struct L {
  int v;
  constexpr explicit L(int mode) : v(mode) {}
  constexpr explicit L(int mode)
      __attribute__((enable_if(mode == 3, "three"))) : L() {}
  constexpr L() : v(100) {}
};

int run(int runtime) {
  L a(3), b(runtime), c(4);
  if (a.v != 100)
    return 1;
  if (b.v != runtime)
    return 2;
  return c.v - 4;
}

int main(int argc, char **) { return run(argc + 2); }
