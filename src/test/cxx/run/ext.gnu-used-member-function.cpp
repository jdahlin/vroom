// [ext:gnu_attributes] used on a member function: accepted; an inline one
// is emitted though nothing calls it (the definition of an out-of-class
// one is external anyway).
struct C {
  __attribute__((noinline)) __attribute__((used)) int kept() const {
    return 5;
  }
  __attribute__((noinline)) __attribute__((used)) int outside() const;
  __attribute__((used)) static int make() { return 2; }
};
int C::outside() const { return 7; }
int main() {
  C c;
  return c.outside() + C::make() - 9;
}
