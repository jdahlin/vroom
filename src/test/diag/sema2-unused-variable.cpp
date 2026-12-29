/* diag-vxx-flags: -std=c++26 -Wunused-variable */
/* [impl.clang] -Wunused-variable: a block's variable nothing names, unless making or destroying one may do something or it was said to be unused */
int number();
struct Plain { int a, b; };
struct Destroyed { ~Destroyed(); };
struct Made { Made(int); };
struct MadeConstant { constexpr MadeConstant(int) {} };
struct [[maybe_unused]] Marked {};
struct __attribute__((warn_unused)) Asked { Asked(); ~Asked(); };
void unused() {
  int plain;
  int called = number();
  static int kept = 3;
  constexpr int constant = 4;
  Plain object{1};
  MadeConstant made(1);
  Asked asked;
  int &reference = plain;
  int array[3];
  auto closure = [&] { int inside; return 1; };
  auto [first, second] = Plain{1};
  if (int in = 1; true) {}
  for (int i : array) {}
}
void used() {
  int self = self;
  int unevaluated; (void)sizeof(unevaluated);
  int captured = 1; (void)[captured] {};
  if (int condition = number()) {}
  auto [first, second] = Plain{1}; (void)second;
  Destroyed destroyed;
  Made made(1);
  Marked marked;
  [[maybe_unused]] int standard;
  __attribute__((unused)) int gnu;
  int after __attribute__((unused));
  [[maybe_unused]] auto [one, two] = Plain{1};
  Plain several[2];
  for ([[maybe_unused]] auto [a, b] : several) {}
  int array[3];
  for (int i : array) (void)i;
  try {} catch (int thrown) {}
}
template <class T> void in_template() {
  int once;
  T dependent;
  T needed; (void)needed;
  auto [first, second] = T{};
}
template void in_template<Plain>();

template <class T> int in_pattern(T dependent) {
  T several[2];
  [[maybe_unused]] auto marked = dependent;
  int count = 0;
  for (auto one : several) count++;
  for (auto one : several) count += one.a;
  auto [... pack] = dependent;
  return count + sizeof...(pack);
}
int instance = in_pattern(Plain{});
