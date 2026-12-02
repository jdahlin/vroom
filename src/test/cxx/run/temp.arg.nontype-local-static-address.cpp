/* [temp.arg.nontype]/2 (C++17): the address of a function-local static
   constexpr array as a const char * template argument (V8's
   CopyEscapedRaw<replacement> in runtime-strings.cc); symbols = clang's */
template <const char *rep> int copy(char *dst) { int n = 0; while (rep[n]) { dst[n] = rep[n]; n++; } return n; }
int quote(char *dst) {
  static constexpr char replacement[] = "&quot;";
  return copy<replacement>(dst);
}
int main() { char b[16]; return quote(b) == 6 && b[1] == 'q' ? 0 : 1; }
