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
template <class T> int bindings_in_pattern(T dependent) {
  T several[2];
  int count = 0;
  for (auto [first, second] : several) count += first;
  for (auto [first, second] : several) count++;
  struct None {};
  auto [... none] = None{};
  return count + sizeof...(none);
}
int bindings = bindings_in_pattern(Plain{});
struct Two {
  int a, b;
};
struct Pointing {
  int *to;
  constexpr Pointing(int &at) : to(&at) {}
};
template <class T, class U> concept Same = __is_same(T, U);
template <class T> void no_constant(T local) {
  static int global;
  Pointing constant(global);
  Pointing automatic(local);
  Same<T> decltype(auto) _ = T(3);
  auto [_, _] = Two{1, 2};
  auto [_, second] = Two{1, 2};
}
void independent() { no_constant(1); }
template <class T> int each(T several) {
  int count = 0;
  for ([[maybe_unused]] const auto &a : several.held) ++count;
  for (const auto &b : several.held) ++count;
  return count;
}
struct Several { int held[2]; };
int ranges(Several several) {
  int count = each(several);
  for ([[maybe_unused]] const auto &a : several.held) ++count;
  for (const auto &b [[maybe_unused]] : several.held) ++count;
  for (const auto &c : several.held) ++count;
  return count;
}
struct Runs { Runs(); };
struct MadeDefault { constexpr MadeDefault() {} };
template <class T> struct Held { T value; constexpr Held() : value() {} };
template <class T> struct Registers { Held<T> held; };
struct Unset { MadeConstant made = 1; int unset; };
struct Sets { MadeConstant made = 1; int set = 2; };
template <class T> void registered() {
  static Registers<T> of_instantiation;
  Registers<T> automatic;
}
void implicit_constructors() {
  static Registers<Runs> runs_code;
  static Registers<MadeDefault> constant;
  Unset leaves_unset;
  Sets sets;
  registered<Runs>();
  registered<MadeDefault>();
}
