// [class.compare.default]/1: comparison operator functions defaulted
// outside their class, as a member and as a friend
struct Foo {
  int val;
  constexpr bool operator==(const Foo &) const;
  friend constexpr bool operator!=(const Foo &, const Foo &);
};
constexpr bool Foo::operator==(const Foo &) const = default;
constexpr bool operator!=(const Foo &, const Foo &) = default;
static_assert(Foo{1} == Foo{1} && Foo{1} != Foo{2} && !(Foo{1} != Foo{1}));
struct G { int v; friend bool operator==(G, G); };
bool operator==(G, G) = default;
int main(int argc, char **) { return G{argc} == G{2} || !(Foo{argc} == Foo{1}); }
