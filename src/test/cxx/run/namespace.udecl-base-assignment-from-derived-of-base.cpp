// [namespace.udecl]/4, [over.match.funcs]/4: `using Base::operator=` brings
// the base's implicit assignment operators in as candidates (they have the
// signature of the base's, not of the derived class's, so the derived
// class's implicit ones do not hide them): a right operand of another class
// derived from Base, which the derived class's own parameter does not accept,
// assigns the base subobject (LLVM's NonOwningSymbolStringPtr = SymbolStringPtr).
struct Base {
  Base() = default;
  explicit Base(int *p) : p(p) {}
  int *p = nullptr;
};

struct Owning : Base {
  Owning() = default;
  explicit Owning(int *p) : Base(p) {}
  ~Owning() {}
  Owning(const Owning &o) : Base(o.p) {}
};

struct NonOwning : Base {
  NonOwning() = default;
  explicit NonOwning(const Owning &s) : Base(s.p) {}
  using Base::operator=;
};

int main()
{
    int a = 1, b = 2;
    Owning first(&a), second(&b);
    NonOwning x(first), y(x);
    y = x;
    if (y.p != &a)
        return 1;
    y = second;
    if (y.p != &b)
        return 2;
    return 0;
}
