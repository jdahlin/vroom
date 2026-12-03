struct Outer {
  template <typename A, typename B> class It;
  template <typename A, typename B> class Handle {
    A a;
    template <typename T1, typename T2> friend class It;
  public:
    Handle(A a, B) : a(a) {}
  };
  template <typename A, typename B> class It {
    Handle<A, B> H;
  public:
    It(A a, B b) : H(a, b) {}
    A get() const { return H.a; }
  };
  using I = It<int, char>;
};
int main() {
  Outer::I i(7, 'x');
  return i.get() != 7;
}
