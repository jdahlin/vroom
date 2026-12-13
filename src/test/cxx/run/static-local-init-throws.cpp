/* cxx-run-flags: -fexceptions */
// [stmt.dcl]/3: a static local whose initializer throws is not initialized; the next
// call tries again (the guard is released by an abort when the exception leaves).
extern "C" int printf(const char *, ...);
static int calls;
static int make() {
  if (calls++ < 2)
    throw calls;
  return 40 + calls;
}
static int get() {
  static int x = make();
  return x;
}
int main() {
  int seen = 0;
  for (int i = 0; i < 2; i++) {
    try {
      get();
    } catch (int v) {
      seen += v;
    }
  }
  if (seen != 3)
    return 1;
  if (get() != 43 || get() != 43)
    return 2;
  return calls == 3 ? 0 : 3;
}
