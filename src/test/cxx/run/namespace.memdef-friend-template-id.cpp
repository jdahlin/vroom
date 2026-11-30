// [namespace.memdef]/3, [temp.friend]/1: an unqualified friend template-id
// in a class of a namespace names the template unqualified lookup finds,
// here the global one: ::f2<int> is the friend, and reads the private member
template <class T> int f2(T);
namespace A {
class Y {
  friend int f2<>(int);
  int secret = 6;

public:
  static Y make() { return Y(); }
};
} // namespace A

template <class T> int f2(T t) { return A::Y::make().secret + t; }

int main() { return f2(1); }
