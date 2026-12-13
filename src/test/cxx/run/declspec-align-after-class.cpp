/* cxx-run-flags: -fms-extensions */
// [ext:microsoft_declspec] a __declspec(align) after a class-specifier's
// closing brace aligns the declared variables, not the class.
struct G {
  char c;
} __declspec(align(64)) g1, g2;
static int check(const void *p) { return (__UINTPTR_TYPE__)p % 64 == 0; }
int main() {
  struct L {
    char c;
  } __declspec(align(32)) l;
  if (!check(&g1) || !check(&g2))
    return 1;
  if ((__UINTPTR_TYPE__)&l % 32)
    return 2;
  if (__alignof(G) != 1 || __alignof(L) != 1)
    return 3;
  return 0;
}
