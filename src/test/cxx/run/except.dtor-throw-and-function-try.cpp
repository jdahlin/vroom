/* cxx-run-flags: -fexceptions */
// [except.spec]/[except.handle]: a destructor declared noexcept(false) may throw, a function-try-block
// handler returns for its function, a constructor's handler rethrows.
static int trace;
struct Thrower { ~Thrower() noexcept(false) { throw 5; } };
static void f() { Thrower t; }
static int g(int x) try { if (x) throw 3; return 0; } catch (int v) { trace += v; return v + 1; }
struct M { int m; M(int x) try : m(x) { if (x > 1) throw x; } catch (int v) { trace += v * 10; } };
int main() {
  try { f(); } catch (int v) { trace += v * 100; }
  if (g(1) != 4)
    return 1;
  try { M m(7); return 2; } catch (int v) { trace += v * 1000; }
  return trace == 500 + 3 + 70 + 7000 ? 0 : 3;
}
